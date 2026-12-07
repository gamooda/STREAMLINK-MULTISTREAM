use libloading::Library;
use std::ffi::{c_char, c_void, CString};
use std::path::Path;

#[cfg(windows)]
use std::os::windows::ffi::OsStrExt;

#[cfg(windows)]
use windows_sys::Win32::System::LibraryLoader::SetDllDirectoryW;

type Instance = *mut c_void;
type Player = *mut c_void;
type Media = *mut c_void;

#[derive(Clone, Copy)]
pub struct PlaybackInfo {
    pub state: i32,
    pub time: i64,
    pub has_video: bool,
}

#[cfg(windows)]
struct Api {
    new_instance: unsafe extern "C" fn(i32, *const *const c_char) -> Instance,
    release_instance: unsafe extern "C" fn(Instance),
    error_message: unsafe extern "C" fn() -> *const c_char,
    new_player: unsafe extern "C" fn(Instance) -> Player,
    release_player: unsafe extern "C" fn(Player),
    stop_player: unsafe extern "C" fn(Player),
    set_hwnd: unsafe extern "C" fn(Player, *mut c_void),
    set_mouse_input: unsafe extern "C" fn(Player, u32),
    set_key_input: unsafe extern "C" fn(Player, u32),
    new_media_location: unsafe extern "C" fn(Instance, *const c_char) -> Media,
    set_media: unsafe extern "C" fn(Player, Media),
    release_media: unsafe extern "C" fn(Media),
    set_volume: unsafe extern "C" fn(Player, i32) -> i32,
    play: unsafe extern "C" fn(Player) -> i32,
    get_time: unsafe extern "C" fn(Player) -> i64,
    get_video_size: unsafe extern "C" fn(Player, u32, *mut u32, *mut u32) -> i32,
    set_pause: unsafe extern "C" fn(Player, i32),
    get_state: unsafe extern "C" fn(Player) -> i32,
}

#[cfg(windows)]
pub struct VlcPlayer {
    api: Api,
    library: Library,
    core_library: Library,
    instance: Instance,
    player: Player,
}

#[cfg(windows)]
unsafe impl Send for VlcPlayer {}

#[cfg(windows)]
impl VlcPlayer {
    pub fn create(directory: &Path, hwnd: *mut c_void, volume: u8) -> Result<Self, String> {
        let core_path = directory.join("libvlccore.dll");
        let library_path = directory.join("libvlc.dll");
        if !core_path.is_file() {
            return Err(format!("Не найден файл: {}", core_path.display()));
        }
        if !library_path.is_file() {
            return Err(format!("Не найден файл: {}", library_path.display()));
        }

        let wide_directory: Vec<u16> = directory.as_os_str().encode_wide().chain(std::iter::once(0)).collect();
        unsafe {
            SetDllDirectoryW(wide_directory.as_ptr());
        }
        std::env::set_var("VLC_PLUGIN_PATH", directory.join("plugins"));

        let core_library = unsafe { Library::new(&core_path) }
            .map_err(|error| format!("Не удалось загрузить libvlccore.dll: {error}"))?;
        let library = unsafe { Library::new(&library_path) }
            .map_err(|error| format!("Не удалось загрузить libvlc.dll: {error}"))?;

        let api = unsafe {
            Api {
                new_instance: *library.get(b"libvlc_new\0").map_err(|error| error.to_string())?,
                release_instance: *library.get(b"libvlc_release\0").map_err(|error| error.to_string())?,
                error_message: *library.get(b"libvlc_errmsg\0").map_err(|error| error.to_string())?,
                new_player: *library.get(b"libvlc_media_player_new\0").map_err(|error| error.to_string())?,
                release_player: *library.get(b"libvlc_media_player_release\0").map_err(|error| error.to_string())?,
                stop_player: *library.get(b"libvlc_media_player_stop\0").map_err(|error| error.to_string())?,
                set_hwnd: *library.get(b"libvlc_media_player_set_hwnd\0").map_err(|error| error.to_string())?,
                set_mouse_input: *library.get(b"libvlc_video_set_mouse_input\0").map_err(|error| error.to_string())?,
                set_key_input: *library.get(b"libvlc_video_set_key_input\0").map_err(|error| error.to_string())?,
                new_media_location: *library.get(b"libvlc_media_new_location\0").map_err(|error| error.to_string())?,
                set_media: *library.get(b"libvlc_media_player_set_media\0").map_err(|error| error.to_string())?,
                release_media: *library.get(b"libvlc_media_release\0").map_err(|error| error.to_string())?,
                set_volume: *library.get(b"libvlc_audio_set_volume\0").map_err(|error| error.to_string())?,
                play: *library.get(b"libvlc_media_player_play\0").map_err(|error| error.to_string())?,
                get_time: *library.get(b"libvlc_media_player_get_time\0").map_err(|error| error.to_string())?,
                get_video_size: *library.get(b"libvlc_video_get_size\0").map_err(|error| error.to_string())?,
                set_pause: *library.get(b"libvlc_media_player_set_pause\0").map_err(|error| error.to_string())?,
                get_state: *library.get(b"libvlc_media_player_get_state\0").map_err(|error| error.to_string())?
            }
        };

        let args = [
            CString::new("--no-video-title-show").unwrap(),
            CString::new("--quiet").unwrap(),
            CString::new("--network-caching=1000").unwrap()
        ];
        let pointers: Vec<*const c_char> = args.iter().map(|value| value.as_ptr()).collect();
        let instance = unsafe { (api.new_instance)(pointers.len() as i32, pointers.as_ptr()) };
        if instance.is_null() {
            return Err(error_message(&api));
        }
        let player = unsafe { (api.new_player)(instance) };
        if player.is_null() {
            unsafe { (api.release_instance)(instance) };
            return Err("VLC не создал медиаплеер.".to_string());
        }
        unsafe {
            (api.set_mouse_input)(player, 0);
            (api.set_key_input)(player, 0);
            (api.set_hwnd)(player, hwnd);
            (api.set_volume)(player, volume as i32);
        }

        Ok(Self {
            api,
            library,
            core_library,
            instance,
            player
        })
    }

