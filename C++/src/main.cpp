#include <QApplication>
#include <QCoreApplication>
#include <QMainWindow>
#include <QWebEngineView>
#include <QWebEngineProfile>
#include <QWebEnginePage>
#include <QWebEngineScript>
#include <QWebEngineScriptCollection>
#include <QWebEngineSettings>
#include <QWebEngineCookieStore>
#include <QNetworkCookie>
#include <QWidget>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QLineEdit>
#include <QComboBox>
#include <QAbstractItemView>
#include <QSlider>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QSizePolicy>
#include <QTimer>
#include <QPropertyAnimation>
#include <QVariantAnimation>
#include <QGraphicsBlurEffect>
#include <QPainter>
#include <QPainterPath>
#include <QSvgRenderer>
#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QKeyEvent>
#include <QMoveEvent>
#include <QShowEvent>
#include <QCloseEvent>
#include <QResizeEvent>
#include <QProcess>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QMouseEvent>
#include <QEvent>
#include <QCursor>
#include <QFontMetrics>
#include <QPointer>
#include <QUrl>
#include <QCloseEvent>
#include <QShowEvent>
#include <QMoveEvent>
#include <QKeyEvent>
#include <QRegularExpression>
#include <QMessageBox>
#include <QWindow>
#include <QScreen>
#include <QPixmap>
#include <QThread>
#include <QCryptographicHash>
#include <QSaveFile>
#include <QDateTime>
#include <atomic>
#include <QWindowStateChangeEvent>
#include <QHash>
#include <QSet>
#include <functional>
#include <algorithm>
#include <memory>
#include <cstdlib>
#include <cstdint>
#include <cstdio>
#include <string>
#include <QEnterEvent>
#include <windows.h>

namespace streamlinkapp {

struct libvlc_instance_t;
struct libvlc_media_player_t;
struct libvlc_media_t;
struct libvlc_event_manager_t;
struct libvlc_event_t { int type; void *p_obj; };

QString win32ErrorText(DWORD code) {
    wchar_t *buffer = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr,
        code,
        0,
        reinterpret_cast<LPWSTR>(&buffer),
        0,
        nullptr
    );
    const QString detail = length ? QString::fromWCharArray(buffer, static_cast<int>(length)).trimmed() : QString();
    if (buffer) LocalFree(buffer);
    return QStringLiteral("Win32 error %1%2").arg(code).arg(detail.isEmpty() ? QString() : QStringLiteral(": ") + detail);
}

class LibVlcApi {
public:
    using NewFn = libvlc_instance_t *(__cdecl *)(int, const char *const *);
    using InstanceReleaseFn = void (__cdecl *)(libvlc_instance_t *);
    using ErrorMessageFn = const char *(__cdecl *)();
    using PlayerNewFn = libvlc_media_player_t *(__cdecl *)(libvlc_instance_t *);
    using PlayerReleaseFn = void (__cdecl *)(libvlc_media_player_t *);
    using PlayerSetHwndFn = void (__cdecl *)(libvlc_media_player_t *, void *);
    using PlayerToggleInputFn = void (__cdecl *)(libvlc_media_player_t *, unsigned int);
    using MediaNewLocationFn = libvlc_media_t *(__cdecl *)(libvlc_instance_t *, const char *);
    using PlayerSetMediaFn = void (__cdecl *)(libvlc_media_player_t *, libvlc_media_t *);
    using MediaReleaseFn = void (__cdecl *)(libvlc_media_t *);
    using AudioSetVolumeFn = int (__cdecl *)(libvlc_media_player_t *, int);
    using PlayerPlayFn = int (__cdecl *)(libvlc_media_player_t *);
    using PlayerGetTimeFn = int64_t (__cdecl *)(libvlc_media_player_t *);
    using VideoGetSizeFn = int (__cdecl *)(libvlc_media_player_t *, unsigned int, unsigned int *, unsigned int *);
    using PlayerSetPauseFn = void (__cdecl *)(libvlc_media_player_t *, int);
    using PlayerEventManagerFn = libvlc_event_manager_t *(__cdecl *)(libvlc_media_player_t *);
    using EventCallback = void (__cdecl *)(const libvlc_event_t *, void *);
    using EventAttachFn = int (__cdecl *)(libvlc_event_manager_t *, int, EventCallback, void *);
    using EventDetachFn = void (__cdecl *)(libvlc_event_manager_t *, int, EventCallback, void *);

    bool load(const QString &appDir) {
        if (module_) return ready_;
        error_.clear();
        const QString corePath = QDir(appDir).filePath(QStringLiteral("libvlccore.dll"));
        const QString path = QDir(appDir).filePath(QStringLiteral("libvlc.dll"));
        if (!QFileInfo::exists(corePath)) {
            error_ = QStringLiteral("Не найден файл: %1").arg(corePath);
            return false;
        }
        if (!QFileInfo::exists(path)) {
            error_ = QStringLiteral("Не найден файл: %1").arg(path);
            return false;
        }
        const std::wstring appWide = QDir::toNativeSeparators(appDir).toStdWString();
        SetDllDirectoryW(appWide.c_str());
        coreModule_ = LoadLibraryExW(QDir::toNativeSeparators(corePath).toStdWString().c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!coreModule_) {
            error_ = QStringLiteral("Не удалось загрузить libvlccore.dll: %1").arg(win32ErrorText(GetLastError()));
            return false;
        }
        module_ = LoadLibraryExW(QDir::toNativeSeparators(path).toStdWString().c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!module_) {
            error_ = QStringLiteral("Не удалось загрузить libvlc.dll: %1").arg(win32ErrorText(GetLastError()));
            return false;
        }
        newInstance = resolve<NewFn>("libvlc_new");
        instanceRelease = resolve<InstanceReleaseFn>("libvlc_release");
        errorMessage = resolve<ErrorMessageFn>("libvlc_errmsg");
        playerNew = resolve<PlayerNewFn>("libvlc_media_player_new");
        playerRelease = resolve<PlayerReleaseFn>("libvlc_media_player_release");
        playerStop = resolve<PlayerReleaseFn>("libvlc_media_player_stop");
        playerSetHwnd = resolve<PlayerSetHwndFn>("libvlc_media_player_set_hwnd");
        videoSetMouseInput = resolve<PlayerToggleInputFn>("libvlc_video_set_mouse_input");
        videoSetKeyInput = resolve<PlayerToggleInputFn>("libvlc_video_set_key_input");
        mediaNewLocation = resolve<MediaNewLocationFn>("libvlc_media_new_location");
        playerSetMedia = resolve<PlayerSetMediaFn>("libvlc_media_player_set_media");
        mediaRelease = resolve<MediaReleaseFn>("libvlc_media_release");
        audioSetVolume = resolve<AudioSetVolumeFn>("libvlc_audio_set_volume");
        playerPlay = resolve<PlayerPlayFn>("libvlc_media_player_play");
        playerGetTime = resolve<PlayerGetTimeFn>("libvlc_media_player_get_time");
        videoGetSize = resolve<VideoGetSizeFn>("libvlc_video_get_size");
        playerSetPause = resolve<PlayerSetPauseFn>("libvlc_media_player_set_pause");
        playerEventManager = resolve<PlayerEventManagerFn>("libvlc_media_player_event_manager");
        eventAttach = resolve<EventAttachFn>("libvlc_event_attach");
        eventDetach = resolve<EventDetachFn>("libvlc_event_detach");
        QStringList missing;
        if (!newInstance) missing.append(QStringLiteral("libvlc_new"));
        if (!instanceRelease) missing.append(QStringLiteral("libvlc_release"));
        if (!playerNew) missing.append(QStringLiteral("libvlc_media_player_new"));
        if (!playerRelease) missing.append(QStringLiteral("libvlc_media_player_release"));
        if (!playerStop) missing.append(QStringLiteral("libvlc_media_player_stop"));
        if (!playerSetHwnd) missing.append(QStringLiteral("libvlc_media_player_set_hwnd"));
        if (!videoSetMouseInput) missing.append(QStringLiteral("libvlc_video_set_mouse_input"));
        if (!videoSetKeyInput) missing.append(QStringLiteral("libvlc_video_set_key_input"));
        if (!mediaNewLocation) missing.append(QStringLiteral("libvlc_media_new_location"));
        if (!playerSetMedia) missing.append(QStringLiteral("libvlc_media_player_set_media"));
        if (!mediaRelease) missing.append(QStringLiteral("libvlc_media_release"));
        if (!audioSetVolume) missing.append(QStringLiteral("libvlc_audio_set_volume"));
        if (!playerPlay) missing.append(QStringLiteral("libvlc_media_player_play"));
        if (!playerGetTime) missing.append(QStringLiteral("libvlc_media_player_get_time"));
        if (!videoGetSize) missing.append(QStringLiteral("libvlc_video_get_size"));
        if (!playerSetPause) missing.append(QStringLiteral("libvlc_media_player_set_pause"));
        if (!playerEventManager) missing.append(QStringLiteral("libvlc_media_player_event_manager"));
        if (!eventAttach) missing.append(QStringLiteral("libvlc_event_attach"));
        if (!eventDetach) missing.append(QStringLiteral("libvlc_event_detach"));
        ready_ = missing.isEmpty();
        if (!ready_) error_ = QStringLiteral("В libvlc.dll отсутствуют функции: %1").arg(missing.join(QStringLiteral(", ")));
        return ready_;
    }

    QString error() const { return error_; }

    NewFn newInstance = nullptr;
    InstanceReleaseFn instanceRelease = nullptr;
    ErrorMessageFn errorMessage = nullptr;
    PlayerNewFn playerNew = nullptr;
    PlayerReleaseFn playerRelease = nullptr;
    PlayerReleaseFn playerStop = nullptr;
    PlayerSetHwndFn playerSetHwnd = nullptr;
    PlayerToggleInputFn videoSetMouseInput = nullptr;
    PlayerToggleInputFn videoSetKeyInput = nullptr;
    MediaNewLocationFn mediaNewLocation = nullptr;
    PlayerSetMediaFn playerSetMedia = nullptr;
    MediaReleaseFn mediaRelease = nullptr;
    AudioSetVolumeFn audioSetVolume = nullptr;
    PlayerPlayFn playerPlay = nullptr;
    PlayerGetTimeFn playerGetTime = nullptr;
    VideoGetSizeFn videoGetSize = nullptr;
    PlayerSetPauseFn playerSetPause = nullptr;
    PlayerEventManagerFn playerEventManager = nullptr;
    EventAttachFn eventAttach = nullptr;
    EventDetachFn eventDetach = nullptr;

private:
    template<typename T>
    T resolve(const char *name) const {
        return reinterpret_cast<T>(GetProcAddress(module_, name));
    }

    HMODULE coreModule_ = nullptr;
    HMODULE module_ = nullptr;
    bool ready_ = false;
    QString error_;
};
LibVlcApi g_vlcApi;

libvlc_instance_t *libvlc_new(int argc, const char *const *argv) { return g_vlcApi.newInstance ? g_vlcApi.newInstance(argc, argv) : nullptr; }
void libvlc_release(libvlc_instance_t *instance) { if (g_vlcApi.instanceRelease) g_vlcApi.instanceRelease(instance); }
libvlc_media_player_t *libvlc_media_player_new(libvlc_instance_t *instance) { return g_vlcApi.playerNew ? g_vlcApi.playerNew(instance) : nullptr; }
void libvlc_media_player_release(libvlc_media_player_t *player) { if (g_vlcApi.playerRelease) g_vlcApi.playerRelease(player); }
void libvlc_media_player_stop(libvlc_media_player_t *player) { if (g_vlcApi.playerStop) g_vlcApi.playerStop(player); }
void libvlc_media_player_set_hwnd(libvlc_media_player_t *player, void *hwnd) { if (g_vlcApi.playerSetHwnd) g_vlcApi.playerSetHwnd(player, hwnd); }
void libvlc_video_set_mouse_input(libvlc_media_player_t *player, unsigned int enabled) { if (g_vlcApi.videoSetMouseInput) g_vlcApi.videoSetMouseInput(player, enabled); }
void libvlc_video_set_key_input(libvlc_media_player_t *player, unsigned int enabled) { if (g_vlcApi.videoSetKeyInput) g_vlcApi.videoSetKeyInput(player, enabled); }
libvlc_media_t *libvlc_media_new_location(libvlc_instance_t *instance, const char *location) { return g_vlcApi.mediaNewLocation ? g_vlcApi.mediaNewLocation(instance, location) : nullptr; }
void libvlc_media_player_set_media(libvlc_media_player_t *player, libvlc_media_t *media) { if (g_vlcApi.playerSetMedia) g_vlcApi.playerSetMedia(player, media); }
void libvlc_media_release(libvlc_media_t *media) { if (g_vlcApi.mediaRelease) g_vlcApi.mediaRelease(media); }
int libvlc_audio_set_volume(libvlc_media_player_t *player, int volume) { return g_vlcApi.audioSetVolume ? g_vlcApi.audioSetVolume(player, volume) : -1; }
int libvlc_media_player_play(libvlc_media_player_t *player) { return g_vlcApi.playerPlay ? g_vlcApi.playerPlay(player) : -1; }
int64_t libvlc_media_player_get_time(libvlc_media_player_t *player) { return g_vlcApi.playerGetTime ? g_vlcApi.playerGetTime(player) : -1; }
int libvlc_video_get_size(libvlc_media_player_t *player, unsigned int number, unsigned int *width, unsigned int *height) { return g_vlcApi.videoGetSize ? g_vlcApi.videoGetSize(player, number, width, height) : -1; }
void libvlc_media_player_set_pause(libvlc_media_player_t *player, int paused) { if (g_vlcApi.playerSetPause) g_vlcApi.playerSetPause(player, paused); }

const QString SVG_PLUS = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='white'><path d='M19 13h-6v6h-2v-6H5v-2h6V5h2v6h6v2z'/></svg>");
const QString SVG_PLAY = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='white'><path d='M8 5v14l11-7z'/></svg>");
const QString SVG_PAUSE = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='white'><path d='M6 19h4V5H6v14zm8-14v14h4V5h-4z'/></svg>");
const QString SVG_VOLUME = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='white'><path d='M3 9v6h4l5 5V4L7 9H3zm13.5 3c0-1.77-1.02-3.29-2.5-4.03v8.05c1.48-.73 2.5-2.25 2.5-4.02zM14 3.23v2.06c2.89.86 5 3.54 5 6.71s-2.11 5.85-5 6.71v2.06c4.01-.91 7-4.49 7-8.77s-2.99-7.86-7-8.77z'/></svg>");
const QString SVG_MUTE = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='white'><path d='M16.5 12c0-1.77-1.02-3.29-2.5-4.03v2.21l2.45 2.45c.03-.2.05-.41.05-.63zm2.5 0c0 .94-.2 1.82-.54 2.64l1.51 1.51C20.63 14.91 21 13.5 21 12c0-4.28-2.99-7.86-7-8.77v2.06c2.89.86 5 3.54 5 6.71zM4.27 3L3 4.27 7.73 9H3v6h4l5 5v-6.73l4.25 4.25c-.67.52-1.42.93-2.25 1.18v2.06c1.38-.31 2.63-.95 3.69-1.81L19.73 21 21 19.73l-9-9L4.27 3zM12 4L9.91 6.09 12 8.18V4z'/></svg>");
const QString SVG_CHAT = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='white'><path d='M4 4h16a1 1 0 0 1 1 1v11a1 1 0 0 1-1 1H9l-5 4V5a1 1 0 0 1 1-1zm1 2v11.9L8.3 15H19V6H5zm3 2h8v2H8V8zm0 4h6v2H8v-2z'/></svg>");
const QString SVG_USER = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='white'><path d='M12 12a4.5 4.5 0 1 0 0-9 4.5 4.5 0 0 0 0 9zm0 2c-4.42 0-8 2.24-8 5v2h16v-2c0-2.76-3.58-5-8-5z'/></svg>");
const QString SVG_FULLSCREEN = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='white'><path d='M7 14H5v5h5v-2H7v-3zm-2-4h2V7h3V5H5v5zm12 7h-3v2h5v-5h-2v3zM14 5v2h3v3h2V5h-5z'/></svg>");
const QString SVG_EXIT_FULLSCREEN = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='white'><path d='M5 16h3v3h2v-5H5v2zm3-8H5v2h5V5H8v3zm6 11h2v-3h3v-2h-5v5zm2-11V5h-2v5h5V8h-3z'/></svg>");
const QString SVG_CLOSE = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='white'><path d='M19 6.41L17.59 5 12 10.59 6.41 5 5 6.41 10.59 12 5 17.59 6.41 19 12 13.41 17.59 19 19 17.59 13.41 12z'/></svg>");
const QString SVG_CHEVRON = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='#adadb8'><path d='M7.41 8.59L12 13.17l4.59-4.58L18 10l-6 6-6-6 1.41-1.41z'/></svg>");
const QString SVG_CHEVRON_LEFT = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='#efeff1'><path d='M15.41 7.41L14 6l-6 6 6 6 1.41-1.41L10.83 12z'/></svg>");
const QString SVG_CHEVRON_RIGHT = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='#efeff1'><path d='M8.59 16.59L10 18l6-6-6-6-1.41 1.41L13.17 12z'/></svg>");
const QString SVG_MINIMIZE = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='white' stroke-width='1.5'><path d='M5 12 H19'/></svg>");
const QString SVG_MAXIMIZE = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='white' stroke-width='1.5'><rect x='5' y='5' width='14' height='14' rx='1'/></svg>");
const QString SVG_RESTORE = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='white' stroke-width='1.5'><rect x='8' y='8' width='11' height='11' rx='1'/><path d='M5 16 V5 H16'/></svg>");
const QString SVG_CLOSE_SMALL = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='white' stroke-width='1.5'><path d='M6 6 L18 18 M18 6 L6 18'/></svg>");
const QString SVG_APP_ICON = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='#9147ff'><path d='M4 2 L20 2 L20 14 L16 18 L12 18 L12 21 L9 18 L4 18 Z M6 4 L6 16 L8 16 L11 19 L11 16 L16 16 L18 14 L18 4 Z M13 7 L15 7 L15 13 L13 13 Z M9 7 L11 7 L11 13 L9 13 Z'/></svg>");

const QStringList QUALITIES = {
    QStringLiteral("best"), QStringLiteral("1080p60"), QStringLiteral("720p60"),
    QStringLiteral("480p30"), QStringLiteral("360p30"), QStringLiteral("160p30"),
    QStringLiteral("audio_only")
};

