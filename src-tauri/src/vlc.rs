use libloading::Library;
use std::ffi::{c_char, c_void, CString};
use std::path::Path;

type Instance = *mut c_void;
type Player = *mut c_void;
type Media = *mut c_void;
type NewInstance = unsafe extern "C" fn(i32, *const *const c_char) -> Instance;
type ReleaseInstance = unsafe extern "C" fn(Instance);
type NewPlayer = unsafe extern "C" fn(Instance) -> Player;
type ReleasePlayer = unsafe extern "C" fn(Player);
type StopPlayer = unsafe extern "C" fn(Player);
type SetHwnd = unsafe extern "C" fn(Player, *mut c_void);
type NewLocation = unsafe extern "C" fn(Instance, *const c_char) -> Media;
type SetMedia = unsafe extern "C" fn(Player, Media);
type ReleaseMedia = unsafe extern "C" fn(Media);
type SetVolume = unsafe extern "C" fn(Player, i32) -> i32;
type PlayPlayer = unsafe extern "C" fn(Player) -> i32;
type GetTime = unsafe extern "C" fn(Player) -> i64;
type GetSize = unsafe extern "C" fn(Player, u32, *mut u32, *mut u32) -> i32;
type GetState = unsafe extern "C" fn(Player) -> i32;
type SetPause = unsafe extern "C" fn(Player, i32);
type GetMedia = unsafe extern "C" fn(Player) -> Media;
type GetMediaStats = unsafe extern "C" fn(Media, *mut VlcMediaStats) -> i32;
type TakeSnapshot = unsafe extern "C" fn(Player, u32, *const c_char, u32, u32) -> i32;

#[repr(C)]
#[derive(Clone, Copy, Default)]
struct VlcMediaStats {
    read_bytes: i32,
    input_bitrate: f32,
    demux_read_bytes: i32,
    demux_bitrate: f32,
    demux_corrupted: i32,
    demux_discontinuity: i32,
    decoded_video: i32,
    decoded_audio: i32,
    displayed_pictures: i32,
    lost_pictures: i32,
    played_audio_buffers: i32,
    lost_audio_buffers: i32,
    sent_packets: i32,
    sent_bytes: i32,
    send_bitrate: f32,
}

#[derive(Clone, Copy)]
struct Functions {
    new_instance: NewInstance,
    release_instance: ReleaseInstance,
    new_player: NewPlayer,
    release_player: ReleasePlayer,
    stop_player: StopPlayer,
    set_hwnd: SetHwnd,
    new_location: NewLocation,
    set_media: SetMedia,
    release_media: ReleaseMedia,
    set_volume: SetVolume,
    play_player: PlayPlayer,
    get_time: GetTime,
    get_size: GetSize,
    get_state: GetState,
    set_pause: SetPause,
    get_media: GetMedia,
    get_media_stats: GetMediaStats,
    take_snapshot: TakeSnapshot,
}

#[derive(serde::Serialize)]
#[serde(rename_all = "camelCase")]
pub struct PlaybackState {
    pub ready: bool,
    pub playing: bool,
    pub has_time: bool,
    pub has_video: bool,
    pub paused: bool,
    pub native_state: i32,
    pub time_ms: i64,
    pub input_read_bytes: u64,
    pub video_width: u32,
    pub video_height: u32,
    pub stats_available: bool,
    pub decoded_video_frames: i32,
    pub displayed_video_frames: i32,
    pub lost_video_frames: i32,
    pub demux_discontinuities: i32,
    pub demux_corrupted: i32,
    pub error: Option<String>,
}

pub struct VlcPlayer {
    _library: Option<Library>,
    _core: Option<Library>,
    functions: Option<Functions>,
    instance: Instance,
    player: Player,
    error: Option<String>,
    paused: bool,
    volume: i32,
}

unsafe impl Send for VlcPlayer {}

