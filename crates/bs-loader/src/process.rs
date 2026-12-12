//! Process and module discovery — parity with `core/process.hpp`.

use std::thread;
use std::time::Duration;

use crate::console;
use crate::sys::{
    self, INVALID_HANDLE_VALUE, ModuleEntry32W, OwnedHandle, ProcessEntry32W, TH32CS_SNAPMODULE,
    TH32CS_SNAPMODULE32, TH32CS_SNAPPROCESS,
};

/// Finds the first process whose executable name matches, case-insensitively.
pub fn find_by_name(name: &str) -> Option<u32> {
    // SAFETY: snapshot handle is checked and released by OwnedHandle.
    unsafe {
        let snapshot = sys::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        let snapshot = OwnedHandle::new(snapshot)?;
        if snapshot.raw() == INVALID_HANDLE_VALUE {
            return None;
        }

        let mut entry = ProcessEntry32W::new();
        if sys::Process32FirstW(snapshot.raw(), &mut entry) == 0 {
            return None;
        }

        loop {
            if sys::from_wide(&entry.sz_exe_file).eq_ignore_ascii_case(name) {
                return Some(entry.th32_process_id);
            }
            if sys::Process32NextW(snapshot.raw(), &mut entry) == 0 {
                return None;
            }
        }
    }
}

/// A module loaded in the target, as the target's own loader sees it.
#[derive(Clone, Debug)]
pub struct ModuleInfo {
    pub name: String,
    pub base: usize,
    pub size: usize,
}

/// Enumerates the target's module list. Empty when the snapshot fails, which
/// is what a protected or exiting process looks like.
pub fn modules(pid: u32) -> Vec<ModuleInfo> {
    let mut found = Vec::new();
    // SAFETY: snapshot handle is checked and released by OwnedHandle.
    unsafe {
        let snapshot = sys::CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
        let Some(snapshot) = OwnedHandle::new(snapshot) else {
            return found;
        };

        let mut entry = ModuleEntry32W::new();
        if sys::Module32FirstW(snapshot.raw(), &mut entry) == 0 {
            return found;
        }

        loop {
            found.push(ModuleInfo {
                name: sys::from_wide(&entry.mod_name),
                base: entry.mod_base_addr as usize,
                size: entry.mod_base_size as usize,
            });
            if sys::Module32NextW(snapshot.raw(), &mut entry) == 0 {
                return found;
            }
        }
    }
}

/// Finds a module by file name, case-insensitively.
pub fn find_module(pid: u32, module_name: &str) -> Option<ModuleInfo> {
    modules(pid)
        .into_iter()
        .find(|module| module.name.eq_ignore_ascii_case(module_name))
}

/// The module whose image contains `address`.
pub fn module_owner(pid: u32, address: usize) -> Option<ModuleInfo> {
    modules(pid)
        .into_iter()
        .find(|module| address >= module.base && address < module.base.saturating_add(module.size))
}

/// True when a module is already listed in the target's module list.
#[allow(dead_code)] // readiness check; the shipped flow injects without it
pub fn is_module_loaded(pid: u32, module_name: &str) -> bool {
    // SAFETY: snapshot handle is checked and released by OwnedHandle.
    unsafe {
        let snapshot = sys::CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
        let Some(snapshot) = OwnedHandle::new(snapshot) else {
            return false;
        };

        let mut entry = ModuleEntry32W::new();
        if sys::Module32FirstW(snapshot.raw(), &mut entry) == 0 {
            return false;
        }

        loop {
            let current = sys::from_wide(&entry.mod_name);
            if current.eq_ignore_ascii_case(module_name) {
                console::success(&format!(
                    "Found Module at base address: 0x{:X}",
                    entry.mod_base_addr as usize
                ));
                return true;
            }
            if sys::Module32NextW(snapshot.raw(), &mut entry) == 0 {
                return false;
            }
        }
    }
}

/// Polls for a module for up to `timeout_seconds`. Unused by the default flow
/// (the game unpacks its own modules), kept for the readiness check.
#[allow(dead_code)]
pub fn wait_for_module(pid: u32, module_name: &str, timeout_seconds: u32) -> bool {
    console::info("Waiting for Module to Load");

    for _ in 0..timeout_seconds * 2 {
        if is_module_loaded(pid, module_name) {
            console::success(&format!("{module_name} is now loaded!"));
            return true;
        }
        thread::sleep(Duration::from_millis(500));
    }

    false
}

#[cfg(test)]
mod tests {
    use super::*;

    /// The snapshot layout is only proven by reading a real module table: a
    /// misordered `MODULEENTRY32W` still passes its `dw_size` check and returns
    /// the PID as the image base.
    #[test]
    fn snapshot_reports_our_own_image() {
        // SAFETY: a null name asks for this process's own executable module.
        let expected = unsafe { sys::GetModuleHandleA(std::ptr::null()) } as usize;
        assert!(expected != 0, "GetModuleHandleA(self) failed");

        let found = modules(std::process::id())
            .into_iter()
            .find(|module| module.base == expected)
            .expect("own image is not in the module snapshot");

        assert!(found.name.to_ascii_lowercase().ends_with(".exe"));
        assert!(
            found.size > 0x1_0000,
            "implausible image size {} for {}",
            found.size,
            found.name
        );
        assert_eq!(found.base % 0x1000, 0, "image base is not page aligned");

        let owner = module_owner(std::process::id(), found.base + 0x1000)
            .expect("image does not own its own code");
        assert_eq!(owner.base, found.base);
    }
}