const QString APP_STYLE = QStringLiteral(R"QSS(
*:focus { outline: none; }
QMainWindow { background-color: #0e0e10; border: none; }
QWidget { color: #efeff1; font-family: "Segoe UI", "Inter", "Roobert", sans-serif; font-size: 13px; border: none; }
#titleBar { background-color: #18181b; }
QPushButton#minBtn, QPushButton#maxBtn { background-color: transparent; border: none; }
QPushButton#minBtn:hover, QPushButton#maxBtn:hover { background-color: #2a2a2e; }
QPushButton#closeBtn2 { background: transparent; border: none; }
QPushButton#closeBtn2:hover { background-color: #eb0400; }
#titleText { color: #efeff1; font-size: 12px; font-weight: 600; }
QPushButton#accountsBtn { background-color: #1f1f23; color: #efeff1; border: 1px solid #2a2a2e; border-radius: 6px; padding: 3px 10px; font-size: 11px; font-weight: 600; }
QPushButton#accountsBtn:hover { background-color: #2f2f35; border-color: #3a3a40; }
QPushButton#accountsBtn:pressed { background-color: #2b2240; border-color: #9147ff; }
#sidebar { background-color: #18181b; border: none; }
#channelContainer { background-color: #18181b; border: none; }
QScrollArea { background-color: #18181b; border: none; }
QScrollArea > QWidget { background-color: #18181b; }
QScrollBar:vertical { background: transparent; width: 8px; margin: 0; border: none; }
QScrollBar::handle:vertical { background: #3a3a40; border-radius: 4px; min-height: 20px; }
QScrollBar::handle:vertical:hover { background: #4a4a50; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; background: transparent; border: none; }
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; border: none; }
QPushButton#sidebarToggleBtn { background-color: #1f1f23; border: none; border-radius: 6px; }
QPushButton#sidebarToggleBtn:hover { background-color: #2f2f35; }
QPushButton#addButton { background-color: #9147ff; border: none; border-radius: 6px; }
QPushButton#addButton:hover { background-color: #772ce8; }
QPushButton#addButton:pressed { background-color: #5c16c5; }
QPushButton#controlBtn { background-color: #1f1f23; border: none; border-radius: 6px; }
QPushButton#controlBtn:hover { background-color: #2f2f35; }
QPushButton#controlBtn:pressed { background-color: #3a3a40; }
QPushButton#controlBtn:checked { background-color: #2b2240; border: 1px solid #9147ff; }
QPushButton#controlBtn:disabled { background-color: #16161a; }
QPushButton#deleteBtn { background: transparent; border: none; border-radius: 4px; }
QPushButton#deleteBtn:hover { background: #3a3a40; }
QComboBox#cardQuality { background-color: #18181b; border: 1px solid #2a2a2e; border-radius: 4px; padding: 1px 16px 1px 6px; color: #efeff1; font-size: 10px; }
QComboBox#cardQuality:hover { border-color: #9147ff; }
QComboBox#cardQuality::drop-down { border: none; width: 14px; }
QComboBox#cardQuality::down-arrow { image: none; width: 0; height: 0; }
QComboBox#cardQuality QAbstractItemView { background-color: #18181b; border: 1px solid #2a2a2e; selection-background-color: #9147ff; color: #efeff1; padding: 2px; outline: none; font-size: 11px; }
QComboBox#cardQuality QAbstractItemView::item { padding: 4px 8px; min-height: 20px; color: #efeff1; }
QComboBox#cardQuality QAbstractItemView::item:hover { background-color: #26262c; }
QComboBox#cardQuality QAbstractItemView::item:selected { background-color: #9147ff; color: #ffffff; }
QSlider::groove:horizontal { height: 4px; background: #2a2a2e; border-radius: 2px; border: none; }
QSlider::handle:horizontal { background: #efeff1; width: 14px; height: 14px; margin: -5px 0; border-radius: 7px; border: none; }
QSlider::handle:horizontal:hover { background: #ffffff; }
QSlider::sub-page:horizontal { background: #9147ff; border-radius: 2px; }
#videoFrame { background-color: #000000; border: none; }
#videoContainer { background-color: #000000; border: none; }
#infoBar { background-color: #121215; border: none; }
#sectionLabel { color: #adadb8; font-size: 11px; font-weight: 600; letter-spacing: 1px; padding: 0px; }
#controlsBar { background-color: #18181b; border: none; }
#modalCard { background-color: #18181b; border: 1px solid #2e2e34; border-radius: 10px; }
#modalTitle { color: #efeff1; font-size: 15px; font-weight: 700; }
#modalInput { background-color: #0e0e10; border: 1px solid #2a2a2e; border-radius: 6px; padding: 8px 12px; color: #efeff1; selection-background-color: #9147ff; }
#modalInput:focus { border: 1px solid #9147ff; }
QPushButton#modalCancelBtn { background-color: #1f1f23; color: #efeff1; border: none; border-radius: 6px; padding: 8px 16px; font-weight: 600; }
QPushButton#modalCancelBtn:hover { background-color: #2f2f35; }
QPushButton#modalAddBtn { background-color: #9147ff; color: #ffffff; border: none; border-radius: 6px; padding: 8px 16px; font-weight: 600; }
QPushButton#modalAddBtn:hover { background-color: #772ce8; }
QPushButton#modalCloseBtn { background: transparent; border: none; border-radius: 4px; }
QPushButton#modalCloseBtn:hover { background-color: #2a2a2e; }
)QSS");

QIcon makeIcon(const QString &svg, int size = 20) {
    QSvgRenderer renderer(svg.toUtf8());
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    renderer.render(&painter);
    painter.end();
    return QIcon(pixmap);
}

QString appDirectory() {
    return QCoreApplication::applicationDirPath();
}

QString parseChannelName(QString url) {
    url = url.trimmed();
    if (url.isEmpty()) return {};
    const QStringList prefixes = {QStringLiteral("https://"), QStringLiteral("http://"), QStringLiteral("rtmp://")};
    for (const QString &prefix : prefixes) {
        if (url.startsWith(prefix, Qt::CaseInsensitive)) {
            url.remove(0, prefix.size());
            break;
        }
    }
    if (url.startsWith(QStringLiteral("www."), Qt::CaseInsensitive)) url.remove(0, 4);
    const int slash = url.indexOf('/');
    if (slash >= 0) {
        const QString path = url.mid(slash + 1);
        QString segment = path.section('/', 0, 0).section('?', 0, 0).section('#', 0, 0).trimmed();
        if (!segment.isEmpty()) return segment.toLower();
    }
    return url.section('/', 0, 0).section('?', 0, 0).section('#', 0, 0).trimmed().toLower();
}

QPixmap circularPixmap(const QByteArray &bytes, int size) {
    QPixmap source;
    if (bytes.isEmpty() || !source.loadFromData(bytes) || source.isNull()) return {};
    source = source.scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    if (source.width() > size || source.height() > size) {
        const int x = qMax(0, (source.width() - size) / 2);
        const int y = qMax(0, (source.height() - size) / 2);
        source = source.copy(x, y, size, size);
    }
    QPixmap result(size, size);
    result.fill(Qt::transparent);
    QPainter painter(&result);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addEllipse(0, 0, size, size);
    painter.setClipPath(clip);
    painter.drawPixmap(0, 0, source);
    return result;
}

QPixmap grayscalePixmap(const QPixmap &source) {
    if (source.isNull()) return {};
    QImage image = source.toImage().convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < image.height(); ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const QRgb pixel = line[x];
            const int gray = qGray(pixel);
            line[x] = qRgba(gray, gray, gray, qAlpha(pixel));
        }
    }
    return QPixmap::fromImage(image);
}

QString streamlinkQuality(const QString &quality) {
    if (quality == QStringLiteral("480p30")) return QStringLiteral("480p30,480p,worst");
    if (quality == QStringLiteral("360p30")) return QStringLiteral("360p30,360p,worst");
    if (quality == QStringLiteral("160p30")) return QStringLiteral("160p30,160p,worst");
    return quality;
}

QString findStreamlinkExecutable() {
    const QString base = QDir(appDirectory()).filePath(QStringLiteral("tools/streamlink"));
    const QStringList direct = {
        QDir(base).filePath(QStringLiteral("streamlink.exe")),
        QDir(base).filePath(QStringLiteral("streamlinkw.exe")),
        QDir(base).filePath(QStringLiteral("bin/streamlink.exe"))
    };
    for (const QString &path : direct) if (QFileInfo::exists(path)) return path;
    QDirIterator iterator(base, QStringList{QStringLiteral("streamlink.exe")}, QDir::Files, QDirIterator::Subdirectories);
    if (iterator.hasNext()) return iterator.next();
    QString path = QStandardPaths::findExecutable(QStringLiteral("streamlink.exe"));
    if (path.isEmpty()) path = QStandardPaths::findExecutable(QStringLiteral("streamlink"));
    return path;
}

struct ChannelMeta {
    QString name;
    QString avatarUrl;
    QString title;
    QString category;
    bool isLive = false;
    bool statusKnown = false;
    QPixmap avatar32;
    QPixmap avatar36;
    QString cachedAvatarUrl;
    bool avatarCacheFresh = false;
};

struct ChannelEntry {
    QString name;
    QString url;
    QString quality = QStringLiteral("best");
};

class ElidedLabel : public QLabel {
public:
    explicit ElidedLabel(QWidget *parent = nullptr) : QLabel(parent) {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    }
    void setFullText(const QString &text) {
        fullText_ = text;
        setToolTip(fullText_);
        applyElide();
    }
    QString fullText() const { return fullText_; }
protected:
    void resizeEvent(QResizeEvent *event) override {
        QLabel::resizeEvent(event);
        applyElide();
    }
private:
    void applyElide() {
        const int available = qMax(0, width() - 2);
        if (available <= 0) {
            QLabel::setText(fullText_);
            return;
        }
        QLabel::setText(fontMetrics().elidedText(fullText_, Qt::ElideRight, available));
    }
    QString fullText_;
};

class ChannelCard : public QWidget {
    Q_OBJECT
public:
    ChannelCard(const ChannelEntry &entry, QWidget *parent = nullptr) : QWidget(parent), entry_(entry) {
        setObjectName(QStringLiteral("channelItem"));
        setAttribute(Qt::WA_StyledBackground, true);
        setFixedHeight(54);
        setCursor(Qt::PointingHandCursor);
        setMouseTracking(true);
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(8, 4, 6, 4);
        layout->setSpacing(8);
        avatar_ = new QLabel(this);
        avatar_->setFixedSize(32, 32);
        avatar_->setAlignment(Qt::AlignCenter);
        avatar_->setAttribute(Qt::WA_TransparentForMouseEvents);
        updateAvatarStyle();
        avatar_->setText(entry.name.trimmed().left(1).toUpper().isEmpty() ? QStringLiteral("?") : entry.name.trimmed().left(1).toUpper());
        layout->addWidget(avatar_);
        textColumn_ = new QWidget(this);
        textColumn_->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto *textLayout = new QVBoxLayout(textColumn_);
        textLayout->setContentsMargins(0, 0, 0, 0);
        textLayout->setSpacing(1);
        nameLabel_ = new ElidedLabel(textColumn_);
        nameLabel_->setAttribute(Qt::WA_TransparentForMouseEvents);
        nameLabel_->setStyleSheet(QStringLiteral("background: transparent; color: #efeff1; font-size: 13px; font-weight: 600;"));
        nameLabel_->setFullText(entry.name);
        textLayout->addWidget(nameLabel_);
        categoryLabel_ = new ElidedLabel(textColumn_);
        categoryLabel_->setAttribute(Qt::WA_TransparentForMouseEvents);
        categoryLabel_->setStyleSheet(QStringLiteral("background: transparent; color: #adadb8; font-size: 11px;"));
        textLayout->addWidget(categoryLabel_);
        layout->addWidget(textColumn_, 1);
        qualityCombo_ = new QComboBox(this);
        qualityCombo_->setObjectName(QStringLiteral("cardQuality"));
        qualityCombo_->addItems(QUALITIES);
        qualityCombo_->setCurrentText(entry.quality);
        qualityCombo_->setFixedSize(86, 22);
        qualityCombo_->setFocusPolicy(Qt::NoFocus);
        qualityCombo_->setCursor(Qt::PointingHandCursor);
        qualityCombo_->view()->setMinimumWidth(110);
        qualityCombo_->setVisible(false);
        layout->addWidget(qualityCombo_);
        deleteButton_ = new QPushButton(this);
        deleteButton_->setObjectName(QStringLiteral("deleteBtn"));
        deleteButton_->setFixedSize(22, 22);
        deleteButton_->setCursor(Qt::PointingHandCursor);
        deleteButton_->setIcon(makeIcon(SVG_CLOSE, 12));
        deleteButton_->setIconSize(QSize(12, 12));
        deleteButton_->setFocusPolicy(Qt::NoFocus);
        deleteButton_->setVisible(false);
        layout->addWidget(deleteButton_);
        connect(qualityCombo_, &QComboBox::currentTextChanged, this, [this](const QString &quality) {
            entry_.quality = quality;
            emit qualityChanged(entry_.url, quality);
        });
        connect(deleteButton_, &QPushButton::clicked, this, [this] { emit deleteRequested(entry_.url); });
        refreshStyle();
    }

    QString url() const { return entry_.url; }
    void setActive(bool active) {
        active_ = active;
        updateActionVisibility();
        refreshStyle();
    }
    void applyMetadata(const ChannelMeta &meta) {
        isLive_ = meta.isLive;
        categoryText_ = !isLive_ ? QStringLiteral("Оффлайн") : (meta.category.trimmed().isEmpty() ? QStringLiteral("В эфире") : meta.category.trimmed());
        categoryLabel_->setFullText(categoryText_);
        avatarPixmap_ = meta.avatar32;
        avatarGrayscale_ = grayscalePixmap(avatarPixmap_);
        updateAvatarStyle();
        applyAvatar();
        QString tip = entry_.name;
        if (!categoryText_.isEmpty()) tip += QLatin1Char('\n') + categoryText_;
        setToolTip(tip);
    }
    void setCompact(bool compact) {
        if (compact_ == compact) return;
        compact_ = compact;
        if (compact_) {
            setFixedHeight(44);
            avatar_->setFixedSize(34, 34);
            updateAvatarStyle();
            textColumn_->hide();
            qualityCombo_->hide();
            deleteButton_->hide();
            layout()->setAlignment(avatar_, Qt::AlignCenter);
            qobject_cast<QHBoxLayout *>(layout())->setContentsMargins(8, 4, 8, 4);
        } else {
            setFixedHeight(54);
            avatar_->setFixedSize(32, 32);
            updateAvatarStyle();
            textColumn_->show();
            layout()->setAlignment(avatar_, Qt::Alignment());
            qobject_cast<QHBoxLayout *>(layout())->setContentsMargins(8, 4, 6, 4);
            updateActionVisibility();
        }
        applyAvatar();
    }

signals:
    void playRequested(const QString &url);
    void deleteRequested(const QString &url);
    void qualityChanged(const QString &url, const QString &quality);

protected:
    void enterEvent(QEnterEvent *event) override {
        hovered_ = true;
        updateActionVisibility();
        refreshStyle();
        QWidget::enterEvent(event);
    }
    void leaveEvent(QEvent *event) override {
        QTimer::singleShot(0, this, [this] {
            if (qualityCombo_->view()->isVisible()) return;
            const QPoint position = mapFromGlobal(QCursor::pos());
            if (!rect().contains(position)) {
                hovered_ = false;
                updateActionVisibility();
                refreshStyle();
            }
        });
        QWidget::leaveEvent(event);
    }
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton) emit playRequested(entry_.url);
        QWidget::mousePressEvent(event);
    }

private:
    void updateAvatarStyle() {
        const int radius = compact_ ? 17 : 16;
        const QString border = isLive_ ? QStringLiteral("#22C55E") : QStringLiteral("transparent");
        avatar_->setStyleSheet(QStringLiteral("background-color: #2a2a2e; border: 2px solid %1; border-radius: %2px; color: #efeff1; font-size: %3px; font-weight: 700;")
            .arg(border)
            .arg(radius)
            .arg(compact_ ? 14 : 13));
    }

    void applyAvatar() {
        updateAvatarStyle();
        if (!avatarPixmap_.isNull()) {
            const QPixmap &display = isLive_ ? avatarPixmap_ : avatarGrayscale_;
            const int imageSize = compact_ ? 30 : 28;
            avatar_->setPixmap(display.scaled(imageSize, imageSize, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            avatar_->setText({});
        } else {
            avatar_->setPixmap({});
            avatar_->setText(entry_.name.trimmed().left(1).toUpper().isEmpty() ? QStringLiteral("?") : entry_.name.trimmed().left(1).toUpper());
        }
    }
    void updateActionVisibility() {
        if (compact_) {
            qualityCombo_->hide();
            deleteButton_->hide();
            return;
        }
        const bool show = hovered_ || active_;
        qualityCombo_->setVisible(show);
        deleteButton_->setVisible(show);
    }
    void refreshStyle() {
        QString background;
        QString border;
        if (active_) {
            background = QStringLiteral("#2b2240");
            border = QStringLiteral("#9147ff");
        } else if (hovered_) {
            background = QStringLiteral("#292930");
            border = QStringLiteral("#3f3f46");
        } else {
            background = QStringLiteral("#202024");
            border = QStringLiteral("#2e2e34");
        }
        setStyleSheet(QStringLiteral("#channelItem { background-color: %1; border: 1px solid %2; border-radius: 6px; }").arg(background, border));
    }

    ChannelEntry entry_;
    QLabel *avatar_ = nullptr;
    QWidget *textColumn_ = nullptr;
    ElidedLabel *nameLabel_ = nullptr;
    ElidedLabel *categoryLabel_ = nullptr;
    QComboBox *qualityCombo_ = nullptr;
    QPushButton *deleteButton_ = nullptr;
    QPixmap avatarPixmap_;
    QPixmap avatarGrayscale_;
    QString categoryText_;
    bool hovered_ = false;
    bool active_ = false;
    bool compact_ = false;
    bool isLive_ = false;
};

class TitleBar : public QWidget {
    Q_OBJECT
public:
    explicit TitleBar(QWidget *parent, QMainWindow *window) : QWidget(parent), window_(window) {
        setObjectName(QStringLiteral("titleBar"));
        setFixedHeight(34);
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(12, 0, 0, 0);
        layout->setSpacing(0);
        auto *icon = new QLabel(this);
        icon->setFixedSize(20, 20);
        icon->setPixmap(makeIcon(SVG_APP_ICON, 16).pixmap(16, 16));
        icon->setAlignment(Qt::AlignCenter);
        icon->setStyleSheet(QStringLiteral("background: transparent;"));
        layout->addWidget(icon);
        layout->addSpacing(10);
        auto *title = new QLabel(QStringLiteral("Twitch VLC Viewer"), this);
        title->setObjectName(QStringLiteral("titleText"));
        title->setStyleSheet(QStringLiteral("background: transparent;"));
        layout->addWidget(title);
        layout->addStretch();
        accountsButton_ = new QPushButton(QStringLiteral("Аккаунты"), this);
        accountsButton_->setObjectName(QStringLiteral("accountsBtn"));
        accountsButton_->setFixedSize(104, 27);
        accountsButton_->setIcon(makeIcon(SVG_USER, 15));
        accountsButton_->setIconSize(QSize(15, 15));
        accountsButton_->setCursor(Qt::PointingHandCursor);
        accountsButton_->setFocusPolicy(Qt::NoFocus);
        connect(accountsButton_, &QPushButton::clicked, this, &TitleBar::accountsRequested);
        layout->addWidget(accountsButton_);
        layout->addSpacing(8);
        minButton_ = makeButton(SVG_MINIMIZE, QStringLiteral("minBtn"));
        maxButton_ = makeButton(SVG_MAXIMIZE, QStringLiteral("maxBtn"));
        closeButton_ = makeButton(SVG_CLOSE_SMALL, QStringLiteral("closeBtn2"));
        connect(minButton_, &QPushButton::clicked, window_, &QMainWindow::showMinimized);
        connect(maxButton_, &QPushButton::clicked, this, &TitleBar::toggleMaximize);
        connect(closeButton_, &QPushButton::clicked, window_, &QMainWindow::close);
        layout->addWidget(minButton_);
        layout->addWidget(maxButton_);
        layout->addWidget(closeButton_);
    }
    void setMaximizedIcon(bool maximized) {
        maxButton_->setIcon(makeIcon(maximized ? SVG_RESTORE : SVG_MAXIMIZE, 12));
    }
signals:
    void accountsRequested();
protected:
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton) {
            dragStart_ = event->globalPosition().toPoint();
            dragOrigin_ = window_->pos();
            event->accept();
        }
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        if (dragStart_.isNull() || !(event->buttons() & Qt::LeftButton)) return;
        const QPoint global = event->globalPosition().toPoint();
        if ((global - dragStart_).manhattanLength() < 5) return;
        if (window_->isMaximized()) {
            const double ratio = qBound(0.0, double(global.x() - window_->geometry().x()) / qMax(1, window_->width()), 1.0);
            window_->showNormal();
            window_->move(global.x() - int(ratio * window_->width()), global.y() - height() / 2);
            dragStart_ = global;
            dragOrigin_ = window_->pos();
            return;
        }
        window_->move(dragOrigin_ + global - dragStart_);
        event->accept();
    }
    void mouseReleaseEvent(QMouseEvent *) override { dragStart_ = {}; }
    void mouseDoubleClickEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton) toggleMaximize();
    }
private slots:
    void toggleMaximize() {
        if (window_->isMaximized()) window_->showNormal();
        else window_->showMaximized();
    }
private:
    QPushButton *makeButton(const QString &svg, const QString &name) {
        auto *button = new QPushButton(this);
        button->setObjectName(name);
        button->setFixedSize(46, 34);
        button->setIcon(makeIcon(svg, 12));
        button->setIconSize(QSize(12, 12));
        button->setFocusPolicy(Qt::NoFocus);
        button->setCursor(Qt::PointingHandCursor);
        return button;
    }
    QMainWindow *window_;
    QPushButton *accountsButton_ = nullptr;
    QPushButton *minButton_ = nullptr;
    QPushButton *maxButton_ = nullptr;
    QPushButton *closeButton_ = nullptr;
    QPoint dragStart_;
    QPoint dragOrigin_;
};

class AddChannelModal : public QWidget {
    Q_OBJECT
public:
    explicit AddChannelModal(QWidget *parent = nullptr) : QWidget(parent, Qt::Dialog | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint) {
        setAttribute(Qt::WA_TranslucentBackground, true);
        setFocusPolicy(Qt::StrongFocus);
        setWindowModality(Qt::WindowModal);
        setWindowTitle(QStringLiteral("Добавить канал"));
        backdrop_ = new QLabel(this);
        backdrop_->setObjectName(QStringLiteral("modalBackdrop"));
        backdrop_->setScaledContents(true);
        backdrop_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        auto *blur = new QGraphicsBlurEffect(backdrop_);
        blur->setBlurRadius(14.0);
        backdrop_->setGraphicsEffect(blur);
        backdrop_->hide();
        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);
        root->addStretch();
        auto *row = new QHBoxLayout;
        row->setContentsMargins(0, 0, 0, 0);
        row->addStretch();
        card_ = new QWidget(this);
        card_->setObjectName(QStringLiteral("modalCard"));
        card_->setFixedWidth(380);
        card_->setAttribute(Qt::WA_StyledBackground, true);
        auto *cardLayout = new QVBoxLayout(card_);
        cardLayout->setContentsMargins(20, 20, 20, 20);
        cardLayout->setSpacing(14);
        auto *header = new QHBoxLayout;
        header->setContentsMargins(0, 0, 0, 0);
        header->setSpacing(0);
        auto *title = new QLabel(QStringLiteral("Добавить канал"), card_);
        title->setObjectName(QStringLiteral("modalTitle"));
        title->setStyleSheet(QStringLiteral("background: transparent;"));
        header->addWidget(title);
        header->addStretch();
        auto *close = new QPushButton(card_);
        close->setObjectName(QStringLiteral("modalCloseBtn"));
        close->setFixedSize(26, 26);
        close->setIcon(makeIcon(SVG_CLOSE, 12));
        close->setIconSize(QSize(12, 12));
        close->setFocusPolicy(Qt::NoFocus);
        close->setCursor(Qt::PointingHandCursor);
        connect(close, &QPushButton::clicked, this, &AddChannelModal::cancelled);
        header->addWidget(close);
        cardLayout->addLayout(header);
        input_ = new QLineEdit(card_);
        input_->setObjectName(QStringLiteral("modalInput"));
        input_->setPlaceholderText(QStringLiteral("Ссылка на Twitch или Kick..."));
        input_->setFixedHeight(38);
        connect(input_, &QLineEdit::returnPressed, this, &AddChannelModal::submit);
        input_->installEventFilter(this);
        cardLayout->addWidget(input_);
        auto *buttons = new QHBoxLayout;
        buttons->setContentsMargins(0, 0, 0, 0);
        buttons->setSpacing(10);
        buttons->addStretch();
        auto *cancel = new QPushButton(QStringLiteral("Отмена"), card_);
        cancel->setObjectName(QStringLiteral("modalCancelBtn"));
        cancel->setFixedHeight(34);
        cancel->setCursor(Qt::PointingHandCursor);
        cancel->setFocusPolicy(Qt::NoFocus);
        connect(cancel, &QPushButton::clicked, this, &AddChannelModal::cancelled);
        buttons->addWidget(cancel);
        auto *add = new QPushButton(QStringLiteral("Добавить"), card_);
        add->setObjectName(QStringLiteral("modalAddBtn"));
        add->setFixedHeight(34);
        add->setCursor(Qt::PointingHandCursor);
        add->setFocusPolicy(Qt::NoFocus);
        connect(add, &QPushButton::clicked, this, &AddChannelModal::submit);
        buttons->addWidget(add);
        cardLayout->addLayout(buttons);
        row->addWidget(card_);
        row->addStretch();
        root->addLayout(row);
        root->addStretch();
        card_->raise();
    }
    void setBackdrop(const QPixmap &pixmap) {
        if (pixmap.isNull()) {
            clearBackdrop();
            return;
        }
        QPixmap tinted = pixmap;
        QPainter painter(&tinted);
        painter.fillRect(tinted.rect(), QColor(14, 14, 16, 104));
        painter.end();
        backdrop_->setPixmap(tinted);
        backdrop_->setGeometry(rect());
        backdrop_->show();
        backdrop_->lower();
        card_->raise();
    }
    void clearBackdrop() {
        backdrop_->clear();
        backdrop_->hide();
    }
    void openModal() {
        input_->clear();
        show();
        raise();
        activateWindow();
        input_->setFocus(Qt::OtherFocusReason);
    }
    void closeModal() { hide(); }

signals:
    void submitted(const QString &value);
    void cancelled();

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(14, 14, 16, 184));
    }
    void resizeEvent(QResizeEvent *event) override {
        QWidget::resizeEvent(event);
        if (backdrop_) backdrop_->setGeometry(rect());
    }
    bool eventFilter(QObject *object, QEvent *event) override {
        if (object == input_ && event->type() == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Escape) {
                emit cancelled();
                return true;
            }
        }
        return QWidget::eventFilter(object, event);
    }
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton && !card_->geometry().contains(event->pos())) emit cancelled();
    }