impl VlcPlayer {
    pub fn uninitialized() -> Self {
        Self {
            _library: None,
            _core: None,
            functions: None,
            instance: std::ptr::null_mut(),
            player: std::ptr::null_mut(),
            error: None,
            paused: false,
            volume: 80,
        }
    }

    pub fn new(app_dir: &Path) -> Result<Self, String> {
        let core_path = app_dir.join("libvlccore.dll");
        let library_path = app_dir.join("libvlc.dll");
        if !core_path.is_file() {
            return Err(format!("Не найден файл: {}", core_path.display()));
        }
        if !library_path.is_file() {
            return Err(format!("Не найден файл: {}", library_path.display()));
        }

        let plugin_path = if app_dir.join("vlc").join("plugins").is_dir() {
            app_dir.join("vlc").join("plugins")
        } else {
            app_dir.join("plugins")
        };
        if !plugin_path.is_dir() {
            return Err(format!("Не найдена папка плагинов VLC: {}", plugin_path.display()));
        }

        std::env::set_var("VLC_PLUGIN_PATH", &plugin_path);
        set_dll_directory(app_dir)?;

        let core = unsafe { Library::new(&core_path) }
            .map_err(|error| format!("Не удалось загрузить libvlccore.dll: {error}"))?;
        let library = unsafe { Library::new(&library_path) }
            .map_err(|error| format!("Не удалось загрузить libvlc.dll: {error}"))?;

        let functions = unsafe {
            Functions {
                new_instance: symbol(&library, b"libvlc_new\0")?,
                release_instance: symbol(&library, b"libvlc_release\0")?,
                new_player: symbol(&library, b"libvlc_media_player_new\0")?,
                release_player: symbol(&library, b"libvlc_media_player_release\0")?,
                stop_player: symbol(&library, b"libvlc_media_player_stop\0")?,
                set_hwnd: symbol(&library, b"libvlc_media_player_set_hwnd\0")?,
                new_location: symbol(&library, b"libvlc_media_new_location\0")?,
                set_media: symbol(&library, b"libvlc_media_player_set_media\0")?,
                release_media: symbol(&library, b"libvlc_media_release\0")?,
                set_volume: symbol(&library, b"libvlc_audio_set_volume\0")?,
                play_player: symbol(&library, b"libvlc_media_player_play\0")?,
                get_time: symbol(&library, b"libvlc_media_player_get_time\0")?,
                get_size: symbol(&library, b"libvlc_video_get_size\0")?,
                get_state: symbol(&library, b"libvlc_media_player_get_state\0")?,
                set_pause: symbol(&library, b"libvlc_media_player_set_pause\0")?,
                get_media: symbol(&library, b"libvlc_media_player_get_media\0")?,
                get_media_stats: symbol(&library, b"libvlc_media_get_stats\0")?,
                take_snapshot: symbol(&library, b"libvlc_video_take_snapshot\0")?,
            }
        };

        let arguments = [
            CString::new("--no-video-title-show").unwrap(),
            CString::new("--no-osd").unwrap(),
            CString::new("--quiet").unwrap(),
            CString::new("--network-caching=1000").unwrap(),
        ];
        let pointers = arguments.iter().map(|value| value.as_ptr()).collect::<Vec<_>>();
        let instance = unsafe { (functions.new_instance)(pointers.len() as i32, pointers.as_ptr()) };
        if instance.is_null() {
            return Err("libvlc_new не смог создать VLC instance".to_string());
        }

        let player = unsafe { (functions.new_player)(instance) };
        if player.is_null() {
            unsafe { (functions.release_instance)(instance) };
            return Err("libvlc_media_player_new вернул пустой указатель".to_string());
        }

        unsafe {
            (functions.set_volume)(player, 80);
        }

        Ok(Self {
            _library: Some(library),
            _core: Some(core),
            functions: Some(functions),
            instance,
            player,
            error: None,
            paused: false,
            volume: 80,
        })
    }

    pub fn failed(error: String) -> Self {
        Self {
            _library: None,
            _core: None,
            functions: None,
            instance: std::ptr::null_mut(),
            player: std::ptr::null_mut(),
            error: Some(error),
            paused: false,
            volume: 80,
        }
    }