    pub fn open(&mut self, url: &str, volume: u8) -> Result<(), String> {
        let encoded = CString::new(url).map_err(|_| "Некорректный адрес видеопотока.".to_string())?;
        unsafe {
            (self.api.stop_player)(self.player);
            let media = (self.api.new_media_location)(self.instance, encoded.as_ptr());
            if media.is_null() {
                return Err(error_message(&self.api));
            }
            (self.api.set_media)(self.player, media);
            (self.api.release_media)(media);
            (self.api.set_volume)(self.player, volume as i32);
            if (self.api.play)(self.player) != 0 {
                return Err(error_message(&self.api));
            }
        }
        Ok(())
    }

    pub fn stop(&mut self) {
        unsafe {
            (self.api.stop_player)(self.player);
        }
    }

    pub fn pause(&mut self, paused: bool) {
        unsafe {
            (self.api.set_pause)(self.player, if paused { 1 } else { 0 });
        }
    }

    pub fn set_volume(&mut self, volume: u8) {
        unsafe {
            (self.api.set_volume)(self.player, volume.min(100) as i32);
        }
    }

    pub fn playback_info(&self) -> PlaybackInfo {
        unsafe {
            let mut width = 0u32;
            let mut height = 0u32;
            let has_video = (self.api.get_video_size)(self.player, 0, &mut width, &mut height) == 0
                && width > 0
                && height > 0;
            PlaybackInfo {
                state: (self.api.get_state)(self.player),
                time: (self.api.get_time)(self.player),
                has_video
            }
        }
    }
}

#[cfg(windows)]
fn error_message(api: &Api) -> String {
    unsafe {
        let message = (api.error_message)();
        if message.is_null() {
            "VLC завершил операцию с ошибкой.".to_string()
        } else {
            let value = std::ffi::CStr::from_ptr(message).to_string_lossy().trim().to_string();
            if value.is_empty() {
                "VLC завершил операцию с ошибкой.".to_string()
            } else {
                value
            }
        }
    }
}

#[cfg(windows)]
impl Drop for VlcPlayer {
    fn drop(&mut self) {
        unsafe {
            if !self.player.is_null() {
                (self.api.stop_player)(self.player);
                (self.api.set_hwnd)(self.player, std::ptr::null_mut());
                (self.api.release_player)(self.player);
                self.player = std::ptr::null_mut();
            }
            if !self.instance.is_null() {
                (self.api.release_instance)(self.instance);
                self.instance = std::ptr::null_mut();
            }
        }
        let _ = &self.library;
        let _ = &self.core_library;
    }
}

#[cfg(not(windows))]
pub struct VlcPlayer;

#[cfg(not(windows))]
impl VlcPlayer {
    pub fn create(_: &Path, _: *mut c_void, _: u8) -> Result<Self, String> {
        Err("Воспроизведение VLC доступно только в Windows.".to_string())
    }
    pub fn open(&mut self, _: &str, _: u8) -> Result<(), String> {
        Err("VLC недоступен.".to_string())
    }
    pub fn stop(&mut self) {}
    pub fn pause(&mut self, _: bool) {}
    pub fn set_volume(&mut self, _: u8) {}
    pub fn playback_info(&self) -> PlaybackInfo {
        PlaybackInfo { state: 7, time: 0, has_video: false }
    }
}

#[cfg(not(windows))]
unsafe impl Send for VlcPlayer {}