private slots:
    void submit() {
        const QString value = input_->text().trimmed();
        if (!value.isEmpty()) emit submitted(value);
    }
private:
    QLabel *backdrop_ = nullptr;
    QWidget *card_ = nullptr;
    QLineEdit *input_ = nullptr;
};

class PlayPauseBadge : public QWidget {
    Q_OBJECT
public:
    PlayPauseBadge() : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowTransparentForInput | Qt::NoDropShadowWindowHint | Qt::WindowDoesNotAcceptFocus | Qt::WindowStaysOnTopHint) {
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAttribute(Qt::WA_ShowWithoutActivating, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setAttribute(Qt::WA_NativeWindow, true);
        setFixedSize(72, 72);
        animation_ = new QPropertyAnimation(this, "windowOpacity", this);
        animation_->setEasingCurve(QEasingCurve::OutCubic);
        connect(animation_, &QPropertyAnimation::finished, this, &QWidget::hide);
    }
    void showPersistent(const QString &svg, const QPoint &center) {
        animation_->stop();
        iconSvg_ = svg;
        move(center.x() - 36, center.y() - 36);
        setWindowOpacity(1.0);
        update();
        show();
        raise();
    }
    void showFade(const QString &svg, const QPoint &center, int duration = 450) {
        animation_->stop();
        iconSvg_ = svg;
        move(center.x() - 36, center.y() - 36);
        setWindowOpacity(1.0);
        update();
        show();
        raise();
        animation_->setDuration(duration);
        animation_->setStartValue(1.0);
        animation_->setEndValue(0.0);
        animation_->start();
    }
    void hideNow() {
        animation_->stop();
        hide();
    }
protected:
    void paintEvent(QPaintEvent *) override {
        if (iconSvg_.isEmpty()) return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setBrush(QColor(24, 24, 27, 199));
        painter.setPen(Qt::NoPen);
        painter.drawEllipse(0, 0, 72, 72);
        QSvgRenderer renderer(iconSvg_.toUtf8());
        renderer.render(&painter, QRect(21, 21, 30, 30));
    }
private:
    QString iconSvg_;
    QPropertyAnimation *animation_ = nullptr;
};

class VideoOverlay : public QWidget {
    Q_OBJECT
public:
    explicit VideoOverlay(QWidget *owner = nullptr) : QWidget(owner, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus) {
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAttribute(Qt::WA_ShowWithoutActivating, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        timer_ = new QTimer(this);
        timer_->setInterval(30);
        connect(timer_, &QTimer::timeout, this, [this] { angle_ = (angle_ + 10) % 360; update(); });
        clickTimer_ = new QTimer(this);
        clickTimer_->setSingleShot(true);
        clickTimer_->setInterval(QApplication::doubleClickInterval());
        connect(clickTimer_, &QTimer::timeout, this, &VideoOverlay::clicked);
    }
    QString state() const { return state_; }
    void setState(const QString &state, const QString &text = {}) {
        state_ = state;
        text_ = text;
        if (state_ == QStringLiteral("loading")) timer_->start();
        else timer_->stop();
        update();
    }

signals:
    void clicked();
    void doubleClicked();

protected:
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton && !clickTimer_->isActive()) clickTimer_->start();
    }
    void mouseDoubleClickEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton) {
            clickTimer_->stop();
            emit doubleClicked();
        }
    }
    void paintEvent(QPaintEvent *) override {
        if (state_.isEmpty()) return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (state_ == QStringLiteral("playing")) {
            painter.fillRect(rect(), QColor(0, 0, 0, 1));
        } else if (state_ == QStringLiteral("loading")) {
            painter.fillRect(rect(), Qt::black);
            const int w = width();
            const int h = height();
            if (w < 80 || h < 120) return;
            const int size = 64;
            const int cx = w / 2;
            const int cy = h / 2 - 20;
            const QRect spinner(cx - size / 2, cy - size / 2, size, size);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(QColor(42, 42, 46), 4));
            painter.drawEllipse(spinner);
            QPen pen(QColor(145, 71, 255), 4);
            pen.setCapStyle(Qt::RoundCap);
            painter.setPen(pen);
            painter.drawArc(spinner, -angle_ * 16, 90 * 16);
            painter.setPen(QColor(173, 173, 184));
            QFont font = painter.font();
            font.setPointSize(11);
            painter.setFont(font);
            painter.drawText(QRect(0, cy + size / 2 + 18, w, 30), Qt::AlignCenter, QStringLiteral("Загрузка..."));
        } else if (state_ == QStringLiteral("stopped")) {
            painter.fillRect(rect(), QColor(0, 0, 0, 1));
            const QString text = text_.isEmpty() ? QStringLiteral("Остановлено") : text_;
            QFont font = painter.font();
            font.setPointSize(14);
            font.setBold(true);
            painter.setFont(font);
            const int textWidth = painter.fontMetrics().horizontalAdvance(text);
            const int pillWidth = qMax(textWidth + 60, 120);
            const QRect pill((width() - pillWidth) / 2, (height() - 48) / 2, pillWidth, 48);
            painter.setBrush(QColor(24, 24, 27, 220));
            painter.setPen(Qt::NoPen);
            painter.drawRoundedRect(pill, 24, 24);
            painter.setPen(QColor(239, 239, 241));
            painter.drawText(pill, Qt::AlignCenter, text);
        } else if (state_ == QStringLiteral("idle")) {
            painter.fillRect(rect(), QColor(14, 14, 16, 255));
            QFont font = painter.font();
            font.setPointSize(15);
            font.setWeight(QFont::DemiBold);
            painter.setFont(font);
            painter.setPen(QColor(173, 173, 184));
            painter.drawText(rect().adjusted(24, 24, -24, -24), Qt::AlignCenter | Qt::TextWordWrap, QStringLiteral("Выберите канал для просмотра"));
        }
    }
private:
    QString state_;
    QString text_;
    int angle_ = 0;
    QTimer *timer_ = nullptr;
    QTimer *clickTimer_ = nullptr;
};


class VlcWorker : public QObject {
    Q_OBJECT
public:
    VlcWorker(libvlc_instance_t *instance, libvlc_media_player_t *player, std::shared_ptr<std::atomic<int>> sessionToken)
        : instance_(instance), player_(player), sessionToken_(std::move(sessionToken)) {}

    void initialize(WId windowHandle, int volume) {
        if (!player_ || !instance_) {
            emit initialized(false, QStringLiteral("Не удалось инициализировать VLC-плеер."));
            return;
        }
        libvlc_video_set_mouse_input(player_, 0);
        libvlc_video_set_key_input(player_, 0);
        libvlc_media_player_set_hwnd(player_, reinterpret_cast<void *>(windowHandle));
        libvlc_audio_set_volume(player_, volume);
        eventManager_ = g_vlcApi.playerEventManager(player_);
        if (!eventManager_) {
            emit diagnostic(QStringLiteral("VLC event manager unavailable."));
        } else {
            playingEventAttached_ = g_vlcApi.eventAttach(eventManager_, EventPlayerPlaying, &VlcWorker::handleEvent, this) == 0;
            errorEventAttached_ = g_vlcApi.eventAttach(eventManager_, EventPlayerEncounteredError, &VlcWorker::handleEvent, this) == 0;
            if (!playingEventAttached_ || !errorEventAttached_) {
                emit diagnostic(QStringLiteral("VLC event subscription failed: playing=%1, encountered-error=%2.")
                    .arg(playingEventAttached_ ? 1 : 0)
                    .arg(errorEventAttached_ ? 1 : 0));
            }
        }
        pollTimer_ = new QTimer(this);
        pollTimer_->setInterval(200);
        connect(pollTimer_, &QTimer::timeout, this, [this] { pollPlayback(); });
        emit initialized(true, {});
    }

    void stopForRequest(int session) {
        if (shuttingDown_ || !isCurrent(session)) return;
        if (pollTimer_) pollTimer_->stop();
        activeSession_.store(0, std::memory_order_release);
        if (player_) libvlc_media_player_stop(player_);
        if (!isCurrent(session)) return;
        emit playerStopped(session);
    }

    void openStream(const QString &url, int session, int volume) {
        if (shuttingDown_ || !isCurrent(session)) return;
        if (!player_ || !instance_) {
            emit streamFailed(session, QStringLiteral("VLC-плеер не готов"));
            return;
        }
        if (pollTimer_) pollTimer_->stop();
        activeSession_.store(0, std::memory_order_release);
        libvlc_media_player_stop(player_);
        if (!isCurrent(session)) return;
        const QByteArray encodedUrl = url.toUtf8();
        libvlc_media_t *media = libvlc_media_new_location(instance_, encodedUrl.constData());
        if (!media) {
            if (isCurrent(session)) emit streamFailed(session, QStringLiteral("Не удалось открыть поток VLC"));
            return;
        }
        libvlc_media_player_set_media(player_, media);
        libvlc_media_release(media);
        if (!isCurrent(session)) {
            libvlc_media_player_stop(player_);
            return;
        }
        libvlc_audio_set_volume(player_, volume);
        activeSession_.store(session, std::memory_order_release);
        if (libvlc_media_player_play(player_) != 0) {
            activeSession_.store(0, std::memory_order_release);
            if (isCurrent(session)) emit streamFailed(session, QStringLiteral("VLC не смог запустить поток"));
            return;
        }
        if (!isCurrent(session)) {
            activeSession_.store(0, std::memory_order_release);
            libvlc_media_player_stop(player_);
            return;
        }
        if (pollTimer_) pollTimer_->start();
    }

    void setPaused(int session, bool paused) {
        if (shuttingDown_ || !isCurrent(session) || activeSession_.load(std::memory_order_acquire) != session || !player_) return;
        libvlc_media_player_set_pause(player_, paused ? 1 : 0);
    }

    void setVolume(int volume) {
        if (shuttingDown_ || !player_) return;
        libvlc_audio_set_volume(player_, qBound(0, volume, 100));
    }

    void rebindVideoWindow(WId windowHandle) {
        if (shuttingDown_ || !player_ || !windowHandle) return;
        libvlc_media_player_set_hwnd(player_, reinterpret_cast<void *>(windowHandle));
    }

    void shutdown() {
        if (shuttingDown_) return;
        shuttingDown_ = true;
        if (pollTimer_) pollTimer_->stop();
        activeSession_.store(0, std::memory_order_release);
        if (eventManager_) {
            if (playingEventAttached_) g_vlcApi.eventDetach(eventManager_, EventPlayerPlaying, &VlcWorker::handleEvent, this);
            if (errorEventAttached_) g_vlcApi.eventDetach(eventManager_, EventPlayerEncounteredError, &VlcWorker::handleEvent, this);
            playingEventAttached_ = false;
            errorEventAttached_ = false;
            eventManager_ = nullptr;
        }
        if (player_) {
            libvlc_media_player_stop(player_);
            libvlc_media_player_set_hwnd(player_, nullptr);
            libvlc_media_player_release(player_);
            player_ = nullptr;
        }
        if (instance_) {
            libvlc_release(instance_);
            instance_ = nullptr;
        }
        emit shutdownComplete();
        QThread::currentThread()->quit();
    }

signals:
    void initialized(bool success, const QString &error);
    void playerStopped(int session);
    void streamFailed(int session, const QString &message);
    void playbackStarted(int session);
    void playbackProgress(int session, bool hasTime, bool hasSize);
    void diagnostic(const QString &message);
    void shutdownComplete();

private:
    static constexpr int EventPlayerPlaying = 0x104;
    static constexpr int EventPlayerEncounteredError = 0x10A;