    pub fn is_ready(&self) -> bool {
        self.functions.is_some() && !self.player.is_null()
    }

    pub fn error(&self) -> Option<String> {
        self.error.clone()
    }

    pub fn set_hwnd(&mut self, hwnd: *mut c_void) -> Result<(), String> {
        let functions = self.functions.ok_or_else(|| self.error.clone().unwrap_or_else(|| "VLC не инициализирован".to_string()))?;
        if self.player.is_null() {
            return Err("VLC player не создан".to_string());
        }
        unsafe {
            (functions.set_hwnd)(self.player, hwnd);
        }
        Ok(())
    }

    pub fn open_stream(&mut self, url: &str, volume: i32) -> Result<(), String> {
        let functions = self.functions.ok_or_else(|| self.error.clone().unwrap_or_else(|| "VLC не инициализирован".to_string()))?;
        if self.player.is_null() || self.instance.is_null() {
            return Err("VLC player не создан".to_string());
        }
        let location = CString::new(url).map_err(|_| "URL содержит недопустимый символ".to_string())?;
        unsafe {
            (functions.stop_player)(self.player);
            let media = (functions.new_location)(self.instance, location.as_ptr());
            if media.is_null() {
                return Err("VLC не смог создать объект потока".to_string());
            }
            (functions.set_media)(self.player, media);
            (functions.release_media)(media);
            self.volume = volume.clamp(0, 100);
            (functions.set_volume)(self.player, self.volume);
            if (functions.play_player)(self.player) != 0 {
                return Err("VLC не смог запустить поток".to_string());
            }
        }
        self.paused = false;
        Ok(())
    }

    pub fn take_snapshot(&self, path: &Path) -> Result<(), String> {
        let functions = self.functions.ok_or_else(|| self.error.clone().unwrap_or_else(|| "VLC не инициализирован".to_string()))?;
        if self.player.is_null() {
            return Err("VLC player не создан".to_string());
        }
        let path = path.to_str().ok_or_else(|| "Путь к снимку содержит неподдерживаемые символы".to_string())?;
        let path = CString::new(path).map_err(|_| "Путь к снимку содержит недопустимый символ".to_string())?;
        let result = unsafe { (functions.take_snapshot)(self.player, 0, path.as_ptr(), 640, 360) };
        if result != 0 {
            return Err(format!("VLC не смог сохранить последний кадр: код {result}"));
        }
        Ok(())
    }

    pub fn stop(&mut self) {
        if let (Some(functions), false) = (self.functions, self.player.is_null()) {
            unsafe {
                (functions.stop_player)(self.player);
            }
        }
        self.paused = false;
    }

    pub fn set_paused(&mut self, paused: bool) -> Result<bool, String> {
        let functions = self.functions.ok_or_else(|| self.error.clone().unwrap_or_else(|| "VLC не инициализирован".to_string()))?;
        if self.player.is_null() {
            return Err("VLC player не создан".to_string());
        }
        unsafe {
            (functions.set_pause)(self.player, if paused { 1 } else { 0 });
        }
        self.paused = paused;
        Ok(self.paused)
    }

    pub fn set_volume(&mut self, volume: i32) -> Result<i32, String> {
        let functions = self.functions.ok_or_else(|| self.error.clone().unwrap_or_else(|| "VLC не инициализирован".to_string()))?;
        if self.player.is_null() {
            return Err("VLC player не создан".to_string());
        }
        self.volume = volume.clamp(0, 100);
        unsafe {
            (functions.set_volume)(self.player, self.volume);
        }
        Ok(self.volume)
    }

