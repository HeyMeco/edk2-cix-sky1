// SPDX-License-Identifier: BSD-2-Clause-Patent
//! fu-test: the scenarios.  Each boots QEMU once with an 8 MiB flash
//! (nor.bin), runs its commands, then the open tool's -dump saves the
//! flash; the scenario checks the log, every command's status and the
//! flash.  The vendor scenarios run CIX's tool on the same inputs.

use super::qemu::{self, Boot, Run};
use crate::util::{put32, root, u32le, Args};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::Mutex;
use std::time::Duration;

const FLASH: usize = 8 << 20;
const DSC: &str = "Platform/CIX/Sky1/Application/FlashUpdate/Test/FlashUpdateTest.dsc";
const BUILD: &str = "Build/FlashUpdateTest/RELEASE_GCC5/AARCH64";
const CIX_TOOL: &str = "edk2-non-osi/Platform/CIX/Sky1/FlashTool/FlashUpdate.efi";
const TOOLS: [&str; 3] = ["FlashUpdate.efi", "MockNorFlashDxe.efi", "CixFirmwareUpdateDxe.efi"];

// %lasterror% as the shell prints it: the status without its top bit
const OK: &str = "0x0";
const INVALID: &str = "0x2";
const UNSUPPORTED: &str = "0x3";
const BAD_SIZE: &str = "0x4";
const DEVICE: &str = "0x7";
const CORRUPTED: &str = "0xA";
const NOT_FOUND: &str = "0xE";
const ABORTED: &str = "0x15";
const INCOMPATIBLE: &str = "0x19";
const SECURITY: &str = "0x1A";

// --- images -----------------------------------------------------------------

type Entry = (u32, u32, u32); // type, base, length

fn entries(img: &[u8]) -> Vec<Entry> {
    assert_eq!(u32le(img, 0x100000), 0x55AA_55AA, "no firmware header");
    (0..u32le(img, 0x100008) as usize)
        .map(|i| {
            let o = 0x100010 + 16 * i;
            (u32le(img, o), u32le(img, o + 4), u32le(img, o + 8))
        })
        .collect()
}

fn entry(img: &[u8], typ: u32) -> (usize, usize) {
    let e = entries(img).into_iter().find(|e| e.0 == typ).expect("entry type");
    (e.1 as usize, e.2 as usize)
}

fn part(img: &[u8], typ: u32) -> Vec<u8> {
    let (b, n) = entry(img, typ);
    img[b..b + n].to_vec()
}

fn padded(img: &[u8]) -> Vec<u8> {
    let mut v = img.to_vec();
    v.resize(FLASH, 0xFF);
    v
}

fn with_bytes(img: &[u8], off: usize, data: &[u8]) -> Vec<u8> {
    let mut v = img.to_vec();
    v[off..off + data.len()].copy_from_slice(data);
    v
}

fn with_header_field(img: &[u8], index: usize, value: u32) -> Vec<u8> {
    let mut v = img.to_vec();
    put32(&mut v, 0x100000 + 4 * index, value);
    v
}

fn with_entry_field(img: &[u8], typ: u32, field: usize, value: u32) -> Vec<u8> {
    let i = entries(img).iter().position(|e| e.0 == typ).unwrap();
    let mut v = img.to_vec();
    put32(&mut v, 0x100010 + 16 * i + 4 * field, value);
    v
}

/// An OTA package as cix_package_tool -O makes it (scripts/open/cixfw.py):
/// the header (ControlFlag bit 31), then the entries back to back.  `base`
/// puts the header's address of every entry elsewhere.
fn ota(img: &[u8], types: &[u32], base: Option<u32>) -> Vec<u8> {
    let sel: Vec<Entry> = entries(img).into_iter().filter(|e| types.contains(&e.0)).collect();
    let mut out = Vec::new();
    for v in [0x55AA_55AA, u32le(img, 0x100004), sel.len() as u32, 0x8000_0000] {
        out.extend_from_slice(&v.to_le_bytes());
    }
    for &(t, b, n) in &sel {
        for v in [t, base.unwrap_or(b), n, 0] {
            out.extend_from_slice(&v.to_le_bytes());
        }
    }
    for &(_, b, n) in &sel {
        out.extend_from_slice(&img[b as usize..(b + n) as usize]);
    }
    out
}