    static void __cdecl handleEvent(const libvlc_event_t *event, void *userData) {
        auto *worker = static_cast<VlcWorker *>(userData);
        if (!worker || !event) return;
        const int session = worker->activeSession_.load(std::memory_order_acquire);
        if (session <= 0 || !worker->isCurrent(session)) return;
        if (event->type == EventPlayerPlaying) {
            emit worker->playbackStarted(session);
            return;
        }
        if (event->type == EventPlayerEncounteredError) {
            const char *details = g_vlcApi.errorMessage ? g_vlcApi.errorMessage() : nullptr;
            const QString reason = details && *details
                ? QString::fromUtf8(details).trimmed()
                : QStringLiteral("VLC сообщает об ошибке воспроизведения");
            emit worker->diagnostic(QStringLiteral("VLC event MediaPlayerEncounteredError, session %1: %2").arg(session).arg(reason));
            emit worker->streamFailed(session, reason);
        }
    }

    bool isCurrent(int session) const {
        return sessionToken_ && sessionToken_->load(std::memory_order_acquire) == session;
    }

    void pollPlayback() {
        const int session = activeSession_.load(std::memory_order_acquire);
        if (shuttingDown_ || !player_ || session <= 0 || !isCurrent(session)) {
            if (pollTimer_ && session > 0) pollTimer_->stop();
            return;
        }
        const bool hasTime = libvlc_media_player_get_time(player_) > 0;
        unsigned int width = 0;
        unsigned int height = 0;
        const bool hasSize = libvlc_video_get_size(player_, 0, &width, &height) == 0 && width > 0 && height > 0;
        emit playbackProgress(session, hasTime, hasSize);
    }

    libvlc_instance_t *instance_ = nullptr;
    libvlc_media_player_t *player_ = nullptr;
    libvlc_event_manager_t *eventManager_ = nullptr;
    std::shared_ptr<std::atomic<int>> sessionToken_;
    QTimer *pollTimer_ = nullptr;
    std::atomic<int> activeSession_{0};
    bool playingEventAttached_ = false;
    bool errorEventAttached_ = false;
    bool shuttingDown_ = false;
};

class AccountsWebPage : public QWebEnginePage {
    Q_OBJECT
public:
    explicit AccountsWebPage(QWebEngineProfile *profile, QWebEngineView *view, QObject *parent = nullptr)
        : QWebEnginePage(profile, parent), view_(view) {}

protected:
    QWebEnginePage *createWindow(WebWindowType) override {
        if (!view_) return nullptr;
        auto *popupPage = new AccountsWebPage(profile(), view_, view_);
        view_->setPage(popupPage);
        return popupPage;
    }

private:
    QPointer<QWebEngineView> view_;
};

class AccountsOverlay : public QWidget {
    Q_OBJECT
public:
    using ClearSessionCallback = std::function<void(const QString &)>;
    using ReloadChatCallback = std::function<void()>;

    explicit AccountsOverlay(QWebEngineProfile *profile, QWidget *parent, ClearSessionCallback clearSession, ReloadChatCallback reloadChat)
        : QWidget(parent), profile_(profile), clearSession_(std::move(clearSession)), reloadChat_(std::move(reloadChat)) {
        setObjectName(QStringLiteral("accountsOverlay"));
        setAttribute(Qt::WA_StyledBackground, true);
        setAttribute(Qt::WA_NativeWindow, true);
        setFocusPolicy(Qt::StrongFocus);
        setStyleSheet(QStringLiteral(R"QSS(
            QWidget#accountsOverlay { background-color: rgba(0, 0, 0, 170); }
            QWidget#accountsCard { background-color: #18181B; border: 1px solid #2A2A32; border-radius: 12px; }
            QLabel#accountsTitle { color: #efeff1; font-size: 14px; font-weight: 700; background: transparent; }
            QLabel#accountsStatus { color: #adadb8; font-size: 11px; background: transparent; }
            QPushButton#accountsTab { background-color: #1f1f23; color: #efeff1; border: 1px solid #2a2a32; border-radius: 6px; padding: 7px 14px; font-size: 12px; font-weight: 600; }
            QPushButton#accountsTab:hover { background-color: #2f2f35; }
            QPushButton#accountsTab:checked { background-color: #2b2240; border: 1px solid #9147ff; }
            QPushButton#accountsLogout { background-color: #1f1f23; color: #efeff1; border: 1px solid #2a2a32; border-radius: 6px; padding: 7px 14px; font-size: 12px; font-weight: 600; }
            QPushButton#accountsLogout:hover { background-color: #3a2528; border-color: #8e343d; }
            QPushButton#accountsClose { background: transparent; color: #adadb8; border: none; border-radius: 5px; font-size: 22px; }
            QPushButton#accountsClose:hover { background-color: #eb0400; color: #ffffff; }
            QWebEngineView#accountsWebView { background-color: #0e0e10; border: none; }
        )QSS"));

        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);
        root->addStretch(1);

        auto *centerRow = new QHBoxLayout;
        centerRow->setContentsMargins(0, 0, 0, 0);
        centerRow->addStretch(1);

        card_ = new QWidget(this);
        card_->setObjectName(QStringLiteral("accountsCard"));
        card_->setAttribute(Qt::WA_StyledBackground, true);
        card_->setFixedSize(460, 660);

        auto *cardLayout = new QVBoxLayout(card_);
        cardLayout->setContentsMargins(14, 12, 14, 12);
        cardLayout->setSpacing(8);

        auto *header = new QHBoxLayout;
        header->setContentsMargins(2, 0, 0, 0);
        header->setSpacing(0);

        auto *title = new QLabel(QStringLiteral("Аккаунты"), card_);
        title->setObjectName(QStringLiteral("accountsTitle"));
        header->addWidget(title);
        header->addStretch();

        auto *closeButton = new QPushButton(QStringLiteral("×"), card_);
        closeButton->setObjectName(QStringLiteral("accountsClose"));
        closeButton->setFixedSize(30, 30);
        closeButton->setCursor(Qt::PointingHandCursor);
        closeButton->setFocusPolicy(Qt::NoFocus);
        connect(closeButton, &QPushButton::clicked, this, &AccountsOverlay::closeRequested);
        header->addWidget(closeButton);
        cardLayout->addLayout(header);

        auto *toolbar = new QHBoxLayout;
        toolbar->setContentsMargins(0, 0, 0, 0);
        toolbar->setSpacing(8);

        twitchButton_ = new QPushButton(QStringLiteral("Twitch"), card_);
        kickButton_ = new QPushButton(QStringLiteral("Kick"), card_);

        for (QPushButton *button : {twitchButton_, kickButton_}) {
            button->setObjectName(QStringLiteral("accountsTab"));
            button->setCheckable(true);
            button->setCursor(Qt::PointingHandCursor);
            button->setFocusPolicy(Qt::NoFocus);
            button->setFixedHeight(34);
            button->setMinimumWidth(72);
        }

        connect(twitchButton_, &QPushButton::clicked, this, [this] { selectPlatform(QStringLiteral("twitch")); });
        connect(kickButton_, &QPushButton::clicked, this, [this] { selectPlatform(QStringLiteral("kick")); });

        toolbar->addWidget(twitchButton_);
        toolbar->addWidget(kickButton_);
        toolbar->addStretch();

        logoutButton_ = new QPushButton(QStringLiteral("Выйти"), card_);
        logoutButton_->setObjectName(QStringLiteral("accountsLogout"));
        logoutButton_->setCursor(Qt::PointingHandCursor);
        logoutButton_->setFocusPolicy(Qt::NoFocus);
        logoutButton_->setFixedHeight(34);
        connect(logoutButton_, &QPushButton::clicked, this, &AccountsOverlay::clearSelectedSession);
        toolbar->addWidget(logoutButton_);
        cardLayout->addLayout(toolbar);

        view_ = new QWebEngineView(card_);
        view_->setObjectName(QStringLiteral("accountsWebView"));
        view_->setPage(new AccountsWebPage(profile_, view_, view_));
        view_->page()->setBackgroundColor(QColor(14, 14, 16));
        view_->page()->settings()->setAttribute(QWebEngineSettings::JavascriptEnabled, true);
        view_->page()->settings()->setAttribute(QWebEngineSettings::LocalStorageEnabled, true);
        view_->page()->settings()->setAttribute(QWebEngineSettings::JavascriptCanOpenWindows, true);
        view_->setContextMenuPolicy(Qt::NoContextMenu);
        view_->setMinimumSize(420, 480);
        view_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        cardLayout->addWidget(view_, 1);

        tokenRow_ = new QWidget(card_);
        auto *tokenLayout = new QHBoxLayout(tokenRow_);
        tokenLayout->setContentsMargins(0, 0, 0, 0);
        tokenLayout->setSpacing(8);
        tokenInput_ = new QLineEdit(tokenRow_);
        tokenInput_->setPlaceholderText(QStringLiteral("Или вставьте auth-token из куки Twitch..."));
        tokenInput_->setFixedHeight(32);
        tokenInput_->setClearButtonEnabled(true);
        tokenApplyButton_ = new QPushButton(QStringLiteral("Применить"), tokenRow_);
        tokenApplyButton_->setObjectName(QStringLiteral("accountsTab"));
        tokenApplyButton_->setFixedHeight(32);
        tokenApplyButton_->setCursor(Qt::PointingHandCursor);
        tokenApplyButton_->setFocusPolicy(Qt::NoFocus);
        tokenLayout->addWidget(tokenInput_, 1);
        tokenLayout->addWidget(tokenApplyButton_);
        cardLayout->addWidget(tokenRow_);
        connect(tokenApplyButton_, &QPushButton::clicked, this, &AccountsOverlay::applyTwitchToken);
        connect(tokenInput_, &QLineEdit::returnPressed, this, &AccountsOverlay::applyTwitchToken);

        status_ = new QLabel(QStringLiteral("Войдите в аккаунт. Сессия сохраняется между запусками приложения."), card_);
        status_->setObjectName(QStringLiteral("accountsStatus"));
        status_->setFixedHeight(18);
        cardLayout->addWidget(status_);

        centerRow->addWidget(card_);
        centerRow->addStretch(1);
        root->addLayout(centerRow);
        root->addStretch(1);

        selectPlatform(QStringLiteral("twitch"));
    }

    void raiseCard() {
        if (card_) card_->raise();
    }

signals:
    void closeRequested();

protected:
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton && card_ && !card_->geometry().contains(event->pos())) {
            emit closeRequested();
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void keyPressEvent(QKeyEvent *event) override {
        if (event->key() == Qt::Key_Escape) {
            emit closeRequested();
            event->accept();
            return;
        }
        QWidget::keyPressEvent(event);
    }

private:
    QUrl platformUrl() const {
        return platform_ == QStringLiteral("kick")
            ? QUrl(QStringLiteral("https://kick.com/login"))
            : QUrl(QStringLiteral("https://www.twitch.tv/login"));
    }

    void selectPlatform(const QString &platform) {
        platform_ = platform;
        twitchButton_->setChecked(platform_ == QStringLiteral("twitch"));
        kickButton_->setChecked(platform_ == QStringLiteral("kick"));
        tokenRow_->setVisible(platform_ == QStringLiteral("twitch"));
        status_->setText(platform_ == QStringLiteral("twitch")
            ? QStringLiteral("Войдите в Twitch. Поддерживается двухфакторная аутентификация.")
            : QStringLiteral("Войдите в Kick. Сессия будет сохранена в профиле приложения."));
        view_->setUrl(platformUrl());
    }

    void applyTwitchToken() {
        QByteArray token = tokenInput_->text().trimmed().toUtf8();
        if (token.startsWith("auth-token=")) token.remove(0, 11);
        const qsizetype separator = token.indexOf(';');
        if (separator >= 0) token = token.left(separator);
        if (token.isEmpty() || !profile_) {
            status_->setText(QStringLiteral("Введите auth-token Twitch."));
            return;
        }
        QNetworkCookie cookie(QByteArrayLiteral("auth-token"), token);
        cookie.setDomain(QStringLiteral(".twitch.tv"));
        cookie.setPath(QStringLiteral("/"));
        cookie.setSecure(true);
        cookie.setHttpOnly(true);
        cookie.setExpirationDate(QDateTime::currentDateTimeUtc().addDays(365));
        profile_->cookieStore()->setCookie(cookie, QUrl(QStringLiteral("https://www.twitch.tv")));
        tokenInput_->clear();
        status_->setText(QStringLiteral("Токен Twitch применён. Обновляю сессию."));
        view_->setUrl(QUrl(QStringLiteral("https://www.twitch.tv")));
        if (reloadChat_) reloadChat_();
    }

    void clearSelectedSession() {
        view_->page()->runJavaScript(QStringLiteral("try { localStorage.clear(); sessionStorage.clear(); } catch (e) {}"));
        if (clearSession_) clearSession_(platform_);
        status_->setText(platform_ == QStringLiteral("twitch")
            ? QStringLiteral("Сессия Twitch очищена.")
            : QStringLiteral("Сессия Kick очищена."));
        const QUrl target = platformUrl();
        QTimer::singleShot(450, this, [this, target] {
            if (view_) view_->setUrl(target);
        });
    }

    QWebEngineProfile *profile_ = nullptr;
    ClearSessionCallback clearSession_;
    ReloadChatCallback reloadChat_;
    QWidget *card_ = nullptr;
    QWebEngineView *view_ = nullptr;
    QWidget *tokenRow_ = nullptr;
    QLineEdit *tokenInput_ = nullptr;
    QPushButton *tokenApplyButton_ = nullptr;
    QPushButton *twitchButton_ = nullptr;
    QPushButton *kickButton_ = nullptr;
    QPushButton *logoutButton_ = nullptr;
    QLabel *status_ = nullptr;
    QString platform_ = QStringLiteral("twitch");
};
class MainWindow : public QMainWindow {
public:
    explicit MainWindow() {
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
        setWindowTitle(QStringLiteral("Twitch VLC Viewer"));
        resize(1280, 760);
        setMinimumSize(900, 540);
        configPath_ = QDir(appDirectory()).filePath(QStringLiteral("channels.json"));
        channels_ = loadChannels();
        network_ = new QNetworkAccessManager(this);
        initializeWebProfile();
        initializeVlc();
        buildUi();
        connect(titleBar_, &TitleBar::accountsRequested, this, [this] { showAccountsDialog(); });
        setStyleSheet(APP_STYLE);
        populateChannels();
        overlay_ = new VideoOverlay(this);
        overlay_->setState(QStringLiteral("idle"), QStringLiteral("Выберите канал для просмотра"));
        connect(overlay_, &VideoOverlay::clicked, this, [this] { onOverlayClicked(); });
        connect(overlay_, &VideoOverlay::doubleClicked, this, [this] { onOverlayDoubleClicked(); });
        badge_ = new PlayPauseBadge;
        modal_ = new AddChannelModal(this);
        modal_->hide();
        connect(modal_, &AddChannelModal::submitted, this, [this](const QString &raw) { addChannelFromUrl(raw); closeAddModal(); });
        connect(modal_, &AddChannelModal::cancelled, this, [this] { closeAddModal(); });
        qApp->installEventFilter(this);
        videoFrame_->installEventFilter(this);
        geoTimer_ = new QTimer(this);
        geoTimer_->setInterval(16);
        connect(geoTimer_, &QTimer::timeout, this, [this] { updateOverlayGeometry(); });
        geoTimer_->start();
        badgeTimer_ = new QTimer(this);
        badgeTimer_->setInterval(50);
        connect(badgeTimer_, &QTimer::timeout, this, [this] { syncBadgePosition(); });
        barAnimation_ = new QPropertyAnimation(controlBar_, "maximumHeight", this);
        barAnimation_->setDuration(220);
        barAnimation_->setEasingCurve(QEasingCurve::OutCubic);
        connect(barAnimation_, &QPropertyAnimation::finished, this, [this] { onBarAnimationFinished(); });
        controlBar_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        controlBar_->setMinimumHeight(0);
        controlBar_->setMaximumHeight(0);
        controlBar_->hide();
        sidebarAnimation_ = new QVariantAnimation(this);
        sidebarAnimation_->setDuration(200);
        sidebarAnimation_->setEasingCurve(QEasingCurve::OutCubic);
        connect(sidebarAnimation_, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) { applySidebarWidth(value); });
        if (vlcReady_) startVlcWorker();
        statusTimer_ = new QTimer(this);
        statusTimer_->setInterval(30000);
        connect(statusTimer_, &QTimer::timeout, this, [this] { refreshAllChannelStatuses(); });
        statusTimer_->start();
        refreshAllChannelStatuses();
    }

    bool isReady() const { return vlcReady_; }
    QString startupError() const { return startupError_; }

    ~MainWindow() override {
        if (vlcThread_ && vlcThread_->isRunning()) {
            if (!workerShutdownRequested_ && vlcWorker_) {
                QPointer<VlcWorker> worker(vlcWorker_);
                QMetaObject::invokeMethod(vlcWorker_, [worker] {
                    if (worker) worker->shutdown();
                }, Qt::BlockingQueuedConnection);
                workerShutdownRequested_ = true;
            }
            vlcThread_->wait();
        }
    }

