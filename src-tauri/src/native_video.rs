use raw_window_handle::{HasWindowHandle, RawWindowHandle};
use std::ffi::c_void;
use std::ptr::null_mut;
use tauri::WebviewWindow;

#[cfg(windows)]
use windows_sys::Win32::Foundation::{GetLastError, HWND, LPARAM, LRESULT, WPARAM};
#[cfg(windows)]
use windows_sys::Win32::Graphics::Gdi::{GetStockObject, BLACK_BRUSH};
#[cfg(windows)]
use windows_sys::Win32::System::LibraryLoader::GetModuleHandleW;
#[cfg(windows)]
use windows_sys::Win32::UI::WindowsAndMessaging::{
    CreateWindowExW, DefWindowProcW, DestroyWindow, RegisterClassW, SetWindowPos, ShowWindow,
    WNDCLASSW, SW_HIDE, SW_SHOW, SWP_NOACTIVATE, SWP_NOZORDER, WS_CHILD, WS_CLIPSIBLINGS,
    WS_CLIPCHILDREN
};

#[cfg(windows)]
const CLASS_NAME: &[u16] = &[83,116,114,101,97,109,108,105,110,107,86,105,100,101,111,72,111,115,116,0];

#[cfg(windows)]
unsafe extern "system" fn video_window_proc(hwnd: HWND, message: u32, wparam: WPARAM, lparam: LPARAM) -> LRESULT {
    if message == 0x0084 {
        return -1;
    }
    DefWindowProcW(hwnd, message, wparam, lparam)
}

pub struct NativeVideo {
    hwnd: *mut c_void,
}

unsafe impl Send for NativeVideo {}
unsafe impl Sync for NativeVideo {}

impl NativeVideo {
    #[cfg(windows)]
    pub fn create(window: &WebviewWindow) -> Result<Self, String> {
        let parent = window.window_handle().map_err(|error| error.to_string())?;
        let parent_hwnd = match parent.as_raw() {
            RawWindowHandle::Win32(handle) => handle.hwnd.get() as HWND,
            _ => return Err("Требуется Windows HWND.".to_string())
        };
        unsafe {
            let instance = GetModuleHandleW(std::ptr::null());
            let class = WNDCLASSW {
                style: 0x0008,
                lpfnWndProc: Some(video_window_proc),
                cbClsExtra: 0,
                cbWndExtra: 0,
                hInstance: instance,
                hIcon: null_mut(),
                hCursor: null_mut(),
                hbrBackground: GetStockObject(BLACK_BRUSH) as _,
                lpszMenuName: std::ptr::null(),
                lpszClassName: CLASS_NAME.as_ptr()
            };
            if RegisterClassW(&class) == 0 {
                let code = windows_sys::Win32::Foundation::GetLastError();
                if code != 1410 {
                    return Err(format!("Не удалось зарегистрировать видеоповерхность: {code}"));
                }
            }
            let hwnd = CreateWindowExW(
                0,
                CLASS_NAME.as_ptr(),
                std::ptr::null(),
                WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                0,
                0,
                1,
                1,
                parent_hwnd,
                null_mut(),
                instance,
                null_mut()
            );
            if hwnd.is_null() {
                return Err(format!("Не удалось создать видеоповерхность: {}", GetLastError()));
            }
            Ok(Self { hwnd: hwnd as *mut c_void })
        }
    }

    #[cfg(not(windows))]
    pub fn create(_: &WebviewWindow) -> Result<Self, String> {
        Err("Видеоповерхность поддерживается только в Windows.".to_string())
    }

    pub fn hwnd(&self) -> *mut c_void {
        self.hwnd
    }

    #[cfg(windows)]
    pub fn set_bounds(&self, x: i32, y: i32, width: i32, height: i32) {
        if self.hwnd.is_null() {
            return;
        }
        unsafe {
            if width <= 0 || height <= 0 {
                ShowWindow(self.hwnd as HWND, SW_HIDE);
            } else {
                SetWindowPos(
                    self.hwnd as HWND,
                    null_mut(),
                    x,
                    y,
                    width,
                    height,
                    SWP_NOACTIVATE | SWP_NOZORDER
                );
            }
        }
    }

    #[cfg(not(windows))]
    pub fn set_bounds(&self, _: i32, _: i32, _: i32, _: i32) {}

    #[cfg(windows)]
    pub fn set_visible(&self, visible: bool) {
        unsafe {
            ShowWindow(self.hwnd as HWND, if visible { SW_SHOW } else { SW_HIDE });
        }
    }

    #[cfg(not(windows))]
    pub fn set_visible(&self, _: bool) {}
}

impl Drop for NativeVideo {
    fn drop(&mut self) {
        #[cfg(windows)]
        unsafe {
            if !self.hwnd.is_null() {
                DestroyWindow(self.hwnd as HWND);
                self.hwnd = null_mut();
            }
        }
    }
}