/// CIX's tool with the one routine that drives the board's UART made a
/// no-op: a SerialPortLib constructor that programs the PL011 at
/// 0x040d0000 (CIX's console) and waits on its flag register.  Under QEMU
/// that address is flash, the wait never ends and the tool prints nothing.
pub fn without_uart(efi: &[u8]) -> (Vec<u8>, Vec<usize>) {
    let mut d = efi.to_vec();
    let mut starts = Vec::new();
    let mut i = 0x1000;
    while i + 4 <= d.len() {
        if u32le(&d, i) & 0xFFFF_FFE0 == 0xF2A0_81A0 {
            // movk xN, #0x40d, lsl #16: back to the function's first instruction
            let mut j = i;
            while j > 0x1000 {
                let w = u32le(&d, j - 4);
                if w == 0xD65F_03C0 || w & 0xFC00_0000 == 0x1400_0000 {
                    break; // ret, b
                }
                j -= 4;
            }
            if u32le(&d, j) & 0xFFC0_7FFF == 0xA980_7BFD && !starts.contains(&j) {
                starts.push(j); // stp x29, x30, [sp, #-n]!
            }
        }
        i += 4;
    }
    for &j in &starts {
        put32(&mut d, j, 0xD280_0000); // mov x0, #0
        put32(&mut d, j + 4, 0xD65F_03C0); // ret
    }
    (d, starts)
}

// --- checks -----------------------------------------------------------------

struct Check<'a> {
    run: &'a Run,
    failures: Vec<String>,
    note: Option<String>,
}

impl Check<'_> {
    fn ok(&mut self, cond: bool, what: impl Into<String>) {
        if !cond {
            self.failures.push(what.into());
        }
    }

    fn step(&self, i: usize) -> (&str, &str, Option<&str>) {
        self.run.steps.get(i).map_or(("", "", None), |(c, o, s)| (c.as_str(), o.as_str(), s.as_deref()))
    }

    fn status(&mut self, i: usize, want: &str) {
        let (c, _, s) = self.step(i);
        let msg = format!("step {i} `{c}`: status {s:?}, want {want}");
        self.ok(s == Some(want), msg);
    }

    fn says(&mut self, i: usize, texts: &[&str]) {
        let (c, o, _) = self.step(i);
        let missing: Vec<String> = texts.iter().filter(|t| !o.contains(*t)).map(|t| format!("step {i} `{c}`: no '{t}'")).collect();
        self.failures.extend(missing);
    }

    fn not_says(&mut self, i: usize, texts: &[&str]) {
        let (c, o, _) = self.step(i);
        let found: Vec<String> = texts.iter().filter(|t| o.contains(*t)).map(|t| format!("step {i} `{c}`: says '{t}'")).collect();
        self.failures.extend(found);
    }

    fn flash(&mut self, want: &[u8]) {
        self.file_is("final.bin", want);
    }

    fn file_is(&mut self, name: &str, want: &[u8]) {
        match self.run.file(name) {
            None => self.failures.push(format!("{name} was not written")),
            Some(got) if got != want => {
                let at = got.iter().zip(want).position(|(a, b)| a != b);
                self.failures.push(match at {
                    Some(o) => format!("{name}: differs from what it should hold, first at {o:#x}"),
                    None => format!("{name}: {:#x} bytes, want {:#x}", got.len(), want.len()),
                });
            }
            _ => {}
        }
    }
}

// --- scenarios --------------------------------------------------------------