protected:
    void changeEvent(QEvent *event) override {
        if (event->type() == QEvent::WindowStateChange) {
            titleBar_->setMaximizedIcon(isMaximized());
            if (isMinimized()) {
                hideBadge();
                if (modalOpen_) modal_->hide();
            } else {
                QTimer::singleShot(0, this, [this] {
                    if (!fullscreenRestorePending_) restoreToAvailableWorkArea();
                    updateOverlayGeometry();
                    syncBadgePosition();
                    if (modalOpen_) {
                        syncModalGeometry();
                        if (!modal_->isVisible()) {
                            modal_->show();
                            modal_->raise();
                            modal_->activateWindow();
                        }
                    }
                });
            }
        } else if (event->type() == QEvent::ActivationChange) {
            if (!isActiveWindow()) {
                if (overlay_ && overlay_->isVisible()) overlay_->hide();
            } else {
                QTimer::singleShot(0, this, [this] { updateOverlayGeometry(); syncBadgePosition(); });
            }
        }
        QMainWindow::changeEvent(event);
    }
    void moveEvent(QMoveEvent *event) override {
        QMainWindow::moveEvent(event);
        if (modalOpen_) syncModalGeometry();
        QTimer::singleShot(0, this, [this] { updateOverlayGeometry(); syncBadgePosition(); });
    }
    void resizeEvent(QResizeEvent *event) override {
        QMainWindow::resizeEvent(event);
        if (modalOpen_) syncModalGeometry();
        if (accountsOverlay_ && centralWidget()) accountsOverlay_->setGeometry(centralWidget()->rect());
        QTimer::singleShot(0, this, [this] {
            updateOverlayGeometry();
            syncBadgePosition();
            if (accountsOverlay_ && centralWidget()) {
                accountsOverlay_->setGeometry(centralWidget()->rect());
                if (accountsOverlay_->isVisible()) accountsOverlay_->raise();
            }
        });
    }
    bool eventFilter(QObject *object, QEvent *event) override {
        const QEvent::Type type = event->type();
        if (type == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Escape) {
                if (accountsOverlay_ && accountsOverlay_->isVisible()) { closeAccountsDialog(); return true; }
                if (modalOpen_) { closeAddModal(); return true; }
                if (fullscreenMode_) { toggleFullscreen(); return true; }
            }
        } else if (type == QEvent::MouseButtonPress) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->button() == Qt::LeftButton && isActiveWindow() && !isMaximized() && !isFullScreen() && !modalOpen_) {
                if (!qobject_cast<QPushButton *>(qobject_cast<QWidget *>(object)) &&
                    !qobject_cast<QComboBox *>(qobject_cast<QWidget *>(object)) &&
                    !qobject_cast<QLineEdit *>(qobject_cast<QWidget *>(object)) &&
                    !qobject_cast<QSlider *>(qobject_cast<QWidget *>(object))) {
                    const QPoint global = mouse->globalPosition().toPoint();
                    const QRect geometry = this->geometry();
                    constexpr int edge = 5;
                    Qt::Edges edges;
                    if (global.x() >= geometry.x() && global.x() <= geometry.x() + edge) edges |= Qt::LeftEdge;
                    else if (global.x() <= geometry.right() && global.x() >= geometry.right() - edge) edges |= Qt::RightEdge;
                    if (global.y() >= geometry.y() && global.y() <= geometry.y() + edge) edges |= Qt::TopEdge;
                    else if (global.y() <= geometry.bottom() && global.y() >= geometry.bottom() - edge) edges |= Qt::BottomEdge;
                    if (edges != Qt::Edges()) {
                        if (windowHandle()) { windowHandle()->startSystemResize(edges); return true; }
                    }
                }
            }
        } else if (type == QEvent::MouseButtonDblClick && object == videoFrame_ && canToggleFullscreen()) {
            toggleFullscreen();
            return true;
        }
        return QMainWindow::eventFilter(object, event);
    }
    void showEvent(QShowEvent *event) override {
        QMainWindow::showEvent(event);
        QTimer::singleShot(0, this, [this] {
            updateOverlayGeometry();
            if (accountsOverlay_ && centralWidget()) accountsOverlay_->setGeometry(centralWidget()->rect());
        });
    }
    void closeEvent(QCloseEvent *event) override {
        closing_ = true;
        ++sessionId_;
        if (geoTimer_) geoTimer_->stop();
        if (badgeTimer_) badgeTimer_->stop();
        if (statusTimer_) statusTimer_->stop();
        hideBadge();
        killCurrentResolver();
        if (playbackTimer_) {
            playbackTimer_->stop();
            playbackTimer_->deleteLater();
            playbackTimer_ = nullptr;
        }
        if (barAnimation_) barAnimation_->stop();
        if (sidebarAnimation_) sidebarAnimation_->stop();
        if (modal_) { modal_->hide(); modal_->clearBackdrop(); modal_->close(); }
        const auto replies = findChildren<QNetworkReply *>();
        for (QNetworkReply *reply : replies) reply->abort();
        sessionToken_->store(sessionId_, std::memory_order_release);
        if (vlcWorker_ && vlcThread_ && vlcThread_->isRunning() && !workerShutdownRequested_) {
            workerShutdownRequested_ = true;
            QPointer<VlcWorker> worker(vlcWorker_);
            QMetaObject::invokeMethod(vlcWorker_, [worker] {
                if (worker) worker->shutdown();
            }, Qt::QueuedConnection);
        }
        if (overlay_) overlay_->close();
        if (badge_) badge_->close();
        QMainWindow::closeEvent(event);
    }