    pub fn state(&self, audio_only: bool) -> PlaybackState {
        let Some(functions) = self.functions else {
            return PlaybackState {
                ready: false,
                playing: false,
                has_time: false,
                has_video: false,
                paused: false,
                native_state: -1,
                time_ms: -1,
                input_read_bytes: 0,
                video_width: 0,
                video_height: 0,
                stats_available: false,
                decoded_video_frames: 0,
                displayed_video_frames: 0,
                lost_video_frames: 0,
                demux_discontinuities: 0,
                demux_corrupted: 0,
                error: self.error.clone(),
            };
        };
        if self.player.is_null() {
            return PlaybackState {
                ready: false,
                playing: false,
                has_time: false,
                has_video: false,
                paused: false,
                native_state: -1,
                time_ms: -1,
                input_read_bytes: 0,
                video_width: 0,
                video_height: 0,
                stats_available: false,
                decoded_video_frames: 0,
                displayed_video_frames: 0,
                lost_video_frames: 0,
                demux_discontinuities: 0,
                demux_corrupted: 0,
                error: self.error.clone(),
            };
        }
        let native_state = unsafe { (functions.get_state)(self.player) };
        let dynamic_error = if native_state == 7 {
            Some("VLC сообщает об ошибке потока".to_string())
        } else if native_state == 6 {
            Some("Поток завершился".to_string())
        } else {
            self.error.clone()
        };
        let time_ms = unsafe { (functions.get_time)(self.player) };
        let has_time = time_ms > 0;
        let mut width = 0;
        let mut height = 0;
        let has_video = unsafe {
            (functions.get_size)(self.player, 0, &mut width, &mut height) == 0 && width > 0 && height > 0
        };
        let mut media_stats = VlcMediaStats::default();
        let media = unsafe { (functions.get_media)(self.player) };
        let stats_available = if media.is_null() {
            false
        } else {
            let available = unsafe { (functions.get_media_stats)(media, &mut media_stats) != 0 };
            unsafe { (functions.release_media)(media) };
            available
        };
        PlaybackState {
            ready: true,
            playing: native_state == 3,
            has_time,
            has_video: if audio_only { false } else { has_video },
            paused: self.paused,
            native_state,
            time_ms,
            input_read_bytes: media_stats.read_bytes as u32 as u64,
            video_width: width,
            video_height: height,
            stats_available,
            decoded_video_frames: media_stats.decoded_video,
            displayed_video_frames: media_stats.displayed_pictures,
            lost_video_frames: media_stats.lost_pictures,
            demux_discontinuities: media_stats.demux_discontinuity,
            demux_corrupted: media_stats.demux_corrupted,
            error: dynamic_error,
        }
    }

    pub fn shutdown(&mut self) {
        if let Some(functions) = self.functions.take() {
            unsafe {
                if !self.player.is_null() {
                    (functions.stop_player)(self.player);
                    (functions.set_hwnd)(self.player, std::ptr::null_mut());
                    (functions.release_player)(self.player);
                    self.player = std::ptr::null_mut();
                }
                if !self.instance.is_null() {
                    (functions.release_instance)(self.instance);
                    self.instance = std::ptr::null_mut();
                }
            }
        }
    }
}

impl Drop for VlcPlayer {
    fn drop(&mut self) {
        self.shutdown();
    }
}

unsafe fn symbol<T: Copy>(library: &Library, name: &[u8]) -> Result<T, String> {
    library.get::<T>(name)
        .map(|symbol| *symbol)
        .map_err(|error| format!("Не найдена функция VLC {}: {error}", String::from_utf8_lossy(name)))
}

#[cfg(windows)]
fn set_dll_directory(path: &Path) -> Result<(), String> {
    use std::os::windows::ffi::OsStrExt;
    use windows_sys::Win32::System::LibraryLoader::SetDllDirectoryW;
    let wide = path.as_os_str().encode_wide().chain(std::iter::once(0)).collect::<Vec<_>>();
    let result = unsafe { SetDllDirectoryW(wide.as_ptr()) };
    if result == 0 {
        Err("Windows не смог установить каталог DLL для VLC".to_string())
    } else {
        Ok(())
    }
}

#[cfg(not(windows))]
fn set_dll_directory(_: &Path) -> Result<(), String> {
    Ok(())
}