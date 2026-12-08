use std::ffi::c_void;
use std::ptr::{null, null_mut};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::OnceLock;
use tauri::{AppHandle, Emitter};
use windows_sys::Win32::Foundation::{GetLastError, SetLastError, HWND, LPARAM, LRESULT, WPARAM};
use windows_sys::Win32::Graphics::Gdi::{BLACK_BRUSH, GetStockObject};
use windows_sys::Win32::System::LibraryLoader::GetModuleHandleW;
use windows_sys::Win32::UI::WindowsAndMessaging::{
    CreateWindowExW, DefWindowProcW, DestroyWindow, RegisterClassW, SetLayeredWindowAttributes, SetWindowPos, ShowWindow,
    WNDCLASSW, CS_DBLCLKS, MA_NOACTIVATE, SW_HIDE, SW_SHOW, SWP_NOACTIVATE,
    LWA_ALPHA, WM_LBUTTONDBLCLK, WM_LBUTTONUP, WM_MOUSEACTIVATE, WS_CHILD, WS_CLIPCHILDREN,
    WS_CLIPSIBLINGS, WS_EX_LAYERED, WS_EX_NOACTIVATE,
};

static APP: OnceLock<AppHandle> = OnceLock::new();
static IGNORE_NEXT_UP: AtomicBool = AtomicBool::new(false);

pub fn set_app_handle(handle: AppHandle) {
    let _ = APP.set(handle);
}

pub struct VideoHost {
    video: HWND,
    overlay: HWND,
    overlay_error: Option<u32>,
}

unsafe impl Send for VideoHost {}
unsafe impl Sync for VideoHost {}

impl VideoHost {
    pub fn new(parent: HWND) -> Result<Self, String> {
        if parent.is_null() {
            return Err("Не удалось получить HWND главного окна Tauri".to_string());
        }
        let instance = unsafe { GetModuleHandleW(null()) };
        if instance.is_null() {
            return Err(format!("GetModuleHandleW завершился ошибкой {}", unsafe { GetLastError() }));
        }

        register_class("StreamlinkMultistreamVideoHost", instance, Some(video_proc))?;
        register_class("StreamlinkMultistreamVideoOverlay", instance, Some(overlay_proc))?;

        let video_name = wide("StreamlinkMultistreamVideoHost");
        let overlay_name = wide("StreamlinkMultistreamVideoOverlay");
        unsafe {
            SetLastError(0);
        }
        let video = unsafe {
            CreateWindowExW(
                0,
                video_name.as_ptr(),
                null(),
                WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                0,
                0,
                1,
                1,
                parent,
                null_mut(),
                instance,
                null(),
            )
        };
        if video.is_null() {
            return Err(format!("Не удалось создать видеоповерхность Windows: {}", unsafe { GetLastError() }));
        }

        unsafe {
            SetLastError(0);
        }
        let overlay = unsafe {
            CreateWindowExW(
                WS_EX_LAYERED | WS_EX_NOACTIVATE,
                overlay_name.as_ptr(),
                null(),
                WS_CHILD | WS_CLIPSIBLINGS,
                0,
                0,
                1,
                1,
                parent,
                null_mut(),
                instance,
                null(),
            )
        };
        if overlay.is_null() {
            let error = unsafe { GetLastError() };
            return Ok(Self { video, overlay: null_mut(), overlay_error: Some(error) });
        }

        unsafe {
            SetLastError(0);
        }
        let layered = unsafe { SetLayeredWindowAttributes(overlay, 0, 1, LWA_ALPHA) };
        if layered == 0 {
            let error = unsafe { GetLastError() };
            unsafe {
                DestroyWindow(overlay);
            }
            return Ok(Self { video, overlay: null_mut(), overlay_error: Some(error) });
        }

        Ok(Self { video, overlay, overlay_error: None })
    }

    pub fn video_hwnd(&self) -> *mut c_void {
        self.video
    }

    pub fn has_overlay(&self) -> bool {
        !self.overlay.is_null()
    }

    pub fn overlay_error(&self) -> Option<u32> {
        self.overlay_error
    }

    pub fn set_bounds(&self, x: i32, y: i32, width: i32, height: i32) {
        if self.video.is_null() {
            return;
        }
        if width < 2 || height < 2 {
            return;
        }
        unsafe {
            SetWindowPos(
                self.video,
                null_mut(),
                x,
                y,
                width,
                height,
                SWP_NOACTIVATE,
            );
            if !self.overlay.is_null() {
                SetWindowPos(
                    self.overlay,
                    null_mut(),
                    x,
                    y,
                    width,
                    height,
                    SWP_NOACTIVATE,
                );
            }
        }
    }

    pub fn set_visible(&self, visible: bool) {
        if self.video.is_null() {
            return;
        }
        let command = if visible { SW_SHOW } else { SW_HIDE };
        unsafe {
            ShowWindow(self.video, command);
            if !self.overlay.is_null() {
                ShowWindow(self.overlay, command);
            }
        }
    }
}

impl Drop for VideoHost {
    fn drop(&mut self) {
        unsafe {
            if !self.overlay.is_null() {
                DestroyWindow(self.overlay);
                self.overlay = null_mut();
            }
            if !self.video.is_null() {
                DestroyWindow(self.video);
                self.video = null_mut();
            }
        }
    }
}

fn register_class(
    name: &str,
    instance: windows_sys::Win32::Foundation::HINSTANCE,
    procedure: windows_sys::Win32::UI::WindowsAndMessaging::WNDPROC,
) -> Result<(), String> {
    let class_name = wide(name);
    let class = WNDCLASSW {
        style: CS_DBLCLKS,
        lpfnWndProc: procedure,
        cbClsExtra: 0,
        cbWndExtra: 0,
        hInstance: instance,
        hIcon: null_mut(),
        hCursor: null_mut(),
        hbrBackground: unsafe { GetStockObject(BLACK_BRUSH) } as _,
        lpszMenuName: null(),
        lpszClassName: class_name.as_ptr(),
    };
    let atom = unsafe { RegisterClassW(&class) };
    if atom == 0 {
        let error = unsafe { GetLastError() };
        if error != 1410 {
            return Err(format!("RegisterClassW завершился ошибкой {error}"));
        }
    }
    Ok(())
}

unsafe extern "system" fn video_proc(
    hwnd: HWND,
    message: u32,
    wparam: WPARAM,
    lparam: LPARAM,
) -> LRESULT {
    DefWindowProcW(hwnd, message, wparam, lparam)
}

unsafe extern "system" fn overlay_proc(
    hwnd: HWND,
    message: u32,
    wparam: WPARAM,
    lparam: LPARAM,
) -> LRESULT {
    match message {
        WM_MOUSEACTIVATE => MA_NOACTIVATE as LRESULT,
        WM_LBUTTONDBLCLK => {
            IGNORE_NEXT_UP.store(true, Ordering::Release);
            if let Some(app) = APP.get() {
                let _ = app.emit("video-double-click", ());
            }
            0
        }
        WM_LBUTTONUP => {
            if !IGNORE_NEXT_UP.swap(false, Ordering::AcqRel) {
                if let Some(app) = APP.get() {
                    let _ = app.emit("video-click", ());
                }
            }
            0
        }
        _ => DefWindowProcW(hwnd, message, wparam, lparam),
    }
}

fn wide(value: &str) -> Vec<u16> {
    value.encode_utf16().chain(std::iter::once(0)).collect()
}