private:
    void restoreToAvailableWorkArea(const QRect &requestedGeometry = QRect()) {
        if (isMaximized() || isFullScreen() || isMinimized()) return;
        QRect restored = requestedGeometry.isValid() && !requestedGeometry.isEmpty() ? requestedGeometry : normalGeometry();
        if (!restored.isValid() || restored.isEmpty()) restored = geometry();
        QScreen *screen = QGuiApplication::screenAt(restored.center());
        if (!screen) screen = QGuiApplication::screenAt(QCursor::pos());
        if (!screen) screen = QGuiApplication::primaryScreen();
        if (!screen) return;
        const QRect workArea = screen->availableGeometry();
        if (workArea.isEmpty()) return;
        const int minWidth = qMin(minimumWidth(), workArea.width());
        const int minHeight = qMin(minimumHeight(), workArea.height());
        const int width = qBound(minWidth, restored.width(), workArea.width());
        const int height = qBound(minHeight, restored.height(), workArea.height());
        const int x = qBound(workArea.left(), restored.left(), workArea.right() - width + 1);
        const int y = qBound(workArea.top(), restored.top(), workArea.bottom() - height + 1);
        const QRect safeGeometry(x, y, width, height);
        if (geometry() != safeGeometry) setGeometry(safeGeometry);
    }

    void writeVlcLog(const QString &message) {
        QFile log(QDir(appDirectory()).filePath(QStringLiteral("streamlink-multistream.log")));
        const QString line = QStringLiteral("[%1] %2").arg(QDateTime::currentDateTime().toString(Qt::ISODateWithMs), message);
        if (log.open(QIODevice::WriteOnly | QIODevice::Append)) log.write((line + QLatin1Char('\n')).toUtf8());
    }

    void initializeVlc() {
        const QString appDir = appDirectory();
        const std::wstring appWide = QDir::toNativeSeparators(appDir).toStdWString();
        SetDllDirectoryW(appWide.c_str());
        QString pluginPath = QDir(appDir).filePath(QStringLiteral("vlc/plugins"));
        if (!QDir(pluginPath).exists()) {
            const QString fallback = QDir(appDir).filePath(QStringLiteral("plugins"));
            if (QDir(fallback).exists()) pluginPath = fallback;
        }
        if (!QDir(pluginPath).exists()) {
            startupError_ = QStringLiteral("Не найдена папка плагинов VLC. Ожидался путь: %1").arg(pluginPath);
            writeVlcLog(startupError_);
            return;
        }
        const std::wstring pluginWide = QDir::toNativeSeparators(pluginPath).toStdWString();
        SetEnvironmentVariableW(L"VLC_PLUGIN_PATH", pluginWide.c_str());
        _wputenv_s(L"VLC_PLUGIN_PATH", pluginWide.c_str());
        writeVlcLog(QStringLiteral("App directory: %1").arg(appDir));
        writeVlcLog(QStringLiteral("VLC plugin directory: %1").arg(pluginPath));
        if (!g_vlcApi.load(appDir)) {
            startupError_ = g_vlcApi.error();
            writeVlcLog(startupError_);
            return;
        }
        const char *args[] = {"--no-video-title-show", "--quiet", "--network-caching=1000"};
        vlc_ = libvlc_new(3, args);
        if (!vlc_) {
            const char *details = g_vlcApi.errorMessage ? g_vlcApi.errorMessage() : nullptr;
            startupError_ = QStringLiteral("libvlc_new не смог создать VLC instance.%1")
                .arg(details && *details ? QStringLiteral("\n") + QString::fromUtf8(details) : QString());
            writeVlcLog(startupError_);
            return;
        }
        player_ = libvlc_media_player_new(vlc_);
        if (!player_) {
            startupError_ = QStringLiteral("libvlc_media_player_new вернул пустой указатель.");
            writeVlcLog(startupError_);
            libvlc_release(vlc_);
            vlc_ = nullptr;
            return;
        }
        vlcReady_ = true;
        writeVlcLog(QStringLiteral("VLC initialized successfully."));
    }

    void startVlcWorker() {
        if (!vlc_ || !player_ || vlcWorker_) return;
        vlcThread_ = new QThread(this);
        vlcWorker_ = new VlcWorker(vlc_, player_, sessionToken_);
        vlc_ = nullptr;
        player_ = nullptr;
        vlcWorker_->moveToThread(vlcThread_);
        connect(vlcThread_, &QThread::finished, vlcWorker_, &QObject::deleteLater);
        connect(vlcWorker_, &VlcWorker::initialized, this, [this](bool success, const QString &error) {
            if (success) return;
            vlcReady_ = false;
            startupError_ = error;
            writeVlcLog(error);
        }, Qt::QueuedConnection);
        connect(vlcWorker_, &VlcWorker::streamFailed, this, [this](int session, const QString &message) {
            onStreamError(message, session);
        }, Qt::QueuedConnection);
        connect(vlcWorker_, &VlcWorker::diagnostic, this, [this](const QString &message) {
            writeVlcLog(message);
        }, Qt::QueuedConnection);
        connect(vlcWorker_, &VlcWorker::playbackStarted, this, [this](int session) {
            if (session == sessionId_) markPlaybackStarted();
        }, Qt::QueuedConnection);
        connect(vlcWorker_, &VlcWorker::playbackProgress, this, [this](int session, bool hasTime, bool hasSize) {
            if (session != sessionId_ || !loading_ || playbackStarted_) return;
            if ((currentQuality_ == QStringLiteral("audio_only") && hasTime) ||
                (currentQuality_ != QStringLiteral("audio_only") && hasTime && hasSize)) markPlaybackStarted();
        }, Qt::QueuedConnection);
        vlcThread_->start();
        const WId windowHandle = videoFrame_->winId();
        const int volume = volumeSlider_->value();
        QPointer<VlcWorker> worker(vlcWorker_);
        QMetaObject::invokeMethod(vlcWorker_, [worker, windowHandle, volume] {
            if (worker) worker->initialize(windowHandle, volume);
        }, Qt::QueuedConnection);
    }

    void rebindVideoSurface() {
        QTimer::singleShot(0, this, [this] {
            if (closing_ || !videoFrame_ || !vlcWorker_ || !vlcThread_ || !vlcThread_->isRunning() || workerShutdownRequested_) return;
            const WId handle = videoFrame_->winId();
            if (!handle) return;
            QPointer<VlcWorker> worker(vlcWorker_);
            QMetaObject::invokeMethod(vlcWorker_, [worker, handle] {
                if (worker) worker->rebindVideoWindow(handle);
            }, Qt::QueuedConnection);
        });
        QTimer::singleShot(120, this, [this] {
            if (closing_ || !videoFrame_ || !vlcWorker_ || !vlcThread_ || !vlcThread_->isRunning() || workerShutdownRequested_) return;
            const WId handle = videoFrame_->winId();
            if (!handle) return;
            QPointer<VlcWorker> worker(vlcWorker_);
            QMetaObject::invokeMethod(vlcWorker_, [worker, handle] {
                if (worker) worker->rebindVideoWindow(handle);
            }, Qt::QueuedConnection);
        });
    }

    void requestPlayerStop(int session) {
        if (!vlcWorker_ || !vlcThread_ || !vlcThread_->isRunning() || workerShutdownRequested_) return;
        QPointer<VlcWorker> worker(vlcWorker_);
        QMetaObject::invokeMethod(vlcWorker_, [worker, session] {
            if (worker) worker->stopForRequest(session);
        }, Qt::QueuedConnection);
    }

    void requestPlayerOpen(const QString &url, int session) {
        if (session != sessionId_ || closing_) return;
        if (!vlcWorker_ || !vlcThread_ || !vlcThread_->isRunning() || workerShutdownRequested_) {
            onStreamError(QStringLiteral("VLC-плеер не готов"), session);
            return;
        }
        QPointer<VlcWorker> worker(vlcWorker_);
        const int volume = volumeSlider_->value();
        QMetaObject::invokeMethod(vlcWorker_, [worker, url, session, volume] {
            if (worker) worker->openStream(url, session, volume);
        }, Qt::QueuedConnection);
    }

    void requestPlayerPause(int session, bool paused) {
        if (!vlcWorker_ || !vlcThread_ || !vlcThread_->isRunning() || workerShutdownRequested_) return;
        QPointer<VlcWorker> worker(vlcWorker_);
        QMetaObject::invokeMethod(vlcWorker_, [worker, session, paused] {
            if (worker) worker->setPaused(session, paused);
        }, Qt::QueuedConnection);
    }

    void requestPlayerVolume(int value) {
        if (!vlcWorker_ || !vlcThread_ || !vlcThread_->isRunning() || workerShutdownRequested_) return;
        QPointer<VlcWorker> worker(vlcWorker_);
        QMetaObject::invokeMethod(vlcWorker_, [worker, value] {
            if (worker) worker->setVolume(value);
        }, Qt::QueuedConnection);
    }

    void buildUi() {
        auto *central = new QWidget(this);
        auto *root = new QVBoxLayout(central);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);
        contentRoot_ = new QWidget(central);
        auto *contentLayout = new QVBoxLayout(contentRoot_);
        contentLayout->setContentsMargins(0, 0, 0, 0);
        contentLayout->setSpacing(0);
        titleBar_ = new TitleBar(contentRoot_, this);
        contentLayout->addWidget(titleBar_);
        auto *body = new QWidget(contentRoot_);
        auto *bodyLayout = new QHBoxLayout(body);
        bodyLayout->setContentsMargins(0, 0, 0, 0);
        bodyLayout->setSpacing(0);
        sidebar_ = new QWidget(body);
        sidebar_->setObjectName(QStringLiteral("sidebar"));
        sidebar_->setMinimumWidth(280);
        sidebar_->setMaximumWidth(280);
        auto *sideLayout = new QVBoxLayout(sidebar_);
        sideLayout->setContentsMargins(0, 0, 0, 0);
        sideLayout->setSpacing(0);
        sidebarHeader_ = new QWidget(sidebar_);
        sidebarHeaderLayout_ = new QHBoxLayout(sidebarHeader_);
        sidebarHeaderLayout_->setContentsMargins(16, 12, 8, 6);
        sidebarHeaderLayout_->setSpacing(4);
        sidebarTitle_ = new QLabel(QStringLiteral("КАНАЛЫ"), sidebarHeader_);
        sidebarTitle_->setObjectName(QStringLiteral("sectionLabel"));
        sidebarHeaderLayout_->addWidget(sidebarTitle_);
        sidebarHeaderLayout_->addStretch();
        sidebarToggleButton_ = new QPushButton(sidebarHeader_);
        sidebarToggleButton_->setObjectName(QStringLiteral("sidebarToggleBtn"));
        sidebarToggleButton_->setFixedSize(28, 28);
        sidebarToggleButton_->setCursor(Qt::PointingHandCursor);
        sidebarToggleButton_->setFocusPolicy(Qt::NoFocus);
        sidebarToggleButton_->setIcon(makeIcon(SVG_CHEVRON_LEFT, 16));
        sidebarToggleButton_->setIconSize(QSize(16, 16));
        connect(sidebarToggleButton_, &QPushButton::clicked, this, [this] { toggleSidebar(); });
        sidebarHeaderLayout_->addWidget(sidebarToggleButton_);
        sideLayout->addWidget(sidebarHeader_);
        channelContainer_ = new QWidget(sidebar_);
        channelContainer_->setObjectName(QStringLiteral("channelContainer"));
        channelLayout_ = new QVBoxLayout(channelContainer_);
        channelLayout_->setContentsMargins(6, 4, 6, 4);
        channelLayout_->setSpacing(6);
        channelLayout_->addStretch();
        scroll_ = new QScrollArea(sidebar_);
        scroll_->setWidgetResizable(true);
        scroll_->setWidget(channelContainer_);
        scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        sideLayout->addWidget(scroll_, 1);
        auto *addRow = new QHBoxLayout;
        addRow->setContentsMargins(12, 10, 12, 14);
        addRow->setSpacing(0);
        addButton_ = new QPushButton(sidebar_);
        addButton_->setObjectName(QStringLiteral("addButton"));
        addButton_->setFixedHeight(40);
        addButton_->setCursor(Qt::PointingHandCursor);
        addButton_->setIcon(makeIcon(SVG_PLUS, 18));
        addButton_->setIconSize(QSize(18, 18));
        addButton_->setFocusPolicy(Qt::NoFocus);
        connect(addButton_, &QPushButton::clicked, this, [this] { openAddModal(); });
        addRow->addWidget(addButton_);
        sideLayout->addLayout(addRow);
        bodyLayout->addWidget(sidebar_);
        mainArea_ = new QWidget(body);
        auto *mainLayout = new QVBoxLayout(mainArea_);
        mainLayout->setContentsMargins(0, 0, 0, 0);
        mainLayout->setSpacing(0);
        videoContainer_ = new QWidget(mainArea_);
        videoContainer_->setObjectName(QStringLiteral("videoContainer"));
        videoContainer_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        auto *videoLayout = new QVBoxLayout(videoContainer_);
        videoLayout->setContentsMargins(0, 0, 0, 0);
        videoLayout->setSpacing(0);
        videoFrame_ = new QFrame(videoContainer_);
        videoFrame_->setObjectName(QStringLiteral("videoFrame"));
        videoFrame_->setAttribute(Qt::WA_NativeWindow, true);
        videoFrame_->setAttribute(Qt::WA_DontCreateNativeAncestors, true);
        videoFrame_->setAttribute(Qt::WA_PaintOnScreen, true);
        videoFrame_->setAttribute(Qt::WA_OpaquePaintEvent, true);
        videoFrame_->setUpdatesEnabled(false);
        videoFrame_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        videoLayout->addWidget(videoFrame_, 1);
        mainLayout->addWidget(videoContainer_, 1);
        infoBar_ = new QWidget(mainArea_);
        infoBar_->setObjectName(QStringLiteral("infoBar"));
        infoBar_->setFixedHeight(54);
        auto *infoLayout = new QHBoxLayout(infoBar_);
        infoLayout->setContentsMargins(12, 8, 12, 8);
        infoLayout->setSpacing(12);
        infoAvatar_ = new QLabel(infoBar_);
        infoAvatar_->setFixedSize(36, 36);
        infoAvatar_->setAlignment(Qt::AlignCenter);
        infoAvatar_->setStyleSheet(QStringLiteral("background-color: #2a2a2e; border: 2px solid transparent; border-radius: 18px; color: #efeff1; font-size: 14px; font-weight: 700;"));
        infoLayout->addWidget(infoAvatar_);
        auto *infoText = new QWidget(infoBar_);
        infoText->setStyleSheet(QStringLiteral("background: transparent;"));
        auto *infoTextLayout = new QVBoxLayout(infoText);
        infoTextLayout->setContentsMargins(0, 0, 0, 0);
        infoTextLayout->setSpacing(2);
        infoTitle_ = new ElidedLabel(infoText);
        infoTitle_->setStyleSheet(QStringLiteral("background: transparent; color: #efeff1; font-size: 13px; font-weight: 600;"));
        infoTextLayout->addWidget(infoTitle_);
        auto *metaWidget = new QWidget(infoText);
        metaWidget->setStyleSheet(QStringLiteral("background: transparent;"));
        auto *metaLayout = new QHBoxLayout(metaWidget);
        metaLayout->setContentsMargins(0, 0, 0, 0);
        metaLayout->setSpacing(4);
        infoName_ = new QLabel(metaWidget);
        infoName_->setStyleSheet(QStringLiteral("background: transparent; color: #efeff1; font-size: 12px; font-weight: 600;"));
        infoSeparator_ = new QLabel(QStringLiteral("•"), metaWidget);
        infoSeparator_->setStyleSheet(QStringLiteral("background: transparent; color: #adadb8; font-size: 12px;"));
        infoCategory_ = new QLabel(metaWidget);
        infoCategory_->setStyleSheet(QStringLiteral("background: transparent; color: #9147ff; font-size: 12px; font-weight: 600;"));
        metaLayout->addWidget(infoName_);
        metaLayout->addWidget(infoSeparator_);
        metaLayout->addWidget(infoCategory_);
        metaLayout->addStretch();
        infoTextLayout->addWidget(metaWidget);
        infoLayout->addWidget(infoText, 1);
        infoBar_->hide();
        mainLayout->addWidget(infoBar_);
        controlBar_ = new QWidget(mainArea_);
        controlBar_->setObjectName(QStringLiteral("controlsBar"));
        controlBar_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        auto *controlsLayout = new QHBoxLayout(controlBar_);
        controlsLayout->setContentsMargins(16, 6, 16, 6);
        controlsLayout->setSpacing(10);
        playButton_ = new QPushButton(controlBar_);
        playButton_->setObjectName(QStringLiteral("controlBtn"));
        playButton_->setFixedSize(38, 38);
        playButton_->setCursor(Qt::PointingHandCursor);
        playButton_->setFocusPolicy(Qt::NoFocus);
        playButton_->setIcon(makeIcon(SVG_PLAY, 20));
        playButton_->setIconSize(QSize(20, 20));
        connect(playButton_, &QPushButton::clicked, this, [this] { togglePlay(); });
        controlsLayout->addWidget(playButton_);
        volumeButton_ = new QPushButton(controlBar_);
        volumeButton_->setObjectName(QStringLiteral("controlBtn"));
        volumeButton_->setFixedSize(32, 32);
        volumeButton_->setCursor(Qt::PointingHandCursor);
        volumeButton_->setFocusPolicy(Qt::NoFocus);
        volumeButton_->setIcon(makeIcon(SVG_VOLUME, 18));
        volumeButton_->setIconSize(QSize(18, 18));
        connect(volumeButton_, &QPushButton::clicked, this, [this] { toggleMute(); });
        controlsLayout->addWidget(volumeButton_);
        volumeSlider_ = new QSlider(Qt::Horizontal, controlBar_);
        volumeSlider_->setRange(0, 100);
        volumeSlider_->setValue(80);
        volumeSlider_->setFixedWidth(120);
        volumeSlider_->setFocusPolicy(Qt::NoFocus);
        connect(volumeSlider_, &QSlider::valueChanged, this, [this](int value) { setVolume(value); });
        controlsLayout->addWidget(volumeSlider_);
        controlsLayout->addStretch(1);
        chatButton_ = new QPushButton(controlBar_);
        chatButton_->setObjectName(QStringLiteral("controlBtn"));
        chatButton_->setFixedSize(38, 38);
        chatButton_->setCursor(Qt::PointingHandCursor);
        chatButton_->setFocusPolicy(Qt::NoFocus);
        chatButton_->setCheckable(true);
        chatButton_->setEnabled(false);
        chatButton_->setIcon(makeIcon(SVG_CHAT, 18));
        chatButton_->setIconSize(QSize(18, 18));
        connect(chatButton_, &QPushButton::clicked, this, [this] { toggleChatPanel(); });
        controlsLayout->addWidget(chatButton_);
        fullscreenButton_ = new QPushButton(controlBar_);
        fullscreenButton_->setObjectName(QStringLiteral("controlBtn"));
        fullscreenButton_->setFixedSize(38, 38);
        fullscreenButton_->setCursor(Qt::PointingHandCursor);
        fullscreenButton_->setFocusPolicy(Qt::NoFocus);
        fullscreenButton_->setIcon(makeIcon(SVG_FULLSCREEN, 18));
        fullscreenButton_->setIconSize(QSize(18, 18));
        connect(fullscreenButton_, &QPushButton::clicked, this, [this] { toggleFullscreen(); });
        controlsLayout->addWidget(fullscreenButton_);
        mainLayout->addWidget(controlBar_);
        chatPanel_ = new QWidget(body);
        chatPanel_->setObjectName(QStringLiteral("chatPanel"));
        chatPanel_->setFixedWidth(340);
        chatPanel_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
        chatPanel_->setStyleSheet(QStringLiteral("#chatPanel { background-color: #0E0E10; border-left: 1px solid #252529; }"));
        auto *chatLayout = new QVBoxLayout(chatPanel_);
        chatLayout->setContentsMargins(0, 0, 0, 0);
        chatLayout->setSpacing(0);
        auto *chatHeader = new QWidget(chatPanel_);
        chatHeader->setFixedHeight(44);
        chatHeader->setStyleSheet(QStringLiteral("background-color: #18181b; border-bottom: 1px solid #252529;"));
        auto *chatHeaderLayout = new QHBoxLayout(chatHeader);
        chatHeaderLayout->setContentsMargins(14, 0, 12, 0);
        auto *chatTitle = new QLabel(QStringLiteral("ЧАТ"), chatHeader);
        chatTitle->setStyleSheet(QStringLiteral("background: transparent; color: #adadb8; font-size: 11px; font-weight: 700; letter-spacing: 1px;"));
        chatHeaderLayout->addWidget(chatTitle);
        chatHeaderLayout->addStretch();
        chatLayout->addWidget(chatHeader);
        chatView_ = new QWebEngineView(chatPanel_);
        chatView_->setPage(new QWebEnginePage(webProfile_, chatView_));
        chatView_->page()->setBackgroundColor(QColor(14, 14, 16));
        chatView_->page()->settings()->setAttribute(QWebEngineSettings::JavascriptEnabled, true);
        chatView_->page()->settings()->setAttribute(QWebEngineSettings::LocalStorageEnabled, true);
        chatView_->setContextMenuPolicy(Qt::NoContextMenu);
        chatLayout->addWidget(chatView_, 1);
        chatPanel_->hide();
        bodyLayout->addWidget(mainArea_, 1);
        bodyLayout->addWidget(chatPanel_);
        contentLayout->addWidget(body, 1);
        root->addWidget(contentRoot_);
        setCentralWidget(central);
        accountsOverlay_ = new AccountsOverlay(
            webProfile_,
            central,
            [this](const QString &platform) { clearWebSession(platform); },
            [this] { if (chatPanelVisible_ && !currentUrl_.isEmpty() && chatView_) loadActiveChat(); }
        );
        accountsOverlay_->setGeometry(central->rect());
        accountsOverlay_->hide();
        connect(accountsOverlay_, &AccountsOverlay::closeRequested, this, [this] { closeAccountsDialog(); });
    }

    QVector<ChannelEntry> loadChannels() const {
        QFile file(configPath_);
        if (file.open(QIODevice::ReadOnly)) {
            const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
            if (document.isArray() && !document.array().isEmpty()) {
                QVector<ChannelEntry> result;
                for (const QJsonValue &value : document.array()) {
                    if (!value.isObject()) continue;
                    const QJsonObject object = value.toObject();
                    ChannelEntry entry;
                    entry.url = object.value(QStringLiteral("url")).toString();
                    entry.name = parseChannelName(entry.url);
                    if (entry.name.isEmpty()) entry.name = object.value(QStringLiteral("name")).toString(entry.url);
                    entry.quality = object.value(QStringLiteral("quality")).toString(QStringLiteral("best"));
                    result.push_back(entry);
                }
                if (!result.isEmpty()) return result;
            }
        }
        return {{QStringLiteral("dunduk"), QStringLiteral("https://www.twitch.tv/dunduk"), QStringLiteral("best")}};
    }

    void saveChannels() const {
        QJsonArray array;
        for (const ChannelEntry &entry : channels_) {
            QJsonObject object;
            object.insert(QStringLiteral("name"), entry.name);
            object.insert(QStringLiteral("url"), entry.url);
            object.insert(QStringLiteral("quality"), entry.quality);
            array.append(object);
        }
        QFile file(configPath_);
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) file.write(QJsonDocument(array).toJson(QJsonDocument::Indented));
    }

    void populateChannels() {
        while (channelLayout_->count() > 1) {
            QLayoutItem *item = channelLayout_->takeAt(0);
            if (item->widget()) item->widget()->deleteLater();
            delete item;
        }
        channelCards_.clear();
        for (const ChannelEntry &entry : channels_) {
            auto *card = new ChannelCard(entry, channelContainer_);
            connect(card, &ChannelCard::playRequested, this, [this](const QString &url) { startStream(url); });
            connect(card, &ChannelCard::deleteRequested, this, [this](const QString &url) { deleteChannel(url); });
            connect(card, &ChannelCard::qualityChanged, this, [this](const QString &url, const QString &quality) { onChannelQuality(url, quality); });
            if (currentUrl_ == entry.url) card->setActive(true);
            if (metadata_.contains(entry.url)) card->applyMetadata(metadata_.value(entry.url));
            if (sidebarCollapsed_) card->setCompact(true);
            channelLayout_->insertWidget(channelLayout_->count() - 1, card);
            channelCards_.insert(entry.url, card);
        }
    }

    void deleteChannel(const QString &url) {
        channels_.erase(std::remove_if(channels_.begin(), channels_.end(), [&url](const ChannelEntry &entry) { return entry.url == url; }), channels_.end());
        saveChannels();
        metadata_.remove(url);
        metadataInflight_.remove(url);
        if (currentUrl_ == url) {
            currentUrl_.clear();
            clearChatPanel();
            const int session = ++sessionId_;
            sessionToken_->store(session, std::memory_order_release);
            playbackStarted_ = false;
            loading_ = false;
            paused_ = false;
            hideBadge();
            killCurrentResolver();
            requestPlayerStop(session);
            infoBar_->hide();
            overlay_->setState(QStringLiteral("idle"), QStringLiteral("Выберите канал для просмотра"));
            updateOverlayGeometry();
            overlay_->show();
            overlay_->raise();
            setLoading(false);
            animateControls(false);
        }
        populateChannels();
    }

    void onChannelQuality(const QString &url, const QString &quality) {
        for (ChannelEntry &entry : channels_) {
            if (entry.url == url) { entry.quality = quality; break; }
        }
        saveChannels();
        if (currentUrl_ == url) startStream(url);
    }

    QString qualityForUrl(const QString &url) const {
        for (const ChannelEntry &entry : channels_) if (entry.url == url) return entry.quality;
        return QStringLiteral("best");
    }

    void refreshAllChannelStatuses() {
        if (closing_) return;
        for (const ChannelEntry &entry : channels_) requestMetadata(entry.url);
    }

    void addChannelFromUrl(QString raw) {
        raw = raw.trimmed();
        if (raw.isEmpty()) return;
        if (!raw.startsWith(QStringLiteral("http"), Qt::CaseInsensitive)) raw.prepend(QStringLiteral("https://"));
        while (raw.endsWith('/')) raw.chop(1);
        const QString name = parseChannelName(raw).isEmpty() ? raw : parseChannelName(raw);
        for (const ChannelEntry &entry : channels_) if (entry.url.compare(raw, Qt::CaseInsensitive) == 0) return;
        channels_.push_back({name, raw, QStringLiteral("best")});
        saveChannels();
        populateChannels();
        requestMetadata(raw);
    }

    void toggleSidebar() {
        sidebarCollapsed_ = !sidebarCollapsed_;
        sidebarToggleButton_->setIcon(makeIcon(sidebarCollapsed_ ? SVG_CHEVRON_RIGHT : SVG_CHEVRON_LEFT, 16));
        for (ChannelCard *card : channelCards_) card->setCompact(sidebarCollapsed_);
        sidebarTitle_->hide();
        sidebarToggleButton_->hide();
        while (sidebarHeaderLayout_->count()) delete sidebarHeaderLayout_->takeAt(0);
        if (sidebarCollapsed_) {
            sidebarHeaderLayout_->setContentsMargins(0, 12, 0, 6);
            sidebarHeaderLayout_->addStretch();
            sidebarHeaderLayout_->addWidget(sidebarToggleButton_, 0, Qt::AlignCenter);
            sidebarHeaderLayout_->addStretch();
        } else {
            sidebarHeaderLayout_->setContentsMargins(16, 12, 8, 6);
            sidebarHeaderLayout_->addWidget(sidebarTitle_);
            sidebarHeaderLayout_->addStretch();
            sidebarHeaderLayout_->addWidget(sidebarToggleButton_);
            sidebarTitle_->show();
        }
        sidebarToggleButton_->show();
        sidebarAnimation_->stop();
        sidebarAnimation_->setStartValue(sidebar_->width());
        sidebarAnimation_->setEndValue(sidebarCollapsed_ ? 64 : 280);
        sidebarAnimation_->start();
    }

    void applySidebarWidth(const QVariant &value) {
        const int width = value.toInt();
        sidebar_->setMinimumWidth(width);
        sidebar_->setMaximumWidth(width);
    }

    void captureModalBackdrop() {
        if (!modal_) return;
        const QRect windowRect = frameGeometry();
        if (!windowRect.isValid() || windowRect.isEmpty()) return;
        QScreen *screen = QGuiApplication::screenAt(windowRect.center());
        if (!screen) screen = QGuiApplication::primaryScreen();
        if (!screen) return;
        const QRect screenRect = screen->geometry();
        const QRect captureRect = windowRect.intersected(screenRect);
        if (captureRect.isEmpty()) return;
        const QRect localRect = captureRect.translated(-screenRect.topLeft());
        const QPixmap captured = screen->grabWindow(0, localRect.x(), localRect.y(), localRect.width(), localRect.height());
        if (captured.isNull()) {
            modal_->clearBackdrop();
            return;
        }
        QPixmap background(windowRect.size());
        background.fill(QColor(14, 14, 16));
        QPainter painter(&background);
        painter.drawPixmap(captureRect.topLeft() - windowRect.topLeft(), captured);
        painter.end();
        modal_->setBackdrop(background);
    }

    void syncModalGeometry() {
        if (modal_ && modal_->isVisible()) modal_->setGeometry(frameGeometry());
    }

    void openAddModal() {
        if (modalOpen_) return;
        modalOpen_ = true;
        hideBadge();
        if (overlay_->isVisible()) overlay_->hide();
        modal_->setGeometry(frameGeometry());
        captureModalBackdrop();
        modal_->openModal();
    }

    void closeAddModal() {
        if (!modalOpen_ && !modal_->isVisible()) return;
        modal_->hide();
        modal_->clearBackdrop();
        modalOpen_ = false;
        if (!currentUrl_.isEmpty()) {
            QTimer::singleShot(0, this, [this] { updateOverlayGeometry(); });
            if (paused_) QTimer::singleShot(50, this, [this] { showPauseBadge(); });
        }
    }

    void initializeWebProfile() {
        const QString webData = QDir(appDirectory()).filePath(QStringLiteral("webdata"));
        const QString storagePath = QDir(webData).filePath(QStringLiteral("storage"));
        const QString cachePath = QDir(webData).filePath(QStringLiteral("cache"));
        QDir().mkpath(storagePath);
        QDir().mkpath(cachePath);
        webProfile_ = new QWebEngineProfile(QStringLiteral("StreamlinkMultistream"), QCoreApplication::instance());
        webProfile_->setHttpUserAgent(QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36"));
        webProfile_->setHttpAcceptLanguage(QStringLiteral("ru-RU,ru;q=0.9,en-US;q=0.8,en;q=0.7"));
        QWebEngineScript webdriverScript;
        webdriverScript.setName(QStringLiteral("streamlink-webdriver-mask"));
        webdriverScript.setInjectionPoint(QWebEngineScript::DocumentCreation);
        webdriverScript.setWorldId(QWebEngineScript::MainWorld);
        webdriverScript.setRunsOnSubFrames(true);
        webdriverScript.setSourceCode(QStringLiteral("(function(){try{Object.defineProperty(Navigator.prototype,'webdriver',{get:()=>undefined,configurable:true});Object.defineProperty(navigator,'webdriver',{get:()=>undefined,configurable:true});}catch(e){}})();"));
        webProfile_->scripts()->insert(webdriverScript);
        webProfile_->setPersistentStoragePath(storagePath);
        webProfile_->setCachePath(cachePath);
        webProfile_->setPersistentCookiesPolicy(QWebEngineProfile::ForcePersistentCookies);
        webProfile_->setHttpCacheType(QWebEngineProfile::DiskHttpCache);
        webProfile_->setHttpCacheMaximumSize(128 * 1024 * 1024);
        auto *cookieStore = webProfile_->cookieStore();
        connect(cookieStore, &QWebEngineCookieStore::cookieAdded, this, [this](const QNetworkCookie &cookie) {
            webCookies_.insert(webCookieKey(cookie), cookie);
        });
        connect(cookieStore, &QWebEngineCookieStore::cookieRemoved, this, [this](const QNetworkCookie &cookie) {
            webCookies_.remove(webCookieKey(cookie));
        });
        cookieStore->loadAllCookies();
    }

    static QString webCookieKey(const QNetworkCookie &cookie) {
        return cookie.domain() + QLatin1Char('|') +
               cookie.path() + QLatin1Char('|') +
               QString::fromLatin1(cookie.name());
    }

    void clearWebSession(const QString &platform) {
        if (!webProfile_) return;
        const QString host = platform == QStringLiteral("kick") ? QStringLiteral("kick.com") : QStringLiteral("twitch.tv");
        QList<QNetworkCookie> matchingCookies;
        for (const QNetworkCookie &cookie : webCookies_) {
            QString domain = cookie.domain().trimmed().toLower();
            while (domain.startsWith(QLatin1Char('.'))) domain.remove(0, 1);
            if (domain == host || domain.endsWith(QStringLiteral(".") + host)) matchingCookies.append(cookie);
        }
        auto *store = webProfile_->cookieStore();
        for (const QNetworkCookie &cookie : matchingCookies) store->deleteCookie(cookie);
        if (chatView_ && !currentUrl_.isEmpty()) {
            const bool samePlatform = platform == QStringLiteral("kick")
                ? currentUrl_.contains(QStringLiteral("kick.com"), Qt::CaseInsensitive)
                : currentUrl_.contains(QStringLiteral("twitch.tv"), Qt::CaseInsensitive);
            if (samePlatform) chatView_->page()->runJavaScript(QStringLiteral("try { localStorage.clear(); sessionStorage.clear(); } catch (e) {}"));
        }
        writeVlcLog(QStringLiteral("Cleared %1 stored cookies for %2.").arg(matchingCookies.size()).arg(platform));
    }

    void showAccountsDialog() {
        if (closing_ || !webProfile_ || !accountsOverlay_ || !contentRoot_ || accountsOverlay_->isVisible()) return;
        hideBadge();
        if (overlay_ && overlay_->isVisible()) overlay_->hide();
        if (centralWidget()) accountsOverlay_->setGeometry(centralWidget()->rect());
        accountsBlurEffect_ = new QGraphicsBlurEffect(contentRoot_);
        accountsBlurEffect_->setBlurRadius(12.0);
        contentRoot_->setGraphicsEffect(accountsBlurEffect_);
        accountsBlurEffect_->setEnabled(true);
        accountsOverlay_->show();
        accountsOverlay_->raise();
        accountsOverlay_->raiseCard();
        accountsOverlay_->setFocus(Qt::OtherFocusReason);
    }

    void closeAccountsDialog() {
        if (!accountsOverlay_) return;
        const bool wasVisible = accountsOverlay_->isVisible();
        accountsOverlay_->hide();
        if (accountsBlurEffect_) {
            accountsBlurEffect_->setEnabled(false);
            if (contentRoot_) contentRoot_->setGraphicsEffect(nullptr);
            accountsBlurEffect_ = nullptr;
        }
        if (!wasVisible) return;
        QTimer::singleShot(0, this, [this] { updateOverlayGeometry(); });
        if (chatPanelVisible_ && !currentUrl_.isEmpty() && chatView_) {
            QTimer::singleShot(0, this, [this] { loadActiveChat(); });
        }
        activateWindow();
    }

    QString activeChatUrl() const {
        const QString channel = parseChannelName(currentUrl_);
        if (channel.isEmpty()) return {};
        const QString encoded = QString::fromLatin1(QUrl::toPercentEncoding(channel));
        if (currentUrl_.contains(QStringLiteral("kick.com"), Qt::CaseInsensitive)) {
            return QStringLiteral("https://kick.com/popout/%1/chat").arg(encoded);
        }
        return QStringLiteral("https://www.twitch.tv/popout/%1/chat?darkpopout").arg(encoded);
    }

    void loadActiveChat() {
        if (!chatPanelVisible_ || currentUrl_.isEmpty() || !chatView_) return;
        const QUrl target(activeChatUrl());
        if (!target.isValid() || target.isEmpty()) return;
        chatView_->setUrl(target);
    }

    void updateChatForActiveChannel() {
        if (currentUrl_.isEmpty()) {
            clearChatPanel();
            return;
        }
        chatButton_->setEnabled(true);
        if (chatPanelVisible_) loadActiveChat();
    }

    void toggleChatPanel() {
        if (currentUrl_.isEmpty()) {
            clearChatPanel();
            return;
        }
        chatPanelVisible_ = !chatPanelVisible_;
        chatPanel_->setVisible(chatPanelVisible_);
        chatButton_->setChecked(chatPanelVisible_);
        if (chatPanelVisible_) loadActiveChat();
        rebindVideoSurface();
    }

    void clearChatPanel() {
        chatPanelVisible_ = false;
        if (chatPanel_) chatPanel_->hide();
        if (chatButton_) {
            chatButton_->setChecked(false);
            chatButton_->setEnabled(false);
        }
        if (chatView_) chatView_->setUrl(QUrl(QStringLiteral("about:blank")));
    }

    void setLoading(bool loading) {
        const bool enabled = !loading && playbackStarted_ && !closing_;
        playButton_->setEnabled(enabled);
        volumeButton_->setEnabled(enabled);
        volumeSlider_->setEnabled(enabled);
        fullscreenButton_->setEnabled(enabled);
    }

    void updateInfoBar() {
        if (currentUrl_.isEmpty()) { infoBar_->hide(); return; }
        const ChannelMeta meta = metadata_.value(currentUrl_);
        const QString name = !parseChannelName(currentUrl_).isEmpty() ? parseChannelName(currentUrl_) : (!meta.name.isEmpty() ? meta.name : currentUrl_);
        QString title = meta.title;
        const QString category = meta.isLive ? meta.category : QString();
        if (!meta.isLive) title = QStringLiteral("Оффлайн");
        else if (title.isEmpty()) title = QStringLiteral("Прямой эфир");
        const QString ring = meta.isLive ? QStringLiteral("#22C55E") : QStringLiteral("transparent");
        infoAvatar_->setStyleSheet(QStringLiteral("background-color: #2a2a2e; border: 2px solid %1; border-radius: 18px; color: #efeff1; font-size: 14px; font-weight: 700;").arg(ring));
        if (!meta.avatar36.isNull()) {
            const QPixmap display = meta.isLive ? meta.avatar36 : grayscalePixmap(meta.avatar36);
            infoAvatar_->setPixmap(display.scaled(32, 32, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            infoAvatar_->setText({});
        } else {
            infoAvatar_->setPixmap({});
            infoAvatar_->setText(name.trimmed().left(1).toUpper().isEmpty() ? QStringLiteral("?") : name.trimmed().left(1).toUpper());
        }
        infoTitle_->setFullText(title);
        infoName_->setText(name);
        if (!category.isEmpty()) {
            infoSeparator_->show();
            infoCategory_->setText(category);
            infoCategory_->show();
        } else {
            infoSeparator_->hide();
            infoCategory_->hide();
        }
    }

    void requestBytes(const QString &url, std::function<void(QByteArray)> callback) {
        QNetworkRequest request{QUrl(url)};
        request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36"));
        request.setRawHeader("Accept", "*/*");
        if (url.contains(QStringLiteral("files.kick.com"), Qt::CaseInsensitive)) {
            request.setRawHeader("Referer", "https://kick.com/");
            request.setRawHeader("Origin", "https://kick.com");
        }
        request.setTransferTimeout(10000);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        QNetworkReply *reply = network_->get(request);
        connect(reply, &QNetworkReply::finished, this, [reply, callback = std::move(callback)]() mutable {
            QByteArray bytes;
            if (reply->error() == QNetworkReply::NoError) bytes = reply->readAll();
            reply->deleteLater();
            callback(bytes);
        });
    }

    void requestText(const QString &url, std::function<void(QString)> callback) {
        requestBytes(url, [callback = std::move(callback)](const QByteArray &bytes) mutable {
            callback(QString::fromUtf8(bytes).trimmed());
        });
    }

    QString avatarCacheImagePath(const QString &url) const {
        const QByteArray hash = QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha256).toHex();
        return QDir(appDirectory()).filePath(QStringLiteral("avatars/%1.img").arg(QString::fromLatin1(hash)));
    }

    QString avatarCacheInfoPath(const QString &url) const {
        const QByteArray hash = QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha256).toHex();
        return QDir(appDirectory()).filePath(QStringLiteral("avatars/%1.json").arg(QString::fromLatin1(hash)));
    }

    void loadCachedAvatar(const QString &url, ChannelMeta &meta) const {
        QFile infoFile(avatarCacheInfoPath(url));
        if (infoFile.open(QIODevice::ReadOnly)) {
            const QJsonObject info = QJsonDocument::fromJson(infoFile.readAll()).object();
            meta.avatarUrl = info.value(QStringLiteral("avatar_url")).toString();
            meta.cachedAvatarUrl = meta.avatarUrl;
        }
        QFile imageFile(avatarCacheImagePath(url));
        if (!imageFile.open(QIODevice::ReadOnly)) return;
        const QByteArray bytes = imageFile.readAll();
        if (bytes.isEmpty()) return;
        meta.avatar32 = circularPixmap(bytes, 32);
        meta.avatar36 = circularPixmap(bytes, 36);
        const qint64 age = QFileInfo(avatarCacheImagePath(url)).lastModified().secsTo(QDateTime::currentDateTime());
        meta.avatarCacheFresh = age >= 0 && age < 21600 && !meta.avatar32.isNull();
    }

    void saveAvatarCache(const QString &url, const ChannelMeta &meta, const QByteArray &bytes) const {
        if (url.isEmpty() || bytes.isEmpty()) return;
        const QString directory = QDir(appDirectory()).filePath(QStringLiteral("avatars"));
        if (!QDir().mkpath(directory)) return;
        QSaveFile imageFile(avatarCacheImagePath(url));
        if (!imageFile.open(QIODevice::WriteOnly)) return;
        if (imageFile.write(bytes) != bytes.size() || !imageFile.commit()) return;
        QJsonObject info;
        info.insert(QStringLiteral("avatar_url"), meta.avatarUrl);
        info.insert(QStringLiteral("updated_at"), QDateTime::currentSecsSinceEpoch());
        QSaveFile infoFile(avatarCacheInfoPath(url));
        if (infoFile.open(QIODevice::WriteOnly)) {
            infoFile.write(QJsonDocument(info).toJson(QJsonDocument::Compact));
            infoFile.commit();
        }
    }

    void finishMetadata(const QString &url, ChannelMeta meta) {
        if (!meta.isLive) {
            meta.title.clear();
            meta.category.clear();
        }
        auto complete = [this, url, meta](const QByteArray &bytes) mutable {
            if (closing_) return;
            if (!bytes.isEmpty()) {
                saveAvatarCache(url, meta, bytes);
                meta.avatar32 = circularPixmap(bytes, 32);
                meta.avatar36 = circularPixmap(bytes, 36);
                meta.cachedAvatarUrl = meta.avatarUrl;
                meta.avatarCacheFresh = true;
            }
            metadata_.insert(url, meta);
            metadataInflight_.remove(url);
            if (channelCards_.contains(url)) channelCards_.value(url)->applyMetadata(meta);
            if (currentUrl_ == url) updateInfoBar();
        };
        const bool useCachedImage = meta.avatarCacheFresh && !meta.avatar32.isNull() && meta.avatarUrl == meta.cachedAvatarUrl;
        if (!meta.avatarUrl.isEmpty() && !useCachedImage) requestBytes(meta.avatarUrl, complete);
        else complete({});
    }

    void fetchTwitchFallback(const QString &url, ChannelMeta meta, int step) {
        if (closing_) return;
        if (step == 0 && meta.avatarUrl.isEmpty()) {
            requestText(QStringLiteral("https://decapi.me/twitch/avatar/%1").arg(meta.name), [this, url, meta](const QString &value) mutable {
                if (value.startsWith(QStringLiteral("http"))) meta.avatarUrl = value;
                fetchTwitchFallback(url, meta, 1);
            });
            return;
        }
        if (step <= 1 && meta.title.isEmpty()) {
            requestText(QStringLiteral("https://decapi.me/twitch/title/%1").arg(meta.name), [this, url, meta](const QString &value) mutable {
                if (!value.isEmpty() && !value.contains(QStringLiteral("not"), Qt::CaseInsensitive)) {
                    meta.title = value;
                    meta.isLive = true;
                }
                fetchTwitchFallback(url, meta, 2);
            });
            return;
        }
        if (step <= 2 && meta.category.isEmpty()) {
            requestText(QStringLiteral("https://decapi.me/twitch/game/%1").arg(meta.name), [this, url, meta](const QString &value) mutable {
                if (meta.isLive && !value.isEmpty() && !value.contains(QStringLiteral("not"), Qt::CaseInsensitive)) {
                    meta.category = value;
                }
                finishMetadata(url, meta);
            });
            return;
        }
        finishMetadata(url, meta);
    }

    void requestMetadata(const QString &url) {
        if (url.isEmpty() || closing_ || metadataInflight_.contains(url)) return;
        metadataInflight_.insert(url);
        ChannelMeta meta = metadata_.value(url);
        meta.name = parseChannelName(url);
        loadCachedAvatar(url, meta);
        if (!meta.avatar32.isNull()) {
            metadata_.insert(url, meta);
            if (channelCards_.contains(url)) channelCards_.value(url)->applyMetadata(meta);
            if (currentUrl_ == url) updateInfoBar();
        }
        if (url.contains(QStringLiteral("twitch.tv"), Qt::CaseInsensitive)) {
            QJsonObject payload;
            const QString query = QStringLiteral("query { user(login: \"%1\") { profileImageURL(width: 70) stream { title game { name } } } }").arg(meta.name);
            payload.insert(QStringLiteral("query"), query);
            QNetworkRequest request(QUrl(QStringLiteral("https://gql.twitch.tv/gql")));
            request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
            request.setRawHeader("Client-Id", "kimne78kx3ncx6brgo4mv6wki5h1ko");
            request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36"));
            request.setTransferTimeout(6000);
            auto *reply = network_->post(request, QJsonDocument(payload).toJson(QJsonDocument::Compact));
            connect(reply, &QNetworkReply::finished, this, [this, reply, url, meta]() mutable {
                if (closing_) { reply->deleteLater(); return; }
                if (reply->error() == QNetworkReply::NoError) {
                    const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
                    const QJsonObject data = root.value(QStringLiteral("data")).toObject();
                    if (data.contains(QStringLiteral("user"))) {
                        const QJsonObject user = data.value(QStringLiteral("user")).toObject();
                        const QString avatarUrl = user.value(QStringLiteral("profileImageURL")).toString();
                        if (!avatarUrl.isEmpty()) meta.avatarUrl = avatarUrl;
                        const QJsonObject stream = user.value(QStringLiteral("stream")).toObject();
                        meta.statusKnown = true;
                        meta.isLive = !stream.isEmpty();
                        meta.title = meta.isLive ? stream.value(QStringLiteral("title")).toString() : QString();
                        meta.category = meta.isLive ? stream.value(QStringLiteral("game")).toObject().value(QStringLiteral("name")).toString() : QString();
                    }
                }
                reply->deleteLater();
                if (meta.statusKnown) finishMetadata(url, meta);
                else fetchTwitchFallback(url, meta, 0);
            });
        } else if (url.contains(QStringLiteral("kick.com"), Qt::CaseInsensitive)) {
            fetchKick(url, meta, false);
        } else {
            finishMetadata(url, meta);
        }
    }

    void fetchKickOpenGraph(const QString &url, ChannelMeta meta) {
        const QUrl pageUrl(QStringLiteral("https://kick.com/%1").arg(meta.name));
        QNetworkRequest request(pageUrl);
        request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36"));
        request.setRawHeader("Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,image/avif,image/webp,*/*;q=0.8");
        request.setTransferTimeout(10000);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        auto *reply = network_->get(request);
        connect(reply, &QNetworkReply::finished, this, [this, reply, url, meta]() mutable {
            if (closing_) { reply->deleteLater(); return; }
            const QString html = QString::fromUtf8(reply->readAll());
            reply->deleteLater();
            if (meta.avatarUrl.isEmpty()) {
                const QRegularExpression ogImage(
                    QStringLiteral("<meta\\b(?=[^>]*(?:property|name)\\s*=\\s*[\"']og:image[\"'])(?=[^>]*content\\s*=\\s*[\"']([^\"']+)[\"'])[^>]*>"),
                    QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption
                );
                const QRegularExpressionMatch match = ogImage.match(html);
                if (match.hasMatch()) meta.avatarUrl = match.captured(1).trimmed().replace(QStringLiteral("&amp;"), QStringLiteral("&"));
            }
            finishMetadata(url, meta);
        });
    }

    void fetchKick(const QString &url, ChannelMeta meta, bool fallback) {
        const QString endpoint = QStringLiteral("https://kick.com/api/v%1/channels/%2").arg(fallback ? 1 : 2).arg(meta.name);
        QNetworkRequest request{QUrl(endpoint)};
        request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36"));
        request.setRawHeader("Accept", "application/json, text/plain, */*");
        request.setRawHeader("Origin", "https://kick.com");
        request.setRawHeader("Referer", QUrl(QStringLiteral("https://kick.com/%1").arg(meta.name)).toEncoded());
        request.setTransferTimeout(10000);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        auto *reply = network_->get(request);
        connect(reply, &QNetworkReply::finished, this, [this, reply, url, meta, fallback]() mutable {
            if (closing_) { reply->deleteLater(); return; }
            if (reply->error() != QNetworkReply::NoError) {
                reply->deleteLater();
                if (!fallback) fetchKick(url, meta, true);
                else fetchKickOpenGraph(url, meta);
                return;
            }
            const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
            reply->deleteLater();
            QJsonObject user = root.value(QStringLiteral("user")).toObject();
            if (user.isEmpty()) user = root.value(QStringLiteral("channel")).toObject().value(QStringLiteral("user")).toObject();
            QString avatarUrl = user.value(QStringLiteral("profile_pic")).toString();
            if (avatarUrl.isEmpty()) avatarUrl = user.value(QStringLiteral("profilepic")).toString();
            if (avatarUrl.isEmpty()) avatarUrl = user.value(QStringLiteral("profile_pic_url")).toString();
            if (avatarUrl.isEmpty()) avatarUrl = root.value(QStringLiteral("profile_pic")).toString();
            if (avatarUrl.isEmpty()) avatarUrl = root.value(QStringLiteral("profile_pic_url")).toString();
            if (!avatarUrl.isEmpty()) meta.avatarUrl = avatarUrl;
            const QJsonObject live = root.value(QStringLiteral("livestream")).toObject();
            if (root.contains(QStringLiteral("livestream")) || root.contains(QStringLiteral("user"))) {
                meta.statusKnown = true;
                meta.isLive = !live.isEmpty();
                meta.title = meta.isLive ? live.value(QStringLiteral("session_title")).toString() : QString();
                meta.category.clear();
                if (meta.isLive) {
                    const QJsonArray categories = live.value(QStringLiteral("categories")).toArray();
                    if (!categories.isEmpty()) meta.category = categories.first().toObject().value(QStringLiteral("name")).toString();
                }
            }
            if (meta.avatarUrl.isEmpty() && !fallback) {
                fetchKick(url, meta, true);
                return;
            }
            if (meta.avatarUrl.isEmpty()) {
                fetchKickOpenGraph(url, meta);
                return;
            }
            finishMetadata(url, meta);
        });
    }

    void startStream(const QString &url) {
        if (closing_ || url.isEmpty()) return;
        if (modalOpen_) closeAddModal();
        ++sessionId_;
        const int session = sessionId_;
        sessionToken_->store(session, std::memory_order_release);
        currentUrl_ = url;
        updateChatForActiveChannel();
        currentQuality_ = qualityForUrl(url);
        playbackStarted_ = false;
        loading_ = true;
        paused_ = false;
        hideBadge();
        killCurrentResolver();
        if (playbackTimer_) {
            playbackTimer_->stop();
            playbackTimer_->deleteLater();
            playbackTimer_ = nullptr;
        }
        requestMetadata(url);
        for (auto it = channelCards_.begin(); it != channelCards_.end(); ++it) it.value()->setActive(it.key() == url);
        updateInfoBar();
        infoBar_->show();
        overlay_->setState(QStringLiteral("loading"));
        updateOverlayGeometry();
        overlay_->show();
        overlay_->raise();
        animateControls(false);
        setLoading(true);
        requestPlayerStop(session);
        if (session != sessionId_ || closing_) return;
        QString executable = findStreamlinkExecutable();
        if (executable.isEmpty()) {
            onStreamError(QStringLiteral("streamlink не найден. Положите Streamlink в tools/streamlink или добавьте его в PATH."), session);
            return;
        }
        if (resolverTimer_) { resolverTimer_->stop(); resolverTimer_->deleteLater(); resolverTimer_ = nullptr; }
        resolver_ = new QProcess(this);
        QPointer<QProcess> processGuard(resolver_);
        resolver_->setProgram(executable);
        resolver_->setArguments({QStringLiteral("--stream-url"), url, streamlinkQuality(currentQuality_)});
        resolver_->setProcessChannelMode(QProcess::SeparateChannels);
        writeVlcLog(QStringLiteral("Streamlink starting: %1 | channel=%2 | quality=%3")
            .arg(executable, url, currentQuality_));
        resolverTimer_ = new QTimer(this);
        resolverTimer_->setSingleShot(true);
        connect(resolverTimer_, &QTimer::timeout, this, [this, session, processGuard] {
            if (session != sessionId_ || closing_ || !processGuard || resolver_ != processGuard) return;
            const QString partialError = QString::fromUtf8(processGuard->readAllStandardError()).trimmed();
            writeVlcLog(QStringLiteral("Streamlink resolution timed out after 30 seconds."));
            if (!partialError.isEmpty()) writeVlcLog(QStringLiteral("Streamlink stderr before timeout:\n%1").arg(partialError));
            killCurrentResolver();
            onStreamError(QStringLiteral("Таймаут Streamlink (30с)"), session);
        });
        connect(resolver_, &QProcess::finished, this, [this, session, processGuard](int exitCode, QProcess::ExitStatus exitStatus) {
            if (!processGuard) return;
            if (session != sessionId_ || closing_ || resolver_ != processGuard) {
                processGuard->deleteLater();
                return;
            }
            if (resolverTimer_) {
                resolverTimer_->stop();
                resolverTimer_->deleteLater();
                resolverTimer_ = nullptr;
            }
            const QString out = QString::fromUtf8(processGuard->readAllStandardOutput()).trimmed();
            const QString error = QString::fromUtf8(processGuard->readAllStandardError()).trimmed();
            const QString streamUrl = out.split(QRegularExpression(QStringLiteral("[\\r\n]+")), Qt::SkipEmptyParts).value(0).trimmed();
            const QString exitStatusText = exitStatus == QProcess::NormalExit ? QStringLiteral("normal") : QStringLiteral("crashed");
            writeVlcLog(QStringLiteral("Streamlink exited: code=%1, status=%2").arg(exitCode).arg(exitStatusText));
            if (!error.isEmpty()) writeVlcLog(QStringLiteral("Streamlink stderr:\n%1").arg(error));
            if (out.isEmpty()) writeVlcLog(QStringLiteral("Streamlink stdout is empty."));
            resolver_ = nullptr;
            processGuard->deleteLater();
            if (exitCode != 0 || exitStatus != QProcess::NormalExit) {
                QString message = error.isEmpty() ? out : error;
                message = message.split(QRegularExpression(QStringLiteral("[\\r\n]+")), Qt::SkipEmptyParts).value(0).trimmed();
                if (message.isEmpty()) message = exitStatus == QProcess::CrashExit
                    ? QStringLiteral("Streamlink аварийно завершился")
                    : QStringLiteral("Streamlink завершился с кодом %1").arg(exitCode);
                onStreamError(message, session);
                return;
            }
            if (streamUrl.isEmpty()) {
                onStreamError(QStringLiteral("Пустой ответ streamlink"), session);
                return;
            }
            onStreamResolved(streamUrl, session);
        });
        connect(resolver_, &QProcess::errorOccurred, this, [this, session, processGuard](QProcess::ProcessError error) {
            if (session != sessionId_ || closing_ || !processGuard || resolver_ != processGuard) return;
            if (error == QProcess::FailedToStart) {
                const QString details = processGuard->errorString();
                writeVlcLog(QStringLiteral("Streamlink failed to start: %1").arg(details));
                killCurrentResolver();
                onStreamError(QStringLiteral("Не удалось запустить Streamlink: %1").arg(details), session);
            }
        });
        resolverTimer_->start(30000);
        resolver_->start();
    }

    void killCurrentResolver() {
        if (resolverTimer_) {
            resolverTimer_->stop();
            resolverTimer_->deleteLater();
            resolverTimer_ = nullptr;
        }
        if (!resolver_) return;
        QProcess *process = resolver_;
        resolver_ = nullptr;
        disconnect(process, nullptr, this, nullptr);
        if (process->state() != QProcess::NotRunning) {
            connect(process, &QProcess::finished, process, &QObject::deleteLater);
            process->kill();
        } else {
            process->deleteLater();
        }
    }

    void onStreamResolved(const QString &streamUrl, int session) {
        if (session != sessionId_ || closing_) return;
        writeVlcLog(QStringLiteral("Streamlink resolved the stream; handing URL to VLC."));
        if (playbackTimer_) {
            playbackTimer_->stop();
            playbackTimer_->deleteLater();
            playbackTimer_ = nullptr;
        }
        playbackTimer_ = new QTimer(this);
        playbackTimer_->setSingleShot(true);
        connect(playbackTimer_, &QTimer::timeout, this, [this, session] {
            onStreamError(QStringLiteral("VLC не начал воспроизведение (таймаут 45с)"), session);
        });
        playbackTimer_->start(45000);
        requestPlayerOpen(streamUrl, session);
    }

    void onStreamError(const QString &message, int session) {
        if (session != sessionId_ || closing_ || (!loading_ && !playbackStarted_)) return;
        writeVlcLog(QStringLiteral("Stream/playback failed: %1").arg(message));
        if (playbackTimer_) {
            playbackTimer_->stop();
            playbackTimer_->deleteLater();
            playbackTimer_ = nullptr;
        }
        loading_ = false;
        playbackStarted_ = false;
        paused_ = false;
        killCurrentResolver();
        requestPlayerStop(session);
        hideBadge();
        infoBar_->hide();
        setLoading(false);
        controlBar_->hide();
        controlBar_->setMaximumHeight(0);
        const QString shortMessage = message.left(60);
        overlay_->setState(QStringLiteral("stopped"), QStringLiteral("Ошибка: ") + shortMessage);
        updateOverlayGeometry();
        overlay_->show();
        overlay_->raise();
    }

    void markPlaybackStarted() {
        if (closing_ || !loading_ || !sessionToken_ || sessionToken_->load(std::memory_order_acquire) != sessionId_) return;
        if (playbackTimer_) {
            playbackTimer_->stop();
            playbackTimer_->deleteLater();
            playbackTimer_ = nullptr;
        }
        writeVlcLog(QStringLiteral("VLC playback started."));
        playbackStarted_ = true;
        loading_ = false;
        setLoading(false);
        playButton_->setIcon(makeIcon(SVG_PAUSE, 20));
        paused_ = false;
        overlay_->setState(QStringLiteral("playing"));
        updateOverlayGeometry();
        overlay_->show();
        overlay_->raise();
        animateControls(true);
    }

    void onOverlayClicked() {
        if (loading_ || closing_ || modalOpen_ || currentUrl_.isEmpty()) return;
        togglePlay();
    }
    bool canToggleFullscreen() const {
        return !closing_ && !modalOpen_ && !fullscreenRestorePending_ &&
               !currentUrl_.isEmpty() && playbackStarted_;
    }

    void onOverlayDoubleClicked() {
        if (canToggleFullscreen()) toggleFullscreen();
    }

    void togglePlay() {
        if (closing_ || modalOpen_ || currentUrl_.isEmpty() || !playbackStarted_) return;
        if (paused_) {
            requestPlayerPause(sessionId_, false);
            playButton_->setIcon(makeIcon(SVG_PAUSE, 20));
            paused_ = false;
            overlay_->setState(QStringLiteral("playing"));
            updateOverlayGeometry();
            overlay_->show();
            overlay_->raise();
            showPlayFade();
        } else {
            requestPlayerPause(sessionId_, true);
            playButton_->setIcon(makeIcon(SVG_PLAY, 20));
            paused_ = true;
            overlay_->setState(QStringLiteral("playing"));
            updateOverlayGeometry();
            overlay_->show();
            overlay_->raise();
            showPauseBadge();
        }
    }

    void toggleMute() {
        if (muted_) {
            volumeSlider_->setValue(preMuteVolume_);
            muted_ = false;
        } else {
            preMuteVolume_ = qMax(volumeSlider_->value(), 1);
            volumeSlider_->setValue(0);
            muted_ = true;
        }
    }

    void setVolume(int value) {
        requestPlayerVolume(value);
        if (value == 0 && !muted_) {
            volumeButton_->setIcon(makeIcon(SVG_MUTE, 18));
            muted_ = true;
        } else if (value > 0 && muted_) {
            volumeButton_->setIcon(makeIcon(SVG_VOLUME, 18));
            muted_ = false;
        }
    }

    void toggleFullscreen() {
        if (!canToggleFullscreen()) return;
        if (!fullscreenMode_) {
            wasMaximized_ = isMaximized();
            fullscreenRestoreGeometry_ = wasMaximized_ ? normalGeometry() : geometry();
            if (!fullscreenRestoreGeometry_.isValid() || fullscreenRestoreGeometry_.isEmpty()) fullscreenRestoreGeometry_ = geometry();
            fullscreenMode_ = true;
            titleBar_->hide();
            sidebar_->hide();
            infoBar_->hide();
            showFullScreen();
            fullscreenButton_->setIcon(makeIcon(SVG_EXIT_FULLSCREEN, 18));
        } else {
            fullscreenMode_ = false;
            fullscreenRestorePending_ = true;
            titleBar_->show();
            sidebar_->show();
            if (!currentUrl_.isEmpty()) infoBar_->show();
            showNormal();
            fullscreenButton_->setIcon(makeIcon(SVG_FULLSCREEN, 18));
            QTimer::singleShot(0, this, [this] {
                if (closing_) {
                    fullscreenRestorePending_ = false;
                    return;
                }
                if (wasMaximized_) {
                    showMaximized();
                } else {
                    showNormal();
                    restoreToAvailableWorkArea(fullscreenRestoreGeometry_);
                }
                fullscreenRestorePending_ = false;
                QTimer::singleShot(80, this, [this] {
                    if (fullscreenMode_ || closing_) return;
                    if (videoFrame_) videoFrame_->update();
                    updateOverlayGeometry();
                    syncBadgePosition();
                    if (modalOpen_) syncModalGeometry();
                });
            });
        }
        QTimer::singleShot(50, this, [this] {
            if (!fullscreenRestorePending_) {
                updateOverlayGeometry();
                syncBadgePosition();
            }
        });
    }

    void updateOverlayGeometry() {
        if (!overlay_) return;
        if (modalOpen_ || (accountsOverlay_ && accountsOverlay_->isVisible()) || overlay_->state().isEmpty()) {
            if (overlay_->isVisible()) overlay_->hide();
            return;
        }
        if (overlay_->parentWidget() == nullptr) return;
        if (isMinimized() || !isVisible() || videoContainer_->width() <= 0 || videoContainer_->height() <= 0) {
            if (overlay_->isVisible()) overlay_->hide();
            return;
        }
        const QPoint global = videoContainer_->mapToGlobal(QPoint(0, 0));
        const QRect geometry(global, videoContainer_->size());
        if (overlay_->geometry() != geometry) overlay_->setGeometry(geometry);
        if (!overlay_->isVisible()) overlay_->show();
        overlay_->raise();
    }

    QPoint badgeCenterGlobal() const {
        if (!videoContainer_ || videoContainer_->width() <= 0 || videoContainer_->height() <= 0) return {};
        return videoContainer_->mapToGlobal(videoContainer_->rect().center());
    }
    void syncBadgePosition() {
        if (!badge_ || !badge_->isVisible()) return;
        const QPoint center = badgeCenterGlobal();
        if (center.isNull()) return;
        const QPoint target(center.x() - 36, center.y() - 36);
        if (badge_->pos() != target) badge_->move(target);
    }
    void showPauseBadge() {
        if (modalOpen_ || (accountsOverlay_ && accountsOverlay_->isVisible())) return;
        const QPoint center = badgeCenterGlobal();
        if (center.isNull()) return;
        badge_->showPersistent(SVG_PAUSE, center);
        badgeTimer_->start();
    }
    void showPlayFade() {
        if (modalOpen_ || (accountsOverlay_ && accountsOverlay_->isVisible())) return;
        const QPoint center = badgeCenterGlobal();
        if (center.isNull()) return;
        badge_->showFade(SVG_PLAY, center, 450);
        badgeTimer_->start();
    }
    void hideBadge() {
        if (badge_) badge_->hideNow();
    }

    void animateControls(bool show) {
        barAnimation_->stop();
        barHiding_ = !show;
        controlBar_->setMinimumHeight(0);
        if (show) {
            controlBar_->show();
            controlBar_->setMaximumHeight(0);
            barAnimation_->setStartValue(0);
            barAnimation_->setEndValue(52);
        } else {
            const int startHeight = controlBar_->isVisible() ? controlBar_->height() : 0;
            if (startHeight <= 0) {
                controlBar_->setMaximumHeight(0);
                controlBar_->hide();
                barShown_ = false;
                return;
            }
            barAnimation_->setStartValue(startHeight);
            barAnimation_->setEndValue(0);
        }
        barAnimation_->start();
    }
    void onBarAnimationFinished() {
        if (barHiding_) {
            controlBar_->hide();
            controlBar_->setMaximumHeight(0);
            barShown_ = false;
        } else {
            controlBar_->setMinimumHeight(52);
            controlBar_->setMaximumHeight(52);
            barShown_ = true;
        }
    }

    void updateInfoPlaceholder() {}

    QString configPath_;
    QVector<ChannelEntry> channels_;
    std::shared_ptr<std::atomic<int>> sessionToken_ = std::make_shared<std::atomic<int>>(0);
    QThread *vlcThread_ = nullptr;
    VlcWorker *vlcWorker_ = nullptr;
    QHash<QString, ChannelCard *> channelCards_;
    QHash<QString, ChannelMeta> metadata_;
    QSet<QString> metadataInflight_;
    QNetworkAccessManager *network_ = nullptr;
    QWebEngineProfile *webProfile_ = nullptr;
    QHash<QString, QNetworkCookie> webCookies_;
    QGraphicsBlurEffect *accountsBlurEffect_ = nullptr;
    libvlc_instance_t *vlc_ = nullptr;
    libvlc_media_player_t *player_ = nullptr;
    QString startupError_;
    QProcess *resolver_ = nullptr;
    QTimer *resolverTimer_ = nullptr;
    QTimer *playbackTimer_ = nullptr;
    QString currentUrl_;
    QString currentQuality_ = QStringLiteral("best");
    int sessionId_ = 0;
    int preMuteVolume_ = 80;
    bool vlcReady_ = false;
    bool workerShutdownRequested_ = false;
    bool paused_ = false;
    bool muted_ = false;
    bool wasMaximized_ = false;
    bool fullscreenMode_ = false;
    bool fullscreenRestorePending_ = false;
    QRect fullscreenRestoreGeometry_;
    bool playbackStarted_ = false;
    bool loading_ = false;
    bool barHiding_ = false;
    bool barShown_ = false;
    bool closing_ = false;
    bool sidebarCollapsed_ = false;
    bool modalOpen_ = false;
    bool chatPanelVisible_ = false;

    QWidget *contentRoot_ = nullptr;
    AccountsOverlay *accountsOverlay_ = nullptr;
    TitleBar *titleBar_ = nullptr;
    QWidget *sidebar_ = nullptr;
    QWidget *sidebarHeader_ = nullptr;
    QHBoxLayout *sidebarHeaderLayout_ = nullptr;
    QLabel *sidebarTitle_ = nullptr;
    QPushButton *sidebarToggleButton_ = nullptr;
    QPushButton *addButton_ = nullptr;
    QScrollArea *scroll_ = nullptr;
    QWidget *channelContainer_ = nullptr;
    QVBoxLayout *channelLayout_ = nullptr;
    QWidget *mainArea_ = nullptr;
    QWidget *videoContainer_ = nullptr;
    QFrame *videoFrame_ = nullptr;
    QWidget *infoBar_ = nullptr;
    QLabel *infoAvatar_ = nullptr;
    ElidedLabel *infoTitle_ = nullptr;
    QLabel *infoName_ = nullptr;
    QLabel *infoSeparator_ = nullptr;
    QLabel *infoCategory_ = nullptr;
    QWidget *chatPanel_ = nullptr;
    QWebEngineView *chatView_ = nullptr;
    QWidget *controlBar_ = nullptr;
    QPushButton *playButton_ = nullptr;
    QPushButton *volumeButton_ = nullptr;
    QSlider *volumeSlider_ = nullptr;
    QPushButton *chatButton_ = nullptr;
    QPushButton *fullscreenButton_ = nullptr;
    VideoOverlay *overlay_ = nullptr;
    PlayPauseBadge *badge_ = nullptr;
    AddChannelModal *modal_ = nullptr;
    QTimer *geoTimer_ = nullptr;
    QTimer *badgeTimer_ = nullptr;
    QTimer *statusTimer_ = nullptr;
    QPropertyAnimation *barAnimation_ = nullptr;
    QVariantAnimation *sidebarAnimation_ = nullptr;
};

