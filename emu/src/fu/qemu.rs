// SPDX-License-Identifier: BSD-2-Clause-Patent
//! One boot of QEMU's AArch64 UEFI with a FAT disk whose startup.nsh loads
//! the NOR flash in RAM and CIX's update driver, then runs the commands.

use super::fat;
use std::io::{Read, Write};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

pub const FIRMWARES: &[&str] = &[
    "/opt/homebrew/share/qemu/edk2-aarch64-code.fd",
    "/usr/local/share/qemu/edk2-aarch64-code.fd",
    "/usr/share/qemu/edk2-aarch64-code.fd",
    "/usr/share/AAVMF/AAVMF_CODE.fd",
];

/// A boot: the serial log, split by command, and the disk's files after it.
pub struct Run {
    pub log: String,
    /// (command, output, the shell's %lasterror% after it)
    pub steps: Vec<(String, String, Option<String>)>,
    pub files: Vec<(String, Vec<u8>)>,
    pub timed_out: bool,
    /// the firmware's exception handler printed a "Synchronous Exception"
    pub crashed: bool,
}

impl Run {
    pub fn file(&self, name: &str) -> Option<&[u8]> {
        self.files.iter().find(|(n, _)| n == name).map(|(_, d)| d.as_slice())
    }
}

/// Drop the console's escape sequences (colours, cursor) and carriage returns.
fn plain(raw: &[u8]) -> String {
    let s = String::from_utf8_lossy(raw);
    let mut out = String::with_capacity(s.len());
    let mut it = s.chars().peekable();
    while let Some(c) = it.next() {
        match c {
            '\x1b' => match it.peek() {
                Some('[') => {
                    it.next();
                    while let Some(&d) = it.peek() {
                        it.next();
                        if d.is_ascii_alphabetic() {
                            break;
                        }
                    }
                }
                Some('=' | '(' | ')') => {
                    it.next();
                    if it.peek().is_some_and(|d| d.is_ascii_alphanumeric()) {
                        it.next();
                    }
                }
                _ => {}
            },
            '\r' => {}
            _ => out.push(c),
        }
    }
    out
}

fn split(log: &str) -> Vec<(String, String, Option<String>)> {
    let mut steps: Vec<(String, Vec<&str>, Option<String>)> = Vec::new();
    for line in log.lines() {
        if let Some(cmd) = line.strip_prefix("FS0:\\> ") {
            if !cmd.starts_with("echo @@") && !cmd.starts_with("load ") {
                steps.push((cmd.to_string(), Vec::new(), None));
            }
            continue;
        }
        if let Some(rc) = line.strip_prefix("@@ rc ") {
            if let Some(s) = steps.last_mut() {
                s.2 = Some(rc.trim().to_string());
            }
            continue;
        }
        if let Some(s) = steps.last_mut() {
            s.1.push(line);
        }
    }
    steps.into_iter().map(|(c, o, r)| (c, o.join("\n"), r)).collect()
}

pub struct Boot<'a> {
    pub firmware: &'a Path,
    pub work: PathBuf,
    pub disk: Vec<(String, Vec<u8>)>,
    pub commands: Vec<String>,
    pub timeout: Duration,
}

pub fn run(b: Boot) -> Result<Run, String> {
    let _ = std::fs::remove_dir_all(&b.work);
    std::fs::create_dir_all(&b.work).map_err(|e| format!("{}: {e}", b.work.display()))?;
    let mut lines = vec!["fs0:".to_string(), "load MockNorFlashDxe.efi".into(), "load CixFirmwareUpdateDxe.efi".into()];
    for c in &b.commands {
        lines.push(c.clone());
        lines.push("echo @@ rc %lasterror%".into());
    }
    lines.push("reset -s".into());
    let nsh = (lines.join("\r\n") + "\r\n").into_bytes();
    std::fs::write(b.work.join("startup.nsh"), &nsh).map_err(|e| e.to_string())?;
    let mut disk = b.disk;
    disk.push(("startup.nsh".into(), nsh));
    let img = b.work.join("disk.img");
    std::fs::write(&img, fat::image(&disk)).map_err(|e| e.to_string())?;
    let vars = b.work.join("vars.fd");
    std::fs::write(&vars, vec![0u8; 64 << 20]).map_err(|e| e.to_string())?;

    let mut child = Command::new("qemu-system-aarch64")
        .args(["-M", "virt", "-cpu", "cortex-a57", "-m", "1024", "-nographic", "-no-reboot", "-net", "none"])
        .arg("-drive")
        .arg(format!("if=pflash,format=raw,readonly=on,file={}", b.firmware.display()))
        .arg("-drive")
        .arg(format!("if=pflash,format=raw,file={}", vars.display()))
        .arg("-drive")
        .arg(format!("file={},format=raw,if=virtio", img.display()))
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::null())
        .spawn()
        .map_err(|e| format!("qemu-system-aarch64: {e}"))?;
    let out = Arc::new(Mutex::new(Vec::<u8>::new()));
    let mut stdout = child.stdout.take().unwrap();
    let sink = Arc::clone(&out);
    let reader = std::thread::spawn(move || {
        let mut buf = [0u8; 4096];
        while let Ok(n) = stdout.read(&mut buf) {
            if n == 0 {
                break;
            }
            sink.lock().unwrap().extend_from_slice(&buf[..n]);
        }
    });
    let mut stdin = child.stdin.take().unwrap();
    let start = Instant::now();
    let (mut skipped, mut timed_out) = (false, false);
    let mut crash_seen: Option<Instant> = None;
    loop {
        if child.try_wait().map_err(|e| e.to_string())?.is_some() {
            break;
        }
        if start.elapsed() > b.timeout {
            let _ = child.kill();
            let _ = child.wait();
            timed_out = true;
            break;
        }
        // after an exception the firmware hangs: keep its backtrace, then stop
        if let Some(t) = crash_seen {
            if t.elapsed() > Duration::from_secs(2) {
                let _ = child.kill();
                let _ = child.wait();
                break;
            }
        } else if out.lock().unwrap().windows(21).any(|w| w == b"Synchronous Exception") {
            crash_seen = Some(Instant::now());
        }
        if !skipped {
            let seen = out.lock().unwrap();
            if seen.windows(29).any(|w| w == b"startup.nsh or any other key") {
                drop(seen);
                let _ = stdin.write_all(b"\r"); // no 5 s wait
                let _ = stdin.flush();
                skipped = true;
            }
        }
        std::thread::sleep(Duration::from_millis(50));
    }
    let _ = reader.join();
    let raw = out.lock().unwrap().clone();
    let log = plain(&raw);
    std::fs::write(b.work.join("serial.log"), &log).map_err(|e| e.to_string())?;
    let files = fat::files(&std::fs::read(&img).map_err(|e| e.to_string())?);
    if let Some((_, d)) = files.iter().find(|(n, _)| n == "final.bin") {
        let _ = std::fs::write(b.work.join("final.bin"), d);
    }
    let _ = std::fs::remove_file(&img);
    let _ = std::fs::remove_file(&vars);
    let crashed = crash_seen.is_some();
    Ok(Run { steps: split(&log), log, files, timed_out, crashed })
}