type CheckFn = Box<dyn Fn(&mut Check) + Send + Sync>;

struct Scenario {
    name: String,
    nor: Vec<u8>,
    commands: Vec<String>,
    files: Vec<(String, Vec<u8>)>,
    final_dump: bool,
    check: CheckFn,
}

struct Images {
    b: Vec<u8>,  // opi6: chain B
    b2: Vec<u8>, // opi6plus: chain B
    a: Vec<u8>,  // orion-o6: chain A
}

fn scenarios(im: &Images, vendors: usize) -> Vec<Scenario> {
    let (b, b2, a) = (&im.b, &im.b2, &im.a);
    let (nb, nb2, na) = (padded(b), padded(b2), padded(a));
    let mut s: Vec<Scenario> = Vec::new();
    let mut add = |name: &str, nor: &[u8], cmds: &[&str], files: Vec<(&str, Vec<u8>)>, check: CheckFn| {
        s.push(Scenario {
            name: name.into(),
            nor: nor.to_vec(),
            commands: cmds.iter().map(|c| c.to_string()).collect(),
            files: files.into_iter().map(|(n, d)| (n.to_string(), d)).collect(),
            final_dump: true,
            check,
        });
    };

    // ---- the open tool ------------------------------------------------------
    let f = nb.clone();
    add(
        "help",
        &nb,
        &["FlashUpdate.efi", "FlashUpdate.efi -?", "FlashUpdate.efi -x", "FlashUpdate.efi -f",
          "FlashUpdate.efi -f a.bin -s b.bin 7", "FlashUpdate.efi -f a.bin extra"],
        vec![],
        Box::new(move |c| {
            c.status(0, OK);
            c.says(0, &["FlashUpdate -f <image> [-n]", "FlashUpdate -dump <file>"]);
            c.says(1, &["Writes and reads the SPI NOR flash", "-dump"]); // the shell's help, from HII
            c.status(2, INVALID);
            c.says(2, &["Unknown option"]);
            c.status(3, INVALID);
            c.status(4, INVALID);
            c.says(4, &["at a time"]);
            c.status(5, INVALID);
            c.says(5, &["Unexpected argument: extra"]);
            c.flash(&f);
        }),
    );

    let f = nb.clone();
    add("info", &nb, &["FlashUpdate.efi -i"], vec![], Box::new(move |c| {
        c.status(0, OK);
        c.says(0, &["Update driver: CIX_FW_UPDATE_PROTOCOL, version 2", "NOR flash: media 0, 0x800000 bytes",
                    "Firmware header at 0x100000, 8 entries", "keys fb3f60e4/fb3f60e4 (chain B)",
                    "Running UEFI: mock-running-version", "UEFI in the flash: 2026Q3"]);
        c.not_says(0, &["BAD"]);
        c.flash(&f);
    }));

    add("info-chain-a", &na, &["FlashUpdate.efi -i"], vec![], Box::new(|c| {
        c.status(0, OK);
        c.says(0, &["keys c6d0e93f/5672dfd9 (chain A)"]);
    }));

    let f = nb2.clone();
    add("full-same-chain", &nb, &["FlashUpdate.efi -f new.bin -n"], vec![("new.bin", b2.clone())], Box::new(move |c| {
        c.status(0, OK);
        c.says(0, &["full flash image, 8 entries", "Signing chain: fb3f60e4/fb3f60e4 (chain B), the same",
                    "Running UEFI: mock-running-version", "Image UEFI:   2026Q3", "%] Processing...",
                    "Read back: the flash holds the image.", "Flash update success.", "runs from the next reset"]);
        c.flash(&f);
    }));

    let f = nb.clone();
    add("full-other-chain", &nb, &["FlashUpdate.efi -f a.bin -n"], vec![("a.bin", a.clone())], Box::new(move |c| {
        c.status(0, SECURITY);
        c.says(0, &["c6d0e93f/5672dfd9 (chain A)", "fb3f60e4/fb3f60e4 (chain B)", "Refused. -force"]);
        c.not_says(0, &["Writing"]);
        c.flash(&f);
    }));

    let f = na.clone();
    add("full-other-chain-force", &nb, &["FlashUpdate.efi -f a.bin -n -force"], vec![("a.bin", a.clone())],
        Box::new(move |c| {
            c.status(0, OK);
            c.says(0, &["-force: writing it anyway.", "Flash update success."]);
            c.flash(&f);
        }));

    add("full-reset", &nb, &["FlashUpdate.efi -f new.bin"], vec![("new.bin", b2.clone())], Box::new(|c| {
        c.says(0, &["Flash update success.", "System will be reset..."]);
        let reset_by_shell = c.run.log.contains("Reset with");
        c.ok(!reset_by_shell, "the shell's reset -s ran: the tool did not reset");
    }));

    let (bl1, _) = entry(b2, 1);
    let (bl3, _) = entry(b2, 7);
    let (sec3, _) = entry(b2, 3);
    let mut header0 = Vec::new();
    for v in [0x55AA_55AAu32, 1, 1, 0, 7, 0x3fe000, 16, 0] {
        header0.extend_from_slice(&v.to_le_bytes());
    }
    let mut larger = b2.clone();
    larger.extend_from_slice(&[0xFF; 0x1000]);
    let bad: Vec<(&str, Vec<u8>, &str, &str)> = vec![
        ("not-an-image", vec![0x12; 0x200000], INVALID, "Not a Sky1 flash image"),
        ("too-many-entries", with_header_field(b2, 2, 11), INVALID, "lists 11 entries; CIX's driver takes 1 to 10"),
        ("no-entries", with_header_field(b2, 2, 0), INVALID, "lists 0 entries"),
        ("misaligned", with_entry_field(b2, 3, 1, sec3 as u32 + 0x10), INVALID, "is not 4 KiB aligned"),
        ("past-end", b2[..bl3 + 0x1000].to_vec(), INVALID, "past the end of the file"),
        ("bad-bl1", with_bytes(b2, bl1, b"XXXXXXXX"), CORRUPTED, "BAD"),
        ("bad-bl3", with_bytes(b2, bl3, &[0; 4]), CORRUPTED, "does not start the way its type does"),
        ("header-at-0", with_bytes(b2, 0, &header0), UNSUPPORTED, "without the OTA flag"),
        ("larger-than-flash", larger, BAD_SIZE, "larger than the flash"),
    ];
    for (key, img, want, text) in bad {
        let f = nb.clone();
        add(&format!("refuse-{key}"), &nb, &["FlashUpdate.efi -f x.bin -n"], vec![("x.bin", img)], Box::new(move |c| {
            c.status(0, want);
            c.says(0, &[text]);
            c.not_says(0, &["Writing"]);
            c.flash(&f);
        }));
    }

    let (b3, n3) = entry(b2, 7);
    let f = with_bytes(&nb, b3, &b2[b3..b3 + n3]);
    add("ota", &nb, &["FlashUpdate.efi -f ota.bin -n"], vec![("ota.bin", ota(b2, &[7], None))], Box::new(move |c| {
        c.status(0, OK);
        c.says(0, &["OTA package, 1 entries", "Flash update success."]);
        c.flash(&f);
    }));

    let f = nb.clone();
    add("ota-layout", &nb, &["FlashUpdate.efi -f ota.bin -n"], vec![("ota.bin", ota(b2, &[7], Some(0x400000)))],
        Box::new(move |c| {
            c.status(0, INCOMPATIBLE);
            c.says(0, &["elsewhere on the flash"]);
            c.flash(&f);
        }));

    let f = with_bytes(&nb, b3, &b2[b3..b3 + n3]);
    add("single-bl3", &nb, &["FlashUpdate.efi -s new.bin 7"], vec![("new.bin", b2.clone())], Box::new(move |c| {
        c.status(0, OK);
        c.says(0, &["type 7 (bootloader3 (UEFI))", "Read back: the flash holds the entry.",
                    "Single firmware type 7 update success."]);
        c.flash(&f);
    }));

    let (bl2, _) = entry(b2, 2);
    let f = nb.clone();
    add("single-bl2-downgrade", &nb, &["FlashUpdate.efi -s old.bin 2"], vec![("old.bin", with_bytes(b2, bl2 + 4, &[0; 4]))],
        Box::new(move |c| {
            c.status(0, ABORTED);
            c.says(0, &["status 0x0206, type 2: older than the version on the flash"]);
            c.not_says(0, &["success"]);
            c.flash(&f);
        }));

    let f = nb.clone();
    add("single-refused-types", &nb,
        &["FlashUpdate.efi -s new.bin 100", "FlashUpdate.efi -s new.bin 6", "FlashUpdate.efi -s new.bin",
          "FlashUpdate.efi -s new.bin x"],
        vec![("new.bin", b2.clone())],
        Box::new(move |c| {
            c.status(0, UNSUPPORTED);
            c.says(0, &["-s writes types 1, 2, 3, 4 and 7"]);
            c.status(1, UNSUPPORTED);
            c.status(2, INVALID);
            c.status(3, INVALID);
            c.flash(&f);
        }));

    let f = nb.clone();
    add("single-bl1-other-chain", &nb, &["FlashUpdate.efi -s a.bin 1"], vec![("a.bin", a.clone())], Box::new(move |c| {
        c.status(0, SECURITY);
        c.flash(&f);
    }));

    // the board's own configurations, one byte changed so the write shows
    let (mb, mn) = entry(b, 3);
    let (pb, _) = entry(b, 4);
    let mut mem = part(b, 3);
    *mem.last_mut().unwrap() ^= 0x5A;
    let mut pm = part(b, 4);
    *pm.last_mut().unwrap() ^= 0x5A;
    let mut mem4k = mem.clone();
    mem4k.resize(0x1000, 0);
    let mut big = mem.clone();
    big.resize(0x1001, 0);
    let mut long = mem.clone();
    long.resize(mn + 0x10, 0);
    let mut want = with_bytes(&nb, mb, &mem4k);
    want = with_bytes(&want, pb, &pm);
    add("mem-pm", &nb,
        &["FlashUpdate.efi -mem mem.bin", "FlashUpdate.efi -pm pm.bin", "FlashUpdate.efi -mem pm.bin",
          "FlashUpdate.efi -mem big.bin", "FlashUpdate.efi -mem long.bin"],
        vec![("mem.bin", mem.clone()), ("pm.bin", pm.clone()), ("big.bin", big), ("long.bin", long)],
        Box::new(move |c| {
            c.status(0, OK);
            c.says(0, &["Raw entry type 3 update success.", "Read back: the flash holds the file."]);
            c.status(1, OK);
            c.says(1, &["Raw entry type 4 update success."]);
            c.status(2, CORRUPTED);
            c.says(2, &["does not start the way a memory_config does"]);
            c.status(3, BAD_SIZE);
            c.status(4, BAD_SIZE);
            c.says(4, &["longer than the entry"]);
            c.flash(&want);
        }));

    add("mem-no-entry", &with_entry_field(&nb, 3, 0, 55), &["FlashUpdate.efi -mem mem.bin"], vec![("mem.bin", mem.clone())],
        Box::new(|c| {
            c.status(0, NOT_FOUND);
            c.says(0, &["has no such entry; CIX's driver would write it to an undefined address"]);
        }));

    let (m3, l7, l100, f) = (part(b, 3), part(b, 7), part(b, 100), nb.clone());
    add("read", &nb,
        &["FlashUpdate.efi -r 3 m.bin", "FlashUpdate.efi -r 7", "FlashUpdate.efi -r 5", "FlashUpdate.efi -r 11",
          "FlashUpdate.efi -r 3 m.bin"],
        vec![],
        Box::new(move |c| {
            c.status(0, OK);
            c.file_is("m.bin", &m3);
            c.file_is("BootLoader3.bin", &l7);
            c.status(2, OK);
            c.file_is("Nvram.bin", &l100);
            c.status(3, NOT_FOUND);
            c.status(4, OK); // replaces m.bin
            c.flash(&f);
        }));

    let fail_at = 0x300000;
    let (old, new) = (nb.clone(), nb2.clone());
    add("write-fails", &nb, &["FlashUpdate.efi -f new.bin -n"],
        vec![("new.bin", b2.clone()), ("mockfail.txt", b"300000".to_vec())],
        Box::new(move |c| {
            c.status(0, DEVICE);
            c.says(0, &["status 0x0014, type 0: flash write failed", "partly written image"]);
            c.not_says(0, &["success"]);
            // the driver writes 128 KiB sections: the image up to the failing one, the old flash after
            let want = [&new[..fail_at], &old[fail_at..]].concat();
            c.flash(&want);
        }));

    add("verify-fails", &nb, &["FlashUpdate.efi -f new.bin -n"],
        vec![("new.bin", b2.clone()), ("mockflip.txt", b"200010".to_vec())],
        Box::new(|c| {
            c.status(0, DEVICE);
            c.says(0, &["status 0x0015, type 0: read-back after the write differs", "partly written image"]);
        }));

    // ---- CIX's tools on the same inputs --------------------------------------
    for i in 0..vendors {
        let t = format!("FlashUpdateCix{i}.efi");
        let tag = format!("cix{i}");
        let cmd = |args: &str| format!("{t} {args}");
        // v1.04 reads the percentage CIX's 2026Q3 driver passes to the
        // progress callback as a pointer (to a FIRMWARE_PROGRAM_STATUS)
        let crashes = |c: &mut Check| -> bool {
            if c.run.crashed && c.step(0).1.contains("Utility v1.04") {
                c.note = Some("v1.04: Synchronous Exception in its progress callback, mid-write".into());
                return true;
            }
            false
        };

        let f = nb2.clone();
        add(&format!("{tag}-full-same-chain"), &nb, &[&cmd("-f new.bin -n")], vec![("new.bin", b2.clone())],
            Box::new(move |c| {
                if crashes(c) {
                    return;
                }
                c.says(0, &["Flash update success."]);
                c.flash(&f); // what the open tool writes, byte for byte
            }));

        let f = na.clone();
        add(&format!("{tag}-full-other-chain"), &nb, &[&cmd("-f a.bin -n")], vec![("a.bin", a.clone())],
            Box::new(move |c| {
                if crashes(c) {
                    return;
                }
                c.says(0, &["Flash update success."]); // no check: a chain-B board gets a chain-A bootloader1
                c.flash(&f);
            }));

        add(&format!("{tag}-write-fails"), &nb, &[&cmd("-f new.bin -n")],
            vec![("new.bin", b2.clone()), ("mockfail.txt", b"300000".to_vec())],
            Box::new(move |c| {
                if crashes(c) {
                    return;
                }
                c.says(0, &["Status:14"]);
                let success = c.step(0).1.contains("Flash update success.");
                c.note = Some(if success { "says success after the failed write" } else { "reports the failure" }.into());
            }));

        let nb_ = nb.clone();
        add(&format!("{tag}-ota"), &nb, &[&cmd("-f ota.bin -n")], vec![("ota.bin", ota(b2, &[7], None))],
            Box::new(move |c| {
                let wrote = c.run.file("final.bin") != Some(&nb_[..]);
                c.note = Some(if wrote { "writes the OTA package" } else { "refuses the OTA package" }.into());
            }));

        let f = with_bytes(&nb, b3, &b2[b3..b3 + n3]);
        add(&format!("{tag}-single-bl3"), &nb, &[&cmd("-s new.bin 7")], vec![("new.bin", b2.clone())],
            Box::new(move |c| {
                c.flash(&f);
                let out = c.step(0).1.to_string();
                let typ = out.split("Single firmware type ").nth(1).and_then(|r| r.split(' ').next()).map(str::to_string);
                c.note = Some(match typ {
                    Some(t) => format!("reports \"Single firmware type {t} update success\""),
                    None => "no success line".into(),
                });
            }));

        let f = with_bytes(&nb, mb, &mem4k);
        add(&format!("{tag}-mem"), &nb, &[&cmd("-mem mem4k.bin")], vec![("mem4k.bin", mem4k.clone())],
            Box::new(move |c| c.flash(&f)));

        add(&format!("{tag}-read"), &nb, &[&cmd("-r 3")], vec![],
            Box::new(|c| c.says(0, &["Read Firmware Header fail"]))); // FirmwareReadNull in the RELEASE driver

        let f = nb.clone();
        add(&format!("{tag}-not-an-image"), &nb, &[&cmd("-f x.bin -n")], vec![("x.bin", vec![0x12; 0x200000])],
            Box::new(move |c| {
                c.flash(&f);
                let said: Vec<&str> = c.step(0).1.lines().filter(|l| !l.starts_with(['=', ' '])).collect();
                c.note = Some(format!("says {:?}", said.join(" / ")));
            }));
    }
    // it resets: no shell after it to save the flash
    for sc in s.iter_mut().filter(|sc| sc.name == "full-reset") {
        sc.final_dump = false;
    }
    s
}