int runVlcSmokeTest() {
    const QString appDir = QCoreApplication::applicationDirPath();
    QString pluginPath = QDir(appDir).filePath(QStringLiteral("plugins"));
    if (!QDir(pluginPath).exists()) {
        pluginPath = QDir(appDir).filePath(QStringLiteral("vlc/plugins"));
    }
    const QString logPath = QDir(appDir).filePath(QStringLiteral("streamlink-multistream.log"));
    auto log = [&logPath](const QString &message) {
        const QByteArray bytes = (message + QLatin1Char('\n')).toUtf8();
        const std::wstring nativePath = QDir::toNativeSeparators(logPath).toStdWString();
        HANDLE handle = CreateFileW(nativePath.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            std::fprintf(stderr, "Smoke log CreateFileW failed: %lu, path=%s\n", GetLastError(), bytes.constData());
            return;
        }
        DWORD written = 0;
        WriteFile(handle, bytes.constData(), static_cast<DWORD>(bytes.size()), &written, nullptr);
        CloseHandle(handle);
        std::fprintf(stderr, "%s", bytes.constData());
    };
    std::fprintf(stderr, "Smoke-test entered. App directory: %s\n", appDir.toUtf8().constData());
    log(QStringLiteral("Smoke-test app directory: %1").arg(appDir));
    log(QStringLiteral("Smoke-test VLC plugin directory: %1").arg(pluginPath));
    if (!QDir(pluginPath).exists()) {
        log(QStringLiteral("VLC plugin directory does not exist."));
        return 2;
    }
    const std::wstring appWide = QDir::toNativeSeparators(appDir).toStdWString();
    const std::wstring pluginWide = QDir::toNativeSeparators(pluginPath).toStdWString();
    SetDllDirectoryW(appWide.c_str());
    SetEnvironmentVariableW(L"VLC_PLUGIN_PATH", pluginWide.c_str());
    _wputenv_s(L"VLC_PLUGIN_PATH", pluginWide.c_str());
    if (!g_vlcApi.load(appDir)) {
        log(g_vlcApi.error());
        return 3;
    }
    const char *args[] = {"--no-video-title-show", "--quiet", "--network-caching=1000"};
    libvlc_instance_t *instance = g_vlcApi.newInstance(3, args);
    if (!instance) {
        const char *details = g_vlcApi.errorMessage ? g_vlcApi.errorMessage() : nullptr;
        log(QStringLiteral("libvlc_new failed.%1").arg(details && *details ? QStringLiteral(" ") + QString::fromUtf8(details) : QString()));
        return 4;
    }
    libvlc_media_player_t *player = g_vlcApi.playerNew(instance);
    if (!player) {
        log(QStringLiteral("libvlc_media_player_new failed."));
        g_vlcApi.instanceRelease(instance);
        return 5;
    }
    g_vlcApi.playerRelease(player);
    g_vlcApi.instanceRelease(instance);
    log(QStringLiteral("VLC initialized successfully."));
    return 0;
}

}

int main(int argc, char *argv[]) {
    for (int i = 1; i < argc; ++i) {
        if (QString::fromLocal8Bit(argv[i]) == QStringLiteral("--smoke-test")) {
            std::fprintf(stderr, "Smoke-test argument detected.\n");
            QCoreApplication app(argc, argv);
            const int result = streamlinkapp::runVlcSmokeTest();
            std::fprintf(stderr, "Smoke-test result: %d\n", result);
            return result;
        }
    }
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Streamlink Multistream"));
    app.setOrganizationName(QStringLiteral("Gamoda"));
    app.setWindowIcon(streamlinkapp::makeIcon(streamlinkapp::SVG_APP_ICON, 32));
    streamlinkapp::MainWindow window;
    if (!window.isReady()) {
        const QString details = window.startupError().isEmpty() ? QStringLiteral("Причина не определена.") : window.startupError();
        QMessageBox::critical(nullptr, QStringLiteral("Ошибка запуска VLC"), details + QStringLiteral("\n\nПодробный лог: streamlink-multistream.log рядом с приложением."));
        return 2;
    }
    window.show();
    return app.exec();
}

#include "main.moc"
