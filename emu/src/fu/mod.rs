// SPDX-License-Identifier: BSD-2-Clause-Patent
//! FlashUpdate under QEMU: the open shell tool
//! (edk2-project/Platform/CIX/Sky1/Application/FlashUpdate) and CIX's, on
//! CIX's real update driver (FwUpdateProtocolDxe, built RELEASE as on the
//! boards) and a Sky1 NOR flash in RAM (Test/MockNorFlashDxe), in QEMU's
//! AArch64 UEFI.  Unlike the other emulators here this one does not
//! interpret a CPU of its own: the tools are UEFI applications and QEMU's
//! firmware runs them; what this module does is build the disks, drive
//! the shell and judge what each scenario did to the flash.

mod fat;
mod qemu;
mod test;

pub const USAGE: &str = "FlashUpdate (UEFI shell tool, under QEMU):\n\
    \x20 fu-test [--build] [--vendor CIX_FlashUpdate.efi ...] [--jobs N] [--only TEXT] [-v]\n\
    \x20                                         the open tool and CIX's on CIX's update driver";

/// Run `cmd` if it is one of this module's commands; None otherwise.
pub fn command(cmd: &str, rest: &[String]) -> Option<i32> {
    let r = match cmd {
        "fu-test" => test::main(rest),
        _ => return None,
    };
    Some(r.unwrap_or_else(|e| {
        eprintln!("fu-test: {e}");
        2
    }))
}