// --- running ------------------------------------------------------------------

fn build(root: &Path) -> Result<(), String> {
    let dockerfile = std::fs::read(root.join("docker/Dockerfile")).map_err(|e| e.to_string())?;
    let tag: String = crate::util::hex(&crate::util::sha256(&dockerfile)).chars().take(12).collect();
    let pp = ["edk2-project", "edk2", "edk2-platforms", "edk2-non-osi", "edk2-platforms/Silicon/Intel"]
        .map(|p| format!("/work/{p}"))
        .join(":");
    let jobs = std::thread::available_parallelism().map_or(4, |n| n.get());
    let script = format!(
        "set -e; export WORKSPACE=/work PACKAGES_PATH={pp} EDK_TOOLS_PATH=/work/edk2/BaseTools \
         CONF_PATH=/work/Conf PYTHON_COMMAND=python3; source edk2/edksetup.sh --reconfig >/dev/null; \
         build -a AARCH64 -t GCC5 -b RELEASE -p {DSC} -n {jobs} -q"
    );
    let uid = String::from_utf8_lossy(&std::process::Command::new("id").arg("-u").output().map_err(|e| e.to_string())?.stdout)
        .trim()
        .to_string();
    let gid = String::from_utf8_lossy(&std::process::Command::new("id").arg("-g").output().map_err(|e| e.to_string())?.stdout)
        .trim()
        .to_string();
    let st = std::process::Command::new("docker")
        .args(["run", "--rm", "--user", &format!("{uid}:{gid}"), "-e", "HOME=/tmp", "-v"])
        .arg(format!("{}:/work", root.display()))
        .args(["-w", "/work", &format!("edk2-cix-build:{tag}"), "bash", "-c", &script])
        .status()
        .map_err(|e| format!("docker: {e}"))?;
    if !st.success() {
        return Err("the build in the container failed".into());
    }
    Ok(())
}

