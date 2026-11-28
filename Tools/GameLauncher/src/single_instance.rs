//! Process-wide single-instance guard for the Game Launcher.
//!
//! The interactive UI is egui (not a Tauri `Builder` runtime), so
//! `tauri-plugin-single-instance` cannot be registered. This module mirrors
//! that plugin's Windows behavior: a named mutex keyed to the Tauri
//! `identifier`, plus focusing the existing window when a second launch is
//! attempted.

/// Matches `tauri.conf.json` `identifier` (dots/dashes normalized like the plugin).
const MUTEX_NAME: &str = "Local\\com.cncgeneralszhreforged.gamelauncher.SingleInstance";
const WINDOW_TITLE: &str = "Generals 64bit";

/// Holds the OS lock for the lifetime of the primary process.
pub struct Guard {
    #[cfg(windows)]
    _mutex: windows::MutexHandle,
}

/// Try to become the sole running instance.
///
/// Returns `Some(guard)` for the primary process. Returns `None` when another
/// instance already holds the lock (caller should focus that window and exit).
pub fn try_acquire() -> Option<Guard> {
    #[cfg(windows)]
    {
        windows::try_acquire_mutex(MUTEX_NAME).map(|handle| Guard { _mutex: handle })
    }
    #[cfg(not(windows))]
    {
        // Desktop packaging target is Windows; allow multi-instance elsewhere
        // so `cargo check` / CI on other hosts still compile and run.
        Some(Guard {})
    }
}

/// Bring an already-running launcher window to the foreground (best-effort).
pub fn focus_existing() {
    #[cfg(windows)]
    windows::focus_window_by_title(WINDOW_TITLE);
}

/// Show a hidden/minimized launcher window and focus it (best-effort).
///
/// Used after the game exits: egui may not pump while `Visible(false)`, so the
/// wait thread calls this via Win32 instead of relying on `ViewportCommand`.
pub fn show_and_focus() {
    #[cfg(windows)]
    windows::show_and_focus_window_by_title(WINDOW_TITLE);
}

#[cfg(windows)]
mod windows {
    use std::os::windows::ffi::OsStrExt;
    use std::ffi::OsStr;
    use windows_sys::Win32::Foundation::{
        CloseHandle, GetLastError, ERROR_ALREADY_EXISTS, HANDLE, HWND,
    };
    use windows_sys::Win32::System::Threading::CreateMutexW;
    use windows_sys::Win32::UI::WindowsAndMessaging::{
        FindWindowW, IsIconic, IsWindowVisible, SetForegroundWindow, ShowWindow, SW_RESTORE,
        SW_SHOW,
    };

    pub struct MutexHandle(HANDLE);

    impl Drop for MutexHandle {
        fn drop(&mut self) {
            if !self.0.is_null() {
                unsafe {
                    CloseHandle(self.0);
                }
            }
        }
    }

    fn wide_null(s: &str) -> Vec<u16> {
        OsStr::new(s)
            .encode_wide()
            .chain(std::iter::once(0))
            .collect()
    }

    pub fn try_acquire_mutex(name: &str) -> Option<MutexHandle> {
        let wide = wide_null(name);
        unsafe {
            let handle = CreateMutexW(std::ptr::null(), 0, wide.as_ptr());
            if handle.is_null() {
                return None;
            }
            if GetLastError() == ERROR_ALREADY_EXISTS {
                CloseHandle(handle);
                return None;
            }
            Some(MutexHandle(handle))
        }
    }

    pub fn focus_window_by_title(title: &str) {
        let wide = wide_null(title);
        unsafe {
            let hwnd: HWND = FindWindowW(std::ptr::null(), wide.as_ptr());
            if hwnd.is_null() {
                return;
            }
            if IsIconic(hwnd) != 0 {
                ShowWindow(hwnd, SW_RESTORE);
            }
            SetForegroundWindow(hwnd);
        }
    }

    pub fn show_and_focus_window_by_title(title: &str) {
        let wide = wide_null(title);
        unsafe {
            let hwnd: HWND = FindWindowW(std::ptr::null(), wide.as_ptr());
            if hwnd.is_null() {
                return;
            }
            if IsWindowVisible(hwnd) == 0 || IsIconic(hwnd) != 0 {
                ShowWindow(hwnd, SW_SHOW);
                ShowWindow(hwnd, SW_RESTORE);
            }
            SetForegroundWindow(hwnd);
        }
    }
}