pub fn main(args: &[String]) -> Result<i32, String> {
    let a = Args::parse(args, &["--vendor", "--jobs", "--only"])?;
    a.check(&["--build", "--vendor", "--jobs", "--only", "-v"])?;
    let root = root();
    if a.flag("--build") {
        build(&root)?;
    }
    let tools: Vec<(String, Vec<u8>)> = TOOLS
        .iter()
        .map(|t| {
            std::fs::read(root.join(BUILD).join(t))
                .map(|d| (t.to_string(), d))
                .map_err(|_| format!("{BUILD}/{t} missing: run with --build"))
        })
        .collect::<Result<_, _>>()?;
    let firmware = qemu::FIRMWARES
        .iter()
        .map(PathBuf::from)
        .find(|p| p.exists())
        .ok_or("no edk2-aarch64-code.fd (QEMU's AArch64 UEFI)")?;
    let mut vendors = vec![root.join(CIX_TOOL)];
    vendors.extend(a.all("--vendor").iter().map(PathBuf::from));
    let mut disk_common = tools;
    for (i, v) in vendors.iter().enumerate() {
        let efi = std::fs::read(v).map_err(|e| format!("{}: {e}", v.display()))?;
        let (patched, at) = without_uart(&efi);
        if a.flag("-v") {
            eprintln!("{}: UART constructor at {:x?} made a no-op", v.display(), at);
        }
        disk_common.push((format!("FlashUpdateCix{i}.efi"), patched));
    }
    let read = |b: &str| {
        std::fs::read(root.join(format!("dist/{b}_2026Q3.bin"))).map_err(|_| format!("dist/{b}_2026Q3.bin missing: ./build.sh {b}"))
    };
    let im = Images { b: read("opi6")?, b2: read("opi6plus")?, a: read("orion-o6")? };
    let only = a.opt("--only").map(str::to_string);
    let todo: Vec<Scenario> =
        scenarios(&im, vendors.len()).into_iter().filter(|s| only.as_ref().is_none_or(|o| s.name.contains(o.as_str()))).collect();
    let out = root.join("out/emu/flashupdate");
    let jobs = a.int("--jobs").map_or_else(|| std::thread::available_parallelism().map_or(2, |n| n.get() / 2).max(1), |n| n as usize);

    let next = AtomicUsize::new(0);
    let results: Mutex<Vec<(usize, Vec<String>, Option<String>)>> = Mutex::new(Vec::new());
    std::thread::scope(|sc| {
        for _ in 0..jobs {
            sc.spawn(|| loop {
                let i = next.fetch_add(1, Ordering::SeqCst);
                let Some(s) = todo.get(i) else { break };
                let mut disk = disk_common.clone();
                disk.push(("nor.bin".into(), s.nor.clone()));
                disk.extend(s.files.iter().cloned());
                let mut commands = s.commands.clone();
                if s.final_dump {
                    commands.push("FlashUpdate.efi -dump final.bin".into());
                }
                let boot = Boot { firmware: &firmware, work: out.join(&s.name), disk, commands, timeout: Duration::from_secs(240) };
                let (failures, note) = match qemu::run(boot) {
                    Err(e) => (vec![e], None),
                    Ok(run) => {
                        let mut c = Check { run: &run, failures: Vec::new(), note: None };
                        if run.timed_out {
                            c.failures.push("QEMU timed out".into());
                        } else {
                            (s.check)(&mut c);
                        }
                        (c.failures, c.note)
                    }
                };
                results.lock().unwrap().push((i, failures, note));
            });
        }
    });
    let mut results = results.into_inner().unwrap();
    results.sort_by_key(|r| r.0);
    let mut bad = 0;
    for (i, failures, _) in &results {
        println!("{} {}", if failures.is_empty() { "ok  " } else { "FAIL" }, todo[*i].name);
        for f in failures {
            println!("       {f}");
        }
        bad += usize::from(!failures.is_empty());
    }
    for (i, _, note) in &results {
        if let Some(n) = note {
            println!("note {}: {n}", todo[*i].name);
        }
    }
    println!("{} of {} scenarios passed; logs in out/emu/flashupdate/", todo.len() - bad, todo.len());
    Ok(i32::from(bad != 0))
}
