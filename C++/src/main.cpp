#include <QApplication>
#include <QCoreApplication>
#include <QMainWindow>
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
#include <QQueue>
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
#include <utility>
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

struct NasralStreamer {
    QString name;
    QStringList urls;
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

class HoverFrame : public QFrame {
    Q_OBJECT
public:
    explicit HoverFrame(QWidget *parent = nullptr) : QFrame(parent) {
        setMouseTracking(true);
        setAttribute(Qt::WA_Hover, true);
    }
    void watchWidget(QWidget *widget) {
        if (!widget) return;
        widget->installEventFilter(this);
        widget->setMouseTracking(true);
    }
    void setPopupWidget(QWidget *widget) {
        popupWidget_ = widget;
    }
    bool isHovered() const { return hovered_; }
signals:
    void hoverChanged(bool hovered);
protected:
    void enterEvent(QEnterEvent *event) override {
        setHovered(true);
        QFrame::enterEvent(event);
    }
    void leaveEvent(QEvent *event) override {
        deferHoverCheck();
        QFrame::leaveEvent(event);
    }
    bool eventFilter(QObject *object, QEvent *event) override {
        if (event->type() == QEvent::Enter) {
            setHovered(true);
        } else if (event->type() == QEvent::Leave) {
            deferHoverCheck();
        }
        return QFrame::eventFilter(object, event);
    }
private:
    void setHovered(bool hovered) {
        if (hovered_ == hovered) return;
        hovered_ = hovered;
        emit hoverChanged(hovered_);
    }
    void deferHoverCheck() {
        QTimer::singleShot(0, this, [this] {
            if (popupWidget_ && popupWidget_->isVisible()) {
                setHovered(true);
                return;
            }
            const QPoint position = mapFromGlobal(QCursor::pos());
            setHovered(rect().contains(position));
        });
    }
    QPointer<QWidget> popupWidget_;
    bool hovered_ = false;
};

class RoundSpinner : public QWidget {
    Q_OBJECT
public:
    explicit RoundSpinner(QWidget *parent = nullptr) : QWidget(parent) {
        setFixedSize(14, 14);
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        timer_ = new QTimer(this);
        timer_->setInterval(45);
        connect(timer_, &QTimer::timeout, this, [this] {
            angle_ = (angle_ + 18) % 360;
            update();
        });
        hide();
    }
    void setRunning(bool running) {
        if (running) {
            if (!isVisible()) show();
            if (!timer_->isActive()) timer_->start();
        } else {
            timer_->stop();
            hide();
        }
    }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(70, 70, 78), 2));
        painter.drawEllipse(QRectF(1, 1, 12, 12));
        QPen pen(QColor(145, 71, 255), 2);
        pen.setCapStyle(Qt::RoundCap);
        painter.setPen(pen);
        painter.drawArc(QRectF(1, 1, 12, 12), -angle_ * 16, 95 * 16);
    }
private:
    QTimer *timer_ = nullptr;
    int angle_ = 0;
};

struct NasralCardWidgets {
    HoverFrame *card = nullptr;
    QLabel *avatar = nullptr;
    RoundSpinner *spinner = nullptr;
    ElidedLabel *name = nullptr;
    QComboBox *quality = nullptr;
    QHash<QString, QPushButton *> platformButtons;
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
        statusKnown_ = meta.statusKnown;
        isLive_ = statusKnown_ && meta.isLive;
        categoryText_ = !statusKnown_ ? QStringLiteral("Проверка эфира") : (!isLive_ ? QStringLiteral("Оффлайн") : (meta.category.trimmed().isEmpty() ? QStringLiteral("В эфире") : meta.category.trimmed()));
        categoryLabel_->setFullText(categoryText_);
        nameLabel_->setStyleSheet(isLive_ ? QStringLiteral("background: transparent; color: #efeff1; font-size: 13px; font-weight: 600;") : QStringLiteral("background: transparent; color: #92929d; font-size: 13px; font-weight: 600;"));
        avatarPixmap_ = meta.avatar32;
        avatarGrayscale_ = grayscalePixmap(avatarPixmap_);
        updateAvatarStyle();
        applyAvatar();
        setCursor(isLive_ ? Qt::PointingHandCursor : Qt::ArrowCursor);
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
        if (event->button() == Qt::LeftButton && statusKnown_ && isLive_) emit playRequested(entry_.url);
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
    bool statusKnown_ = false;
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

class VideoOverlay : public QWidget {
    Q_OBJECT
    Q_PROPERTY(qreal badgeOpacity READ badgeOpacity WRITE setBadgeOpacity)
public:
    explicit VideoOverlay(QWidget *owner = nullptr) : QWidget(owner, Qt::Widget) {
        setAttribute(Qt::WA_NativeWindow, true);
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
        badgeAnimation_ = new QPropertyAnimation(this, "badgeOpacity", this);
        badgeAnimation_->setEasingCurve(QEasingCurve::OutCubic);
        connect(badgeAnimation_, &QPropertyAnimation::finished, this, [this] {
            if (!badgePersistent_) {
                badgeSvg_.clear();
                update();
            }
        });
    }
    QString state() const { return state_; }
    void setState(const QString &state, const QString &text = {}) {
        state_ = state;
        text_ = text;
        if (state_ == QStringLiteral("loading")) timer_->start();
        else timer_->stop();
        if (state_ != QStringLiteral("playing")) clearBadge();
        update();
    }
    void showBadge(const QString &svg, bool persistent, int duration = 450) {
        badgeAnimation_->stop();
        badgeSvg_ = svg;
        badgePersistent_ = persistent;
        setBadgeOpacity(1.0);
        update();
        if (!persistent) {
            badgeAnimation_->setDuration(duration);
            badgeAnimation_->setStartValue(1.0);
            badgeAnimation_->setEndValue(0.0);
            badgeAnimation_->start();
        }
    }
    void clearBadge() {
        badgeAnimation_->stop();
        badgeSvg_.clear();
        badgePersistent_ = false;
        setBadgeOpacity(0.0);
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
        if (!badgeSvg_.isEmpty() && badgeOpacity_ > 0.0 && state_ == QStringLiteral("playing")) {
            painter.save();
            painter.setOpacity(badgeOpacity_);
            const QRectF circle((width() - 72) / 2.0, (height() - 72) / 2.0, 72, 72);
            painter.setBrush(QColor(24, 24, 27, 199));
            painter.setPen(Qt::NoPen);
            painter.drawEllipse(circle);
            QSvgRenderer renderer(badgeSvg_.toUtf8());
            renderer.render(&painter, QRectF(circle.x() + 21, circle.y() + 21, 30, 30));
            painter.restore();
        }
    }
private:
    qreal badgeOpacity() const { return badgeOpacity_; }
    void setBadgeOpacity(qreal opacity) {
        badgeOpacity_ = qBound(0.0, opacity, 1.0);
        update();
    }
    QString badgeSvg_;
    qreal badgeOpacity_ = 0.0;
    bool badgePersistent_ = false;
    QPropertyAnimation *badgeAnimation_ = nullptr;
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
        initializeVlc();
        buildUi();
        setStyleSheet(APP_STYLE);
        populateChannels();
        overlay_ = new VideoOverlay(videoFrame_);
        overlay_->setState(QStringLiteral("idle"), QStringLiteral("Выберите канал для просмотра"));
        connect(overlay_, &VideoOverlay::clicked, this, [this] { onOverlayClicked(); });
        connect(overlay_, &VideoOverlay::doubleClicked, this, [this] { onOverlayDoubleClicked(); });
        modal_ = new AddChannelModal(this);
        modal_->hide();
        connect(modal_, &AddChannelModal::submitted, this, [this](const QString &raw) { addChannelFromUrl(raw); closeAddModal(); });
        connect(modal_, &AddChannelModal::cancelled, this, [this] { closeAddModal(); });
        qApp->installEventFilter(this);
        videoFrame_->installEventFilter(this);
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
                    if (paused_ && playbackStarted_) showPauseBadge();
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
        }
        QMainWindow::changeEvent(event);
    }
    void moveEvent(QMoveEvent *event) override {
        QMainWindow::moveEvent(event);
        if (modalOpen_) syncModalGeometry();
        QTimer::singleShot(0, this, [this] { updateOverlayGeometry();  });
    }
    void resizeEvent(QResizeEvent *event) override {
        QMainWindow::resizeEvent(event);
        if (modalOpen_) syncModalGeometry();
        QTimer::singleShot(0, this, [this] { updateOverlayGeometry();  });
    }
    bool eventFilter(QObject *object, QEvent *event) override {
        const QEvent::Type type = event->type();
        if (type == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Escape) {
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
        } else if (object == videoFrame_ && (type == QEvent::Resize || type == QEvent::Show || type == QEvent::WinIdChange)) {
            QTimer::singleShot(0, this, [this] { updateOverlayGeometry(); });
        } else if (type == QEvent::MouseButtonDblClick && object == videoFrame_ && canToggleFullscreen()) {
            toggleFullscreen();
            return true;
        }
        return QMainWindow::eventFilter(object, event);
    }
    void showEvent(QShowEvent *event) override {
        QMainWindow::showEvent(event);
        QTimer::singleShot(0, this, [this] { updateOverlayGeometry(); });
    }
    void closeEvent(QCloseEvent *event) override {
        closing_ = true;
        ++sessionId_;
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
        if (overlay_) overlay_->hide();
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
        titleBar_ = new TitleBar(central, this);
        root->addWidget(titleBar_);
        auto *body = new QWidget(central);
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
        channelContainer_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        channelLayout_ = new QVBoxLayout(channelContainer_);
        channelLayout_->setContentsMargins(6, 4, 6, 4);
        channelLayout_->setSpacing(6);
        channelLayout_->setSizeConstraint(QLayout::SetMinimumSize);

        nasralHeader_ = new QPushButton(channelContainer_);
        nasralHeader_->setObjectName(QStringLiteral("nasralHeader"));
        nasralHeader_->setCursor(Qt::PointingHandCursor);
        nasralHeader_->setFocusPolicy(Qt::NoFocus);
        nasralHeader_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        nasralHeader_->setStyleSheet(QStringLiteral("QPushButton#nasralHeader { text-align: left; background: #242129; border: 1px solid #3b3347; border-radius: 7px; padding: 5px 9px; color: #efeff1; font-size: 13px; font-weight: 700; } QPushButton#nasralHeader:hover { background: #30283a; border-color: #9147ff; }"));
        connect(nasralHeader_, &QPushButton::clicked, this, [this] {
            nasralExpanded_ = !nasralExpanded_;
            updateNasralHeader();
            if (nasralExpanded_) {
                populateNasral();
                refreshNasralStatuses();
            }
        });
        channelLayout_->addWidget(nasralHeader_);

        nasralPanel_ = new QWidget(channelContainer_);
        nasralPanel_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        nasralLayout_ = new QVBoxLayout(nasralPanel_);
        nasralLayout_->setContentsMargins(0, 0, 0, 0);
        nasralLayout_->setSpacing(5);
        nasralLayout_->setSizeConstraint(QLayout::SetMinimumSize);
        nasralPanel_->hide();
        channelLayout_->addWidget(nasralPanel_);

        channelListContainer_ = new QWidget(channelContainer_);
        channelListContainer_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        channelListLayout_ = new QVBoxLayout(channelListContainer_);
        channelListLayout_->setContentsMargins(0, 0, 0, 0);
        channelListLayout_->setSpacing(6);
        channelListLayout_->setSizeConstraint(QLayout::SetMinimumSize);
        channelLayout_->addWidget(channelListContainer_);
        channelLayout_->addStretch(1);
        updateNasralHeader();

        scroll_ = new QScrollArea(sidebar_);
        scroll_->setWidgetResizable(true);
        scroll_->setAlignment(Qt::AlignLeft | Qt::AlignTop);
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
        bodyLayout->addWidget(mainArea_, 1);
        root->addWidget(body, 1);
        setCentralWidget(central);
    }

    QVector<ChannelEntry> loadChannels() const {
        QFile file(configPath_);
        if (file.open(QIODevice::ReadOnly)) {
            const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
            if (document.isArray()) {
                QVector<ChannelEntry> result;
                for (const QJsonValue &value : document.array()) {
                    if (!value.isObject()) continue;
                    const QJsonObject object = value.toObject();
                    ChannelEntry entry;
                    entry.url = object.value(QStringLiteral("url")).toString();
                    if (entry.url.compare(QStringLiteral("https://www.twitch.tv/dunduk"), Qt::CaseInsensitive) == 0) continue;
                    entry.name = parseChannelName(entry.url);
                    if (entry.name.isEmpty()) entry.name = object.value(QStringLiteral("name")).toString(entry.url);
                    if (entry.name.compare(QStringLiteral("dunduk"), Qt::CaseInsensitive) == 0) continue;
                    entry.quality = object.value(QStringLiteral("quality")).toString(QStringLiteral("best"));
                    if (!entry.url.isEmpty()) result.push_back(entry);
                }
                return result;
            }
        }
        return {};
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

    const QVector<NasralStreamer> &nasralStreamers() const {
        static const QVector<NasralStreamer> streamers = {
            {QStringLiteral("melharucos"), {QStringLiteral("https://www.twitch.tv/melharucos"), QStringLiteral("https://w.tv/kuboeb")}},
            {QStringLiteral("KarmikKoala"), {QStringLiteral("https://www.twitch.tv/karmikkoala")}},
            {QStringLiteral("VJLinktopgamer"), {QStringLiteral("https://kick.com/vjlinktopgamer"), QStringLiteral("https://live.vkvideo.ru/vjlinklive")}},
            {QStringLiteral("Lasqa"), {QStringLiteral("https://live.vkvideo.ru/lasqa"), QStringLiteral("https://www.twitch.tv/lasqa")}},
            {QStringLiteral("Praden"), {QStringLiteral("https://www.twitch.tv/praden"), QStringLiteral("https://w.tv/praden")}},
            {QStringLiteral("Maddyson"), {QStringLiteral("https://kick.com/maddyson"), QStringLiteral("https://w.tv/maddyson")}},
            {QStringLiteral("Dunduk"), {QStringLiteral("https://www.twitch.tv/dunduk"), QStringLiteral("https://w.tv/dunduk")}},
            {QStringLiteral("Arrowwoods"), {QStringLiteral("https://www.twitch.tv/arrowwoods"), QStringLiteral("https://goodgame.ru/Arrowwood/")}},
            {QStringLiteral("ViktorZu"), {QStringLiteral("https://www.twitch.tv/viktorzu"), QStringLiteral("https://live.vkvideo.ru/viktorzu")}},
            {QStringLiteral("Dawgonosik"), {QStringLiteral("https://www.twitch.tv/Dawgonosik"), QStringLiteral("https://w.tv/mishamedvedka")}},
            {QStringLiteral("AlinaRinRin"), {QStringLiteral("https://www.twitch.tv/alinarinrin"), QStringLiteral("https://live.vkvideo.ru/alinarin")}},
            {QStringLiteral("Charmy_Games"), {QStringLiteral("https://kick.com/charmy-games"), QStringLiteral("https://live.vkvideo.ru/charmygames")}},
            {QStringLiteral("nenormova"), {QStringLiteral("https://www.twitch.tv/nenormova"), QStringLiteral("https://w.tv/nenormova")}},
            {QStringLiteral("GladValakas"), {QStringLiteral("https://kick.com/gladvalakaspwnz")}},
            {QStringLiteral("ozon689games3"), {QStringLiteral("https://kick.com/ozon689games3")}}
        };
        return streamers;
    }

    QString platformLabel(const QString &url) const {
        const QString host = QUrl(url).host().toLower();
        if (host.contains(QStringLiteral("twitch.tv"))) return QStringLiteral("Twitch");
        if (host.contains(QStringLiteral("kick.com"))) return QStringLiteral("Kick");
        if (host.contains(QStringLiteral("live.vkvideo.ru")) || host.contains(QStringLiteral("live.vkplay.ru")) || host.contains(QStringLiteral("vkplay.live"))) return QStringLiteral("VK Video Live");
        if (host.contains(QStringLiteral("goodgame.ru"))) return QStringLiteral("GoodGame");
        if (host == QStringLiteral("w.tv")) return QStringLiteral("W.TV");
        return host.toUpper();
    }

    QString platformBrandColor(const QString &url, bool live) const {
        if (!live) return QStringLiteral("#777781");
        const QString host = QUrl(url).host().toLower();
        if (host.contains(QStringLiteral("twitch.tv"))) return QStringLiteral("#b28aff");
        if (host.contains(QStringLiteral("kick.com"))) return QStringLiteral("#53fc18");
        if (host.contains(QStringLiteral("vkvideo")) || host.contains(QStringLiteral("vkplay"))) return QStringLiteral("#4d9fff");
        if (host.contains(QStringLiteral("goodgame.ru"))) return QStringLiteral("#ff955c");
        return QStringLiteral("#c5c5ce");
    }

    QString platformIconSvg(const QString &url, bool live) const {
        const QString color = live ? platformBrandColor(url, true) : QStringLiteral("#777781");
        const QString host = QUrl(url).host().toLower();
        if (host.contains(QStringLiteral("twitch.tv"))) {
            return QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' width='24' height='24' viewBox='0 0 24 24'><path fill='%1' d='%2'/></svg>").arg(color, QStringLiteral("M11.571 4.714h1.715v5.143H11.57zm4.715 0H18v5.143h-1.714zM6 0L1.714 4.286v15.428h5.143V24l4.286-4.286h3.428L22.286 12V0zm14.571 11.143l-3.428 3.428h-3.429l-3 3v-3H6.857V1.714h13.714Z"));
        }
        if (host.contains(QStringLiteral("kick.com"))) {
            return QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' width='24' height='24' viewBox='0 0 24 24'><path fill='%1' d='%2'/></svg>").arg(color, QStringLiteral("M1.333 0h8v5.333H12V2.667h2.667V0h8v8H20v2.667h-2.667v2.666H20V16h2.667v8h-8v-2.667H12v-2.666H9.333V24h-8Z"));
        }
        if (host.contains(QStringLiteral("live.vkvideo.ru")) || host.contains(QStringLiteral("live.vkplay.ru")) || host.contains(QStringLiteral("vkplay.live"))) {
            const QString back = live ? QStringLiteral("#0077ff") : QStringLiteral("#777781");
            const QString front = live ? QStringLiteral("#ff365b") : QStringLiteral("#777781");
            const QString play = live ? QStringLiteral("#ffffff") : QStringLiteral("#26262c");
            return QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' width='48' height='48' viewBox='0 0 48 48'><path fill='%1' d='M5 8a6 6 0 0 1 6-6h25a6 6 0 0 1 6 6v25a6 6 0 0 1-6 6H11a6 6 0 0 1-6-6z'/><path fill='%2' d='M11 4a6 6 0 0 1 6-6h25a6 6 0 0 1 6 6v25a6 6 0 0 1-6 6H17a6 6 0 0 1-6-6z'/><path fill='%3' d='M21 12.5a2 2 0 0 1 3-1.73l10.5 6.06a2 2 0 0 1 0 3.46L24 26.35a2 2 0 0 1-3-1.73z'/></svg>").arg(back, front, play);
        }
        if (host.contains(QStringLiteral("goodgame.ru"))) {
            return QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' width='43' height='19' viewBox='0 0 43 19'><path fill='%1' d='%2'/></svg>").arg(color, QStringLiteral("M33.3465828,0.0261828204 L33.7215575,12.7248507 L36.9480836,12.7248507 L37.3143379,0.0261828204 L33.3465828,0.0261828204 Z M35.3348205,19 C36.4280778,19 37.3143379,18.1130014 37.3143379,17.0188333 C37.3143379,15.9246651 36.4280778,15.0376665 35.3348205,15.0376665 C34.2415633,15.0376665 33.3553032,15.9246651 33.3553032,17.0188333 C33.3553032,18.1130014 34.2415633,19 35.3348205,19 Z M39.0409653,0.0261828204 L39.4072196,12.7248507 L42.6337457,12.7248507 L43,0.0261828204 L39.0409653,0.0261828204 Z M41.0204827,19 C42.1137399,19 43,18.1130014 43,17.0188333 C43,15.9246651 42.1137399,15.0376665 41.0204827,15.0376665 C39.9272254,15.0376665 39.0409653,15.9246651 39.0409653,17.0188333 C39.0409653,18.1130014 39.9272254,19 41.0204827,19 Z M28.4980734,9.1116215 L28.1579801,9.1116215 L22.9955384,9.1116215 L22.9955384,12.7423059 L27.4777936,12.7423059 C26.0738187,14.6972898 23.4228351,15.692237 20.6846481,14.5663757 C19.4638004,14.0601746 18.4784019,13.0914102 17.9639018,11.8695452 C16.2895964,7.84611851 19.1934699,3.98851631 22.9955384,3.98851631 C23.1699452,3.98851631 23.3443521,3.99724391 23.5187589,4.01469913 C23.5536402,4.01469913 23.5885216,4.02342673 23.623403,4.02342673 C23.6582843,4.02342673 23.6844453,4.03215434 23.7193267,4.03215434 C23.7542081,4.04088195 23.7890894,4.04088195 23.8239708,4.04960955 C23.8588522,4.05833716 23.8850132,4.05833716 23.9198945,4.06706477 C23.9547759,4.07579237 23.9896573,4.07579237 24.0245386,4.08451998 C24.05942,4.09324759 24.085581,4.09324759 24.111742,4.1019752 C24.1466234,4.1107028 24.1815048,4.11943041 24.2163861,4.11943041 C24.2425472,4.12815802 24.2774285,4.13688562 24.3035895,4.13688562 C24.3384709,4.14561323 24.3733523,4.15434084 24.3995133,4.16306844 C24.4256743,4.17179605 24.4605557,4.18052366 24.4867167,4.18925126 C24.5215981,4.19797887 24.5477591,4.20670648 24.5826404,4.21543408 C24.6088015,4.22416169 24.6436828,4.2328893 24.6698438,4.2416169 C24.7047252,4.25034451 24.7308862,4.25907212 24.7657676,4.27652733 C24.7919286,4.28525494 24.82681,4.29398254 24.852971,4.30271015 C24.8878524,4.31143776 24.9140134,4.32889297 24.9488947,4.33762058 C24.9750558,4.34634819 25.0099371,4.3638034 25.0360982,4.37253101 C25.0709795,4.38125861 25.0971405,4.39871383 25.1320219,4.40744143 C25.1581829,4.41616904 25.1930643,4.43362425 25.2192253,4.44235186 C25.2453863,4.45980707 25.2802677,4.46853468 25.3064287,4.48598989 C25.3325897,4.4947175 25.3587508,4.51217271 25.3936321,4.52090032 C25.4197931,4.53835554 25.4546745,4.54708314 25.4808355,4.56453836 C25.5069966,4.58199357 25.5331576,4.59072118 25.5593186,4.60817639 C25.5854796,4.6256316 25.620361,4.64308682 25.646522,4.65181442 C25.672683,4.66926964 25.698844,4.67799724 25.7250051,4.69545246 C25.7511661,4.71290767 25.7860475,4.73036288 25.8122085,4.7478181 C25.8383695,4.76527331 25.8645305,4.78272853 25.8906915,4.79145613 C26.1784628,4.96600827 26.440073,5.16674322 26.6929629,5.393661 L29.4921923,2.59209922 C29.1433786,2.26045016 28.768404,1.96371153 28.3759886,1.68442811 C28.358548,1.6669729 28.3323869,1.65824529 28.3062259,1.64079008 C28.2451835,1.59715204 28.1841411,1.55351401 28.1143784,1.51860358 C28.0794971,1.49242076 28.0446157,1.47496555 28.001014,1.44878273 C27.9399716,1.40514469 27.8702089,1.37023427 27.8091665,1.32659623 C27.7742851,1.30914102 27.7394038,1.2829582 27.6958021,1.26550299 C27.6260393,1.23059256 27.564997,1.18695452 27.4952342,1.1520441 C27.4603529,1.13458888 27.4254715,1.11713367 27.3905901,1.09967846 C27.3208274,1.06476803 27.2510647,1.02113 27.181302,0.986219568 C27.1464206,0.968764355 27.1202596,0.951309141 27.0853782,0.942581534 C27.0068952,0.907671107 26.9284121,0.87276068 26.8586494,0.837850253 C26.6580815,0.750574185 26.4749544,0.672025723 26.2918272,0.602204869 C26.2656662,0.593477262 26.2307848,0.576022049 26.2046238,0.567294442 C26.1435814,0.541111621 26.0738187,0.523656408 26.004056,0.497473588 C25.9517339,0.480018374 25.8994119,0.46256316 25.8470898,0.445107947 C25.7860475,0.427652733 25.7250051,0.41019752 25.6639627,0.392742306 C25.6029203,0.375287092 25.5505983,0.357831879 25.4895559,0.340376665 C25.4285135,0.322921452 25.3674711,0.305466238 25.3064287,0.296738631 C25.2453863,0.279283418 25.1843439,0.261828204 25.1233016,0.253100597 C25.0622592,0.235645384 25.0012168,0.226917777 24.9488947,0.21819017 C24.8878524,0.200734956 24.8180896,0.19200735 24.7570473,0.183279743 C24.6960049,0.174552136 24.6436828,0.165824529 24.5826404,0.148369316 C24.5128777,0.139641709 24.4518353,0.122186495 24.3820726,0.113458888 C24.3210302,0.104731282 24.2687082,0.0960036748 24.2076658,0.087276068 C24.1379031,0.0785484612 24.0681403,0.0698208544 24.007098,0.0610932476 C23.9460556,0.0523656408 23.8937335,0.0523656408 23.8326911,0.043638034 C23.7629284,0.0349104272 23.6931657,0.0349104272 23.623403,0.0261828204 C23.5885216,0.0261828204 23.5536402,0.0174552136 23.5187589,0.0174552136 C23.318191,0.0087276068 23.1525046,0 22.9868181,0 C16.6209694,0 11.7114176,6.28387689 14.1356723,13.0041341 C15.0513081,15.5525953 17.1005881,17.5337621 19.6556479,18.4152503 C25.1145812,20.2829582 30.2508619,17.3242995 31.9077266,12.7073955 C32.2565403,11.7386311 32.1867775,11.319706 32.2042182,10.2374828 L32.2042182,9.59163987 L32.2042182,9.11162123 L28.4980734,9.1116215 Z M12.1474346,9.84474047 L11.6503752,9.84474047 L10.9789089,9.84474047 L9.91502738,9.84474047 L9.41796796,9.84474047 L8.23200162,9.84474047 L6.81930643,9.84474047 L6.32224701,9.84474047 L6.32224701,10.3422141 L6.32224701,12.2273771 L6.32224701,12.7248507 L6.81930643,12.7248507 L8.23200162,12.7248507 L8.85986615,12.7248507 L9.40924762,12.7248507 C9.40924762,12.8121268 9.40052728,12.8906752 9.39180694,12.9779513 C9.3830866,13.0826826 9.36564591,13.1786863 9.34820523,13.2746899 C9.34820523,13.2921452 9.33948489,13.318328 9.33948489,13.3357832 C9.33948489,13.3445108 9.33076455,13.361966 9.33076455,13.3706936 C9.32204421,13.405604 9.31332387,13.4405145 9.30460353,13.4754249 C9.30460353,13.4928801 9.29588319,13.5103353 9.28716285,13.5190629 C9.27844251,13.5539734 9.26972217,13.5801562 9.26100183,13.6150666 C9.25228148,13.6325218 9.25228148,13.649977 9.24356114,13.6587046 C9.2348408,13.6848875 9.22612046,13.7197979 9.20867978,13.7459807 C9.19995944,13.7634359 9.19995944,13.7721635 9.1912391,13.7896187 C9.18251876,13.8158016 9.16507808,13.850712 9.15635774,13.8768948 C9.1476374,13.89435 9.1476374,13.9030776 9.13891706,13.9205328 C9.12147637,13.9554433 9.10403569,13.9903537 9.09531535,14.0165365 C9.08659501,14.0252641 9.08659501,14.0339917 9.08659501,14.0427193 C9.02555263,14.1736334 8.94706956,14.2958199 8.86858649,14.4180064 C8.86858649,14.4180064 8.86858649,14.4180064 8.86858649,14.426734 C8.84242547,14.4616445 8.81626445,14.5052825 8.79010343,14.5401929 L8.78138309,14.5489205 C8.75522206,14.583831 8.72906104,14.6187414 8.69417968,14.6536518 L8.68545934,14.6623794 C8.65929832,14.6972898 8.62441695,14.7322003 8.58953559,14.7671107 C8.02271345,15.3780432 7.21172176,15.7620579 6.32224701,15.7620579 C4.62178057,15.7620579 3.22652606,14.3656408 3.22652606,12.6637575 L3.22652606,8.82361047 C3.22652606,7.13045475 4.62178057,5.73403767 6.32224701,5.73403767 C6.46177246,5.73403767 6.61001825,5.74276527 6.7495437,5.76022049 C6.76698438,5.76022049 6.78442507,5.76894809 6.80186575,5.76894809 C6.83674711,5.7776757 6.86290813,5.7776757 6.8977895,5.78640331 C6.90650984,5.78640331 6.91523018,5.78640331 6.92395052,5.79513091 C7.46461164,5.8998622 7.95295072,6.15296279 8.36280673,6.50206706 C8.41512878,6.55443271 8.46745082,6.59807074 8.51977287,6.65043638 C8.53721355,6.66789159 8.55465423,6.68534681 8.57209491,6.70280202 C8.7203407,6.85989894 8.85986615,7.03445108 8.97323058,7.21773082 L9.37436625,6.81626091 L10.9527479,5.23656408 L11.2666802,4.92237023 C11.1794768,4.79145613 11.0748327,4.66926964 10.9701886,4.55581075 C10.9353072,4.52090032 10.9091462,4.48598989 10.8742649,4.45107947 C10.8568242,4.43362425 10.8393835,4.41616904 10.8219428,4.39871383 C10.7696208,4.34634819 10.7172987,4.29398254 10.6649767,4.2416169 C10.6388157,4.21543408 10.621375,4.19797887 10.595214,4.18052366 C10.5516122,4.14561323 10.5167309,4.1107028 10.4731292,4.06706477 C10.4382478,4.03215434 10.4033665,4.00597152 10.3684851,3.9797887 C10.3248834,3.94487827 10.2812817,3.90996785 10.2464003,3.87505742 C10.211519,3.8488746 10.1679173,3.81396417 10.1330359,3.78778135 C10.0894342,3.75287092 10.0458325,3.7179605 10.0022308,3.69177768 C9.96734942,3.66559486 9.92374772,3.63941203 9.88886636,3.61322921 L9.88014602,3.60450161 C9.81038329,3.55213597 9.74062056,3.50849793 9.6621375,3.4648599 L9.65341716,3.45613229 C9.60981545,3.42994947 9.55749341,3.39503904 9.51389171,3.36885622 C9.47029,3.3426734 9.4266883,3.32521819 9.3830866,3.29903537 C9.33948489,3.27285255 9.28716285,3.24666973 9.24356114,3.22048691 C9.19995944,3.19430409 9.15635774,3.17684887 9.11275603,3.15066605 C9.06043399,3.12448323 9.01683229,3.10702802 8.96451024,3.0808452 C8.92090854,3.06338999 8.87730683,3.03720717 8.83370513,3.01975195 C8.78138309,3.00229674 8.73778138,2.97611392 8.68545934,2.9586587 C8.64185764,2.94120349 8.59825593,2.92374828 8.54593389,2.90629306 C8.49361184,2.88883785 8.4412898,2.87138264 8.38896776,2.85392742 C8.34536605,2.83647221 8.29304401,2.819017 8.2494423,2.81028939 C8.19712026,2.79283418 8.14479822,2.77537896 8.08375583,2.75792375 C8.04015413,2.74046853 7.98783208,2.73174093 7.94423038,2.72301332 C7.89190834,2.70555811 7.83086595,2.6968305 7.77854391,2.67937529 C7.7349422,2.67064768 7.68262016,2.66192007 7.63901845,2.64446486 C7.57797607,2.63573725 7.51693368,2.61828204 7.46461164,2.60955443 C7.42100994,2.60082683 7.37740823,2.59209922 7.33380653,2.58337161 C7.27276415,2.57464401 7.21172176,2.5659164 7.14195903,2.55718879 C7.09835733,2.54846119 7.05475563,2.54846119 7.01115392,2.53973358 C6.9413912,2.53100597 6.87162847,2.53100597 6.79314541,2.52227836 C6.75826404,2.52227836 6.72338268,2.51355076 6.68850132,2.51355076 C6.54025553,2.51355076 6.43561144,2.50482315 6.32224701,2.50482315 C2.84283107,2.50482315 0,5.35875057 0,8.83233808 L0,12.6724851 C0,16.1548002 2.84283107,19 6.32224701,19 L6.81930643,19 C10.0283918,19 12.644494,16.3729904 12.644494,13.1699587 L12.644494,12.6724851 L12.644494,10.8833257 L12.644494,10.5167662 L12.644494,10.3422141 L12.644494,9.84474047 L12.1474346,9.84474047 Z"));
        }
        if (host == QStringLiteral("w.tv")) {
            return QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' width='48' height='48' viewBox='0 0 48 48'><path fill='%1' d='M2 4h7l5 22 6-17h6l6 17 5-22h7L34 43h-7l-8-18-7 18H5z'/><path fill='%1' d='M31 24h5l6 19h-5zM37 15h5l6 28h-5z'/></svg>").arg(color);
        }
        return QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'><circle cx='12' cy='12' r='8' fill='none' stroke='%1' stroke-width='2'/></svg>").arg(color);
    }

    QIcon platformIcon(const QString &url, bool live) const {
        const QString svg = platformIconSvg(url, live);
        QSvgRenderer renderer(svg.toUtf8());
        const QSize canvas(34, 22);
        QPixmap pixmap(canvas);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        const QSizeF source = renderer.defaultSize();
        if (source.width() <= 0 || source.height() <= 0) return {};
        const qreal scale = qMin((canvas.width() - 2) / source.width(), (canvas.height() - 2) / source.height());
        const QSizeF target(source.width() * scale, source.height() * scale);
        const QRectF bounds((canvas.width() - target.width()) / 2.0, (canvas.height() - target.height()) / 2.0, target.width(), target.height());
        renderer.render(&painter, bounds);
        painter.end();
        return QIcon(pixmap);
    }

    bool streamlinkSupports(const QString &url) const {
        const QString host = QUrl(url).host().toLower();
        return host.contains(QStringLiteral("twitch.tv"))
            || host.contains(QStringLiteral("kick.com"))
            || host.contains(QStringLiteral("live.vkvideo.ru"))
            || host.contains(QStringLiteral("live.vkplay.ru"))
            || host.contains(QStringLiteral("vkplay.live"))
            || host.contains(QStringLiteral("goodgame.ru"));
    }

    bool isNasralUrl(const QString &url) const {
        for (const NasralStreamer &streamer : nasralStreamers()) {
            if (streamer.urls.contains(url)) return true;
        }
        return false;
    }

    bool platformIsLive(const QString &url) const {
        const ChannelMeta meta = metadata_.value(url);
        return streamlinkSupports(url) && meta.statusKnown && meta.isLive;
    }

    bool nasralStreamerIsLive(const NasralStreamer &streamer) const {
        for (const QString &url : streamer.urls) {
            if (platformIsLive(url)) return true;
        }
        return false;
    }

    QPixmap nasralAvatar(const NasralStreamer &streamer) const {
        for (const QString &url : streamer.urls) {
            const ChannelMeta meta = metadata_.value(url);
            if (!meta.avatar36.isNull()) return meta.avatar36;
            if (!meta.avatar32.isNull()) return meta.avatar32;
        }
        return {};
    }

    void updateNasralHeader() {
        if (!nasralHeader_) return;
        const QPixmap eventImage(QStringLiteral(":/event-nasral.png"));
        if (sidebarCollapsed_) {
            nasralHeader_->setText(QStringLiteral("N"));
            nasralHeader_->setFixedHeight(46);
            nasralHeader_->setIcon(QIcon(eventImage.scaled(25, 30, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
            nasralHeader_->setIconSize(QSize(25, 30));
            nasralHeader_->setStyleSheet(QStringLiteral("QPushButton#nasralHeader { text-align: center; background: #242129; border: 1px solid #3b3347; border-radius: 7px; padding: 2px; color: #efeff1; font-size: 9px; font-weight: 800; } QPushButton#nasralHeader:hover { background: #30283a; border-color: #9147ff; }"));
            nasralHeader_->setToolTip(QStringLiteral("NASRAL — игровой ивент"));
        } else {
            nasralHeader_->setText(QStringLiteral("NASRAL"));
            nasralHeader_->setFixedHeight(64);
            nasralHeader_->setIcon(QIcon(eventImage.scaled(58, 46, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
            nasralHeader_->setIconSize(QSize(58, 46));
            nasralHeader_->setStyleSheet(QStringLiteral("QPushButton#nasralHeader { text-align: left; background: #242129; border: 1px solid #3b3347; border-radius: 7px; padding: 5px 9px; color: #efeff1; font-size: 13px; font-weight: 700; } QPushButton#nasralHeader:hover { background: #30283a; border-color: #9147ff; }"));
            nasralHeader_->setToolTip(QStringLiteral("Игровой ивент NASRAL"));
        }
        if (nasralPanel_) nasralPanel_->setVisible(nasralExpanded_);
        if (channelContainer_) channelContainer_->updateGeometry();
    }

    void updateNasralLoadingIndicators() {
        for (auto it = nasralCardWidgets_.begin(); it != nasralCardWidgets_.end(); ++it) {
            if (it->spinner) it->spinner->setRunning(it.key() == nasralCurrentStreamer_ && nasralQueueRunning_);
        }
    }

    QString nasralStreamerForUrl(const QString &url) const {
        for (const NasralStreamer &streamer : nasralStreamers()) {
            if (streamer.urls.contains(url)) return streamer.name;
        }
        return {};
    }

    void refreshNasralStatuses() {
        if (closing_ || nasralQueueRunning_) return;
        nasralStatusQueue_.clear();
        nasralPendingByStreamer_.clear();

        for (const NasralStreamer &streamer : nasralStreamers()) {
            int pending = 0;
            for (const QString &url : streamer.urls) {
                if (!streamlinkSupports(url)) continue;
                nasralStatusQueue_.enqueue(url);
                ++pending;
                ChannelMeta cached = metadata_.value(url);
                cached.name = parseChannelName(url);
                loadCachedAvatar(url, cached);
                if (!cached.avatar32.isNull()) metadata_.insert(url, cached);
            }
            if (pending > 0) nasralPendingByStreamer_.insert(streamer.name, pending);
        }

        nasralQueueRunning_ = !nasralStatusQueue_.isEmpty();
        nasralCurrentUrl_.clear();
        nasralCurrentStreamer_.clear();
        populateNasral();
        updateNasralLoadingIndicators();
        if (nasralQueueRunning_) QTimer::singleShot(120, this, [this] { processNextNasralStatusCheck(); });
    }

    void processNextNasralStatusCheck() {
        if (closing_ || !nasralQueueRunning_ || !nasralCurrentUrl_.isEmpty()) return;
        if (nasralStatusQueue_.isEmpty()) {
            nasralQueueRunning_ = false;
            nasralCurrentStreamer_.clear();
            updateNasralLoadingIndicators();
            return;
        }

        const QString url = nasralStatusQueue_.dequeue();
        const QString streamer = nasralStreamerForUrl(url);
        if (streamer.isEmpty()) {
            QTimer::singleShot(0, this, [this] { processNextNasralStatusCheck(); });
            return;
        }

        nasralCurrentUrl_ = url;
        nasralCurrentStreamer_ = streamer;
        ChannelMeta pendingMeta = metadata_.value(url);
        pendingMeta.name = parseChannelName(url);
        pendingMeta.statusKnown = false;
        pendingMeta.isLive = false;
        metadata_.insert(url, pendingMeta);
        updateNasralLoadingIndicators();
        updateNasralCardForUrl(url);

        const QString host = QUrl(url).host().toLower();
        if (host.contains(QStringLiteral("twitch.tv")) || host.contains(QStringLiteral("kick.com"))) {
            requestMetadata(url);
            QTimer::singleShot(22000, this, [this, url] {
                if (nasralCurrentUrl_ != url || closing_) return;
                metadataInflight_.remove(url);
                applyStreamlinkStatus(url, false);
            });
        } else {
            requestStreamlinkStatus(url);
        }
    }

    void completeNasralStatusCheck(const QString &url) {
        if (nasralCurrentUrl_ != url) return;
        const QString streamer = nasralCurrentStreamer_;
        nasralCurrentUrl_.clear();
        nasralCurrentStreamer_.clear();
        const int pending = nasralPendingByStreamer_.value(streamer, 0) - 1;
        if (pending <= 0) nasralPendingByStreamer_.remove(streamer);
        else nasralPendingByStreamer_.insert(streamer, pending);
        updateNasralLoadingIndicators();
        QTimer::singleShot(180, this, [this] { processNextNasralStatusCheck(); });
    }

    void createNasralCard(const NasralStreamer &streamer) {
        auto *personCard = new HoverFrame(nasralPanel_);
        personCard->setObjectName(QStringLiteral("nasralPerson"));
        personCard->setFixedHeight(48);
        personCard->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        personCard->setStyleSheet(QStringLiteral("QFrame#nasralPerson { background: #202024; border: 1px solid #303036; border-radius: 6px; }"));
        auto *personLayout = new QHBoxLayout(personCard);
        personLayout->setContentsMargins(7, 4, 6, 4);
        personLayout->setSpacing(5);

        NasralCardWidgets widgets;
        widgets.card = personCard;
        widgets.avatar = new QLabel(personCard);
        widgets.avatar->setFixedSize(32, 32);
        widgets.avatar->setAlignment(Qt::AlignCenter);
        widgets.avatar->setAttribute(Qt::WA_TransparentForMouseEvents);
        personLayout->addWidget(widgets.avatar);
        widgets.spinner = new RoundSpinner(widgets.avatar);
        widgets.spinner->move(17, 17);
        personCard->watchWidget(widgets.avatar);

        widgets.name = new ElidedLabel(personCard);
        widgets.name->setMinimumWidth(0);
        widgets.name->setFullText(streamer.name);
        personLayout->addWidget(widgets.name, 1);
        personCard->watchWidget(widgets.name);

        widgets.quality = new QComboBox(personCard);
        widgets.quality->setObjectName(QStringLiteral("cardQuality"));
        widgets.quality->addItems(QUALITIES);
        widgets.quality->setCurrentText(nasralQualities_.value(streamer.urls.first(), QStringLiteral("best")));
        widgets.quality->setFixedSize(56, 20);
        widgets.quality->setFocusPolicy(Qt::NoFocus);
        widgets.quality->setCursor(Qt::PointingHandCursor);
        widgets.quality->view()->setMinimumWidth(110);
        personCard->setPopupWidget(widgets.quality->view());
        personCard->watchWidget(widgets.quality->view());
        widgets.quality->setToolTip(QStringLiteral("Качество потока"));
        widgets.quality->hide();
        connect(widgets.quality, &QComboBox::currentTextChanged, this, [this, urls = streamer.urls](const QString &value) {
            for (const QString &url : urls) nasralQualities_.insert(url, value);
        });
        personLayout->addWidget(widgets.quality);
        personCard->watchWidget(widgets.quality);

        for (const QString &url : streamer.urls) {
            auto *platformButton = new QPushButton(personCard);
            platformButton->setObjectName(QStringLiteral("nasralPlatform"));
            platformButton->setFocusPolicy(Qt::NoFocus);
            platformButton->setFixedSize(url.contains(QStringLiteral("goodgame.ru"), Qt::CaseInsensitive) ? 38 : 30, 24);
            platformButton->setIconSize(QSize(28, 18));
            platformButton->hide();
            connect(platformButton, &QPushButton::clicked, this, [this, url, quality = widgets.quality] {
                if (platformIsLive(url)) startStream(url, quality->currentText());
            });
            personLayout->addWidget(platformButton);
            personCard->watchWidget(platformButton);
            widgets.platformButtons.insert(url, platformButton);
        }

        connect(personCard, &HoverFrame::hoverChanged, this, [this, name = streamer.name](bool hovered) {
            auto it = nasralCardWidgets_.find(name);
            if (it == nasralCardWidgets_.end()) return;
            const NasralStreamer *source = nullptr;
            for (const NasralStreamer &candidate : nasralStreamers()) {
                if (candidate.name == name) {
                    source = &candidate;
                    break;
                }
            }
            if (!source) return;
            const bool anyLive = nasralStreamerIsLive(*source);
            const bool showControls = hovered && !sidebarCollapsed_;
            if (it->quality) it->quality->setVisible(showControls && anyLive);
            for (auto button = it->platformButtons.begin(); button != it->platformButtons.end(); ++button) {
                if (button.value()) button.value()->setVisible(showControls);
            }
        });

        nasralCardWidgets_.insert(streamer.name, widgets);
        nasralLayout_->addWidget(personCard);
    }

    void updateNasralCard(const NasralStreamer &streamer) {
        auto it = nasralCardWidgets_.find(streamer.name);
        if (it == nasralCardWidgets_.end()) return;
        const bool anyLive = nasralStreamerIsLive(streamer);
        const bool compact = sidebarCollapsed_;
        const bool hovered = it->card->isHovered() && !compact;
        const QPixmap avatarPixmap = nasralAvatar(streamer);
        it->card->setFixedHeight(compact ? 42 : 48);
        if (auto *layout = qobject_cast<QHBoxLayout *>(it->card->layout())) {
            layout->setContentsMargins(compact ? 3 : 7, 4, compact ? 3 : 6, 4);
            layout->setAlignment(compact ? Qt::AlignCenter : Qt::AlignVCenter);
        }
        it->name->setVisible(!compact);
        it->avatar->setStyleSheet(QStringLiteral("background: #2a2a2e; border: 2px solid %1; border-radius: 16px; color: #c5c5ce; font-size: 12px; font-weight: 700;")
            .arg(anyLive ? QStringLiteral("#22c55e") : QStringLiteral("#414149")));
        if (!avatarPixmap.isNull()) {
            const QPixmap displayAvatar = anyLive ? avatarPixmap : grayscalePixmap(avatarPixmap);
            it->avatar->setPixmap(displayAvatar.scaled(28, 28, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            it->avatar->setText({});
        } else {
            it->avatar->setPixmap({});
            it->avatar->setText(streamer.name.left(1).toUpper());
        }
        it->name->setStyleSheet(QStringLiteral("background: transparent; color: %1; font-size: 11px; font-weight: 600;")
            .arg(anyLive ? QStringLiteral("#efeff1") : QStringLiteral("#92929d")));
        it->quality->setEnabled(anyLive);
        it->quality->setCursor(anyLive ? Qt::PointingHandCursor : Qt::ArrowCursor);
        it->quality->setVisible(hovered && anyLive);
        for (const QString &url : streamer.urls) {
            QPushButton *button = it->platformButtons.value(url, nullptr);
            if (!button) continue;
            const bool live = platformIsLive(url);
            button->setEnabled(live);
            button->setCursor(live ? Qt::PointingHandCursor : Qt::ArrowCursor);
            button->setIcon(platformIcon(url, live));
            button->setToolTip(live
                ? platformLabel(url) + QStringLiteral(" — эфир идёт")
                : platformLabel(url) + QStringLiteral(" — сейчас не в эфире"));
            button->setStyleSheet(QStringLiteral(
                "QPushButton#nasralPlatform { background: #1b1b20; border: 1px solid %1; border-radius: 5px; padding: 0; }"
                "QPushButton#nasralPlatform:enabled:hover { background: #294333; border-color: #4ade80; }"
                "QPushButton#nasralPlatform:disabled { background: #1b1b20; border: 1px solid #36363d; }")
                .arg(live ? QStringLiteral("#22c55e") : QStringLiteral("#36363d")));
            button->setVisible(hovered);
        }
        if (it->spinner) it->spinner->setRunning(streamer.name == nasralCurrentStreamer_ && nasralQueueRunning_);
    }

    void updateNasralCardForUrl(const QString &url, bool resort = false) {
        const QString name = nasralStreamerForUrl(url);
        for (const NasralStreamer &streamer : nasralStreamers()) {
            if (streamer.name == name) {
                if (!nasralCardWidgets_.contains(streamer.name)) createNasralCard(streamer);
                updateNasralCard(streamer);
                if (resort) reorderNasralCards();
                return;
            }
        }
    }

    void reorderNasralCards() {
        if (!nasralExpanded_) return;
        QVector<NasralStreamer> eventStreamers = nasralStreamers();
        std::stable_sort(eventStreamers.begin(), eventStreamers.end(), [this](const NasralStreamer &a, const NasralStreamer &b) {
            return nasralStreamerIsLive(a) && !nasralStreamerIsLive(b);
        });
        QStringList nextOrder;
        for (const NasralStreamer &streamer : eventStreamers) nextOrder.append(streamer.name);
        if (nextOrder == nasralCardOrder_) return;
        for (const QString &name : std::as_const(nasralCardOrder_)) {
            const auto it = nasralCardWidgets_.constFind(name);
            if (it != nasralCardWidgets_.cend() && it->card) nasralLayout_->removeWidget(it->card);
        }
        for (int i = 0; i < nextOrder.size(); ++i) {
            const auto it = nasralCardWidgets_.constFind(nextOrder.at(i));
            if (it != nasralCardWidgets_.cend() && it->card) nasralLayout_->insertWidget(i, it->card);
        }
        nasralCardOrder_ = nextOrder;
    }

    void populateNasral() {
        if (!nasralExpanded_) {
            nasralPanel_->hide();
            nasralPanel_->updateGeometry();
            channelContainer_->updateGeometry();
            return;
        }

        const QVector<NasralStreamer> eventStreamers = nasralStreamers();
        for (const NasralStreamer &streamer : eventStreamers) {
            if (!nasralCardWidgets_.contains(streamer.name)) createNasralCard(streamer);
            updateNasralCard(streamer);
        }
        reorderNasralCards();
        nasralPanel_->show();
        nasralPanel_->updateGeometry();
        channelContainer_->updateGeometry();
    }

    void populateChannels() {
        while (channelListLayout_->count()) {
            QLayoutItem *item = channelListLayout_->takeAt(0);
            if (item->widget()) {
                item->widget()->hide();
                item->widget()->deleteLater();
            }
            delete item;
        }
        channelCards_.clear();
        for (const ChannelEntry &entry : channels_) {
            auto *card = new ChannelCard(entry, channelListContainer_);
            connect(card, &ChannelCard::playRequested, this, [this](const QString &url) { startStream(url); });
            connect(card, &ChannelCard::deleteRequested, this, [this](const QString &url) { deleteChannel(url); });
            connect(card, &ChannelCard::qualityChanged, this, [this](const QString &url, const QString &quality) { onChannelQuality(url, quality); });
            if (currentUrl_ == entry.url) card->setActive(true);
            if (metadata_.contains(entry.url)) card->applyMetadata(metadata_.value(entry.url));
            if (sidebarCollapsed_) card->setCompact(true);
            channelListLayout_->addWidget(card);
            channelCards_.insert(entry.url, card);
        }
        channelListLayout_->addStretch(1);
        channelListContainer_->updateGeometry();
        channelContainer_->updateGeometry();
    }

    void deleteChannel(const QString &url) {
        channels_.erase(std::remove_if(channels_.begin(), channels_.end(), [&url](const ChannelEntry &entry) { return entry.url == url; }), channels_.end());
        saveChannels();
        metadata_.remove(url);
        metadataInflight_.remove(url);
        if (currentUrl_ == url) {
            currentUrl_.clear();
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

    void applyStreamlinkStatus(const QString &url, bool live) {
        if (closing_) return;
        const ChannelMeta oldMeta = metadata_.value(url);
        ChannelMeta meta = oldMeta;
        meta.name = parseChannelName(url);
        meta.statusKnown = true;
        meta.isLive = live;
        if (!live) {
            meta.title.clear();
            meta.category.clear();
        }
        metadata_.insert(url, meta);
        bool resorted = false;
        const bool configured = std::any_of(channels_.cbegin(), channels_.cend(), [&url](const ChannelEntry &entry) { return entry.url == url; });
        if (configured) {
            QStringList before;
            for (const ChannelEntry &entry : channels_) before.append(entry.url);
            std::stable_sort(channels_.begin(), channels_.end(), [this](const ChannelEntry &a, const ChannelEntry &b) {
                const ChannelMeta left = metadata_.value(a.url);
                const ChannelMeta right = metadata_.value(b.url);
                return left.statusKnown && left.isLive && !(right.statusKnown && right.isLive);
            });
            QStringList after;
            for (const ChannelEntry &entry : channels_) after.append(entry.url);
            if (before != after) {
                saveChannels();
                resorted = true;
            }
        }
        if (resorted) {
            populateChannels();
        } else if (channelCards_.contains(url)) {
            channelCards_.value(url)->applyMetadata(meta);
        }
        if (nasralExpanded_ && isNasralUrl(url)) updateNasralCardForUrl(url, !oldMeta.statusKnown || oldMeta.isLive != live);
        if (currentUrl_ == url) updateInfoBar();
        completeNasralStatusCheck(url);
    }

    void requestStreamlinkStatus(const QString &url) {
        if (closing_ || !streamlinkSupports(url) || nasralStatusProcesses_.contains(url)) return;
        const QString executable = findStreamlinkExecutable();
        if (executable.isEmpty()) {
            applyStreamlinkStatus(url, false);
            return;
        }
        auto *process = new QProcess(this);
        nasralStatusProcesses_.insert(url, process);
        process->setProgram(executable);
        process->setArguments({QStringLiteral("--json"), QStringLiteral("--loglevel"), QStringLiteral("none"), url});
        process->setProcessChannelMode(QProcess::SeparateChannels);
        auto complete = [this, url, process](bool live) {
            if (nasralStatusProcesses_.value(url) != process) return;
            nasralStatusProcesses_.remove(url);
            process->deleteLater();
            applyStreamlinkStatus(url, live);
        };
        connect(process, &QProcess::finished, this, [process, complete](int exitCode, QProcess::ExitStatus exitStatus) {
            const QJsonDocument document = QJsonDocument::fromJson(process->readAllStandardOutput());
            const QJsonObject streams = document.object().value(QStringLiteral("streams")).toObject();
            const bool live = exitCode == 0 && exitStatus == QProcess::NormalExit && !streams.isEmpty();
            complete(live);
        });
        connect(process, &QProcess::errorOccurred, this, [complete](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) complete(false);
        });
        QTimer::singleShot(18000, this, [this, url, process] {
            if (nasralStatusProcesses_.value(url) == process && process->state() != QProcess::NotRunning) process->kill();
        });
        process->start();
    }

    void refreshAllChannelStatuses() {
        if (closing_) return;
        for (const ChannelEntry &entry : channels_) requestMetadata(entry.url);
        if (nasralExpanded_) refreshNasralStatuses();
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
        updateNasralHeader();
        sidebarAnimation_->stop();
        sidebarAnimation_->setStartValue(sidebar_->width());
        sidebarAnimation_->setEndValue(sidebarCollapsed_ ? 64 : 280);
        sidebarAnimation_->start();
        if (nasralExpanded_) populateNasral();
        channelContainer_->updateGeometry();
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
        const bool kickImage = url.contains(QStringLiteral("files.kick.com/images/user/"), Qt::CaseInsensitive) || url.contains(QStringLiteral("unavatar.io/kick/"), Qt::CaseInsensitive);
        QNetworkRequest request{QUrl(url)};
        request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36"));
        request.setRawHeader("Accept", "image/avif,image/webp,image/apng,image/svg+xml,image/*,*/*;q=0.8");
        if (url.contains(QStringLiteral("files.kick.com"), Qt::CaseInsensitive)) {
            request.setRawHeader("Referer", "https://kick.com/");
            request.setRawHeader("Origin", "https://kick.com");
        }
        request.setTransferTimeout(10000);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        QNetworkReply *reply = network_->get(request);
        connect(reply, &QNetworkReply::finished, this, [this, reply, url, kickImage, callback = std::move(callback)]() mutable {
            QByteArray bytes;
            if (reply->error() == QNetworkReply::NoError) bytes = reply->readAll();
            reply->deleteLater();
            QPixmap testImage;
            const bool validImage = !bytes.isEmpty() && testImage.loadFromData(bytes);
            if (!kickImage || validImage) {
                callback(bytes);
                return;
            }
            const QString proxyUrl = QStringLiteral("https://images.weserv.nl/?url=%1&output=png")
                .arg(QString::fromLatin1(QUrl::toPercentEncoding(url)));
            QNetworkRequest proxyRequest{QUrl(proxyUrl)};
            proxyRequest.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36"));
            proxyRequest.setRawHeader("Accept", "image/png,image/*,*/*;q=0.8");
            proxyRequest.setTransferTimeout(12000);
            proxyRequest.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
            QNetworkReply *proxyReply = network_->get(proxyRequest);
            connect(proxyReply, &QNetworkReply::finished, this, [proxyReply, bytes, callback = std::move(callback)]() mutable {
                QByteArray proxyBytes;
                if (proxyReply->error() == QNetworkReply::NoError) proxyBytes = proxyReply->readAll();
                proxyReply->deleteLater();
                callback(proxyBytes.isEmpty() ? bytes : proxyBytes);
            });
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
                const QPixmap avatar32 = circularPixmap(bytes, 32);
                const QPixmap avatar36 = circularPixmap(bytes, 36);
                if (!avatar32.isNull() && !avatar36.isNull()) {
                    saveAvatarCache(url, meta, bytes);
                    meta.avatar32 = avatar32;
                    meta.avatar36 = avatar36;
                    meta.cachedAvatarUrl = meta.avatarUrl;
                    meta.avatarCacheFresh = true;
                }
            }
            const ChannelMeta oldMeta = metadata_.value(url);
            metadata_.insert(url, meta);
            metadataInflight_.remove(url);
            if (streamlinkSupports(url) && !meta.statusKnown) {
                QTimer::singleShot(0, this, [this, url] { requestStreamlinkStatus(url); });
            }
            bool resorted = false;
            if (meta.statusKnown) {
                const bool configured = std::any_of(channels_.cbegin(), channels_.cend(), [&url](const ChannelEntry &entry) { return entry.url == url; });
                if (configured) {
                    QStringList before;
                    for (const ChannelEntry &entry : channels_) before.append(entry.url);
                    std::stable_sort(channels_.begin(), channels_.end(), [this](const ChannelEntry &a, const ChannelEntry &b) {
                        const ChannelMeta left = metadata_.value(a.url);
                        const ChannelMeta right = metadata_.value(b.url);
                        return left.statusKnown && left.isLive && !(right.statusKnown && right.isLive);
                    });
                    QStringList after;
                    for (const ChannelEntry &entry : channels_) after.append(entry.url);
                    if (before != after) {
                        saveChannels();
                        resorted = true;
                    }
                }
            }
            if (resorted) {
                populateChannels();
            } else if (channelCards_.contains(url)) {
                channelCards_.value(url)->applyMetadata(meta);
            }
            if (nasralExpanded_ && isNasralUrl(url)) updateNasralCardForUrl(url, meta.statusKnown && (!oldMeta.statusKnown || oldMeta.isLive != meta.isLive));
            if (meta.statusKnown) completeNasralStatusCheck(url);
            if (currentUrl_ == url) updateInfoBar();
        };
        auto completeWithKickFallback = [this, url, meta, complete](const QByteArray &bytes) mutable {
            QPixmap image;
            const bool validImage = !bytes.isEmpty() && image.loadFromData(bytes);
            if (!validImage && url.contains(QStringLiteral("kick.com"), Qt::CaseInsensitive) && !meta.avatarUrl.contains(QStringLiteral("unavatar.io"), Qt::CaseInsensitive)) {
                const QString fallbackUrl = QStringLiteral("https://unavatar.io/kick/%1").arg(meta.name.toLower());
                requestBytes(fallbackUrl, complete);
                return;
            }
            complete(bytes);
        };
        const bool useCachedImage = meta.avatarCacheFresh && !meta.avatar32.isNull() && meta.avatarUrl == meta.cachedAvatarUrl;
        if (!meta.avatarUrl.isEmpty() && !useCachedImage) requestBytes(meta.avatarUrl, completeWithKickFallback);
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
        meta.statusKnown = false;
        finishMetadata(url, meta);
    }

    void requestMetadata(const QString &url) {
        if (url.isEmpty() || closing_ || metadataInflight_.contains(url)) return;
        metadataInflight_.insert(url);
        ChannelMeta meta = metadata_.value(url);
        meta.name = parseChannelName(url);
        loadCachedAvatar(url, meta);
        if (!meta.avatar32.isNull()) {
            ChannelMeta displayMeta = metadata_.value(url);
            displayMeta.name = meta.name;
            displayMeta.avatarUrl = meta.avatarUrl;
            displayMeta.cachedAvatarUrl = meta.cachedAvatarUrl;
            displayMeta.avatar32 = meta.avatar32;
            displayMeta.avatar36 = meta.avatar36;
            displayMeta.avatarCacheFresh = meta.avatarCacheFresh;
            metadata_.insert(url, displayMeta);
            if (channelCards_.contains(url)) channelCards_.value(url)->applyMetadata(displayMeta);
            if (currentUrl_ == url) updateInfoBar();
        }
        if (url.contains(QStringLiteral("twitch.tv"), Qt::CaseInsensitive) || url.contains(QStringLiteral("kick.com"), Qt::CaseInsensitive)) {
            meta.statusKnown = false;
            meta.isLive = false;
            meta.title.clear();
            meta.category.clear();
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
        request.setRawHeader("Accept-Language", "en-US,en;q=0.9");
        request.setRawHeader("Sec-Fetch-Dest", "document");
        request.setRawHeader("Sec-Fetch-Mode", "navigate");
        request.setRawHeader("Sec-Fetch-Site", "none");
        request.setTransferTimeout(12000);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        auto *reply = network_->get(request);
        connect(reply, &QNetworkReply::finished, this, [this, reply, url, meta]() mutable {
            if (closing_) { reply->deleteLater(); return; }
            QString html = QString::fromUtf8(reply->readAll());
            reply->deleteLater();
            html.replace(QStringLiteral("\\/"), QStringLiteral("/"));
            if (meta.avatarUrl.isEmpty()) {
                const QRegularExpression ogImage(
                    QStringLiteral("<meta\\b(?=[^>]*(?:property|name)\\s*=\\s*[\"'](?:og:image(?::secure_url)?|twitter:image)[\"'])(?=[^>]*content\\s*=\\s*[\"']([^\"']+)[\"'])[^>]*>"),
                    QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption
                );
                const QRegularExpressionMatch match = ogImage.match(html);
                if (match.hasMatch()) meta.avatarUrl = match.captured(1).trimmed().replace(QStringLiteral("&amp;"), QStringLiteral("&"));
            }
            if (meta.avatarUrl.isEmpty()) {
                const QRegularExpression kickImage(QStringLiteral("(?:https?:)?//files\\.kick\\.com/images/user/[^\\s\"'<>\\\\]+"), QRegularExpression::CaseInsensitiveOption);
                const QRegularExpressionMatch match = kickImage.match(html);
                if (match.hasMatch()) meta.avatarUrl = match.captured(0).trimmed();
            }
            if (meta.avatarUrl.startsWith(QStringLiteral("//"))) meta.avatarUrl.prepend(QStringLiteral("https:"));
            meta.avatarUrl.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
            if (meta.avatarUrl.isEmpty()) meta.avatarUrl = QStringLiteral("https://unavatar.io/kick/%1").arg(meta.name.toLower());
            finishMetadata(url, meta);
        });
    }

    void fetchKick(const QString &url, ChannelMeta meta, bool fallback) {
        const QString endpoint = QStringLiteral("https://kick.com/api/v%1/channels/%2").arg(fallback ? 1 : 2).arg(meta.name);
        QNetworkRequest request{QUrl(endpoint)};
        request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36"));
        request.setRawHeader("Accept", "application/json");
        request.setRawHeader("Accept-Language", "en-US,en;q=0.9");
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
            const QJsonObject channel = root.value(QStringLiteral("channel")).toObject();
            const QJsonObject data = root.value(QStringLiteral("data")).toObject();
            QJsonObject user = root.value(QStringLiteral("user")).toObject();
            if (user.isEmpty()) user = channel.value(QStringLiteral("user")).toObject();
            if (user.isEmpty()) user = channel.value(QStringLiteral("broadcaster_user")).toObject();
            if (user.isEmpty()) user = root.value(QStringLiteral("broadcaster_user")).toObject();
            if (user.isEmpty()) user = data.value(QStringLiteral("user")).toObject();
            auto extractAvatar = [](const QJsonObject &object) {
                const QStringList keys = {
                    QStringLiteral("profile_pic"), QStringLiteral("profilepic"), QStringLiteral("profile_pic_url"),
                    QStringLiteral("profile_picture"), QStringLiteral("profilePicture"), QStringLiteral("avatar"),
                    QStringLiteral("avatar_url")
                };
                for (const QString &key : keys) {
                    const QString value = object.value(key).toString().trimmed();
                    if (!value.isEmpty()) return value;
                }
                return QString();
            };
            QString avatarUrl = extractAvatar(user);
            if (avatarUrl.isEmpty()) avatarUrl = extractAvatar(channel);
            if (avatarUrl.isEmpty()) avatarUrl = extractAvatar(root);
            if (avatarUrl.isEmpty()) avatarUrl = extractAvatar(data);
            if (!avatarUrl.isEmpty()) meta.avatarUrl = avatarUrl;
            if (meta.avatarUrl.startsWith(QStringLiteral("//"))) meta.avatarUrl.prepend(QStringLiteral("https:"));
            QJsonObject live = root.value(QStringLiteral("livestream")).toObject();
            if (live.isEmpty()) live = channel.value(QStringLiteral("livestream")).toObject();
            if (live.isEmpty()) live = data.value(QStringLiteral("livestream")).toObject();
            if (root.contains(QStringLiteral("livestream")) || root.contains(QStringLiteral("user")) || channel.contains(QStringLiteral("livestream")) || !user.isEmpty()) {
                meta.statusKnown = true;
                meta.isLive = !live.isEmpty();
                meta.title = meta.isLive ? live.value(QStringLiteral("session_title")).toString() : QString();
                if (meta.title.isEmpty() && meta.isLive) meta.title = live.value(QStringLiteral("title")).toString();
                meta.category.clear();
                if (meta.isLive) {
                    const QJsonArray categories = live.value(QStringLiteral("categories")).toArray();
                    if (!categories.isEmpty()) meta.category = categories.first().toObject().value(QStringLiteral("name")).toString();
                    if (meta.category.isEmpty()) meta.category = live.value(QStringLiteral("category")).toObject().value(QStringLiteral("name")).toString();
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

    void startStream(const QString &url, const QString &qualityOverride = QString()) {
        if (closing_ || url.isEmpty()) return;
        const ChannelMeta streamStatus = metadata_.value(url);
        if (!streamStatus.statusKnown || !streamStatus.isLive) {
            if (url.contains(QStringLiteral("twitch.tv"), Qt::CaseInsensitive) || url.contains(QStringLiteral("kick.com"), Qt::CaseInsensitive)) requestMetadata(url);
            else requestStreamlinkStatus(url);
            return;
        }
        if (modalOpen_) closeAddModal();
        ++sessionId_;
        const int session = sessionId_;
        sessionToken_->store(session, std::memory_order_release);
        currentUrl_ = url;
        currentQuality_ = qualityOverride.trimmed().isEmpty() ? qualityForUrl(url) : qualityOverride.trimmed();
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
                    
                    if (modalOpen_) syncModalGeometry();
                });
            });
        }
        QTimer::singleShot(50, this, [this] {
            if (!fullscreenRestorePending_) {
                updateOverlayGeometry();
                
            }
        });
    }

    void updateOverlayGeometry() {
        if (!overlay_ || !videoFrame_) return;
        if (modalOpen_ || isMinimized() || !isVisible() || videoFrame_->width() <= 0 || videoFrame_->height() <= 0) {
            if (overlay_->isVisible()) overlay_->hide();
            return;
        }
        if (overlay_->geometry() != videoFrame_->rect()) overlay_->setGeometry(videoFrame_->rect());
        if (!overlay_->isVisible()) overlay_->show();
        overlay_->raise();
    }

    void showPauseBadge() {
        if (modalOpen_ || !overlay_ || !playbackStarted_) return;
        overlay_->showBadge(SVG_PAUSE, true);
        overlay_->raise();
    }

    void showPlayFade() {
        if (modalOpen_ || !overlay_ || !playbackStarted_) return;
        overlay_->showBadge(SVG_PLAY, false, 450);
        overlay_->raise();
    }

    void hideBadge() {
        if (overlay_) overlay_->clearBadge();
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
    bool nasralExpanded_ = false;
    QHash<QString, QProcess *> nasralStatusProcesses_;
    QHash<QString, QString> nasralQualities_;
    QHash<QString, NasralCardWidgets> nasralCardWidgets_;
    QQueue<QString> nasralStatusQueue_;
    QHash<QString, int> nasralPendingByStreamer_;
    QString nasralCurrentUrl_;
    QString nasralCurrentStreamer_;
    bool nasralQueueRunning_ = false;
    QStringList nasralCardOrder_;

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
    QPushButton *nasralHeader_ = nullptr;
    QWidget *nasralPanel_ = nullptr;
    QVBoxLayout *nasralLayout_ = nullptr;
    QWidget *channelListContainer_ = nullptr;
    QVBoxLayout *channelListLayout_ = nullptr;
    QWidget *mainArea_ = nullptr;
    QWidget *videoContainer_ = nullptr;
    QFrame *videoFrame_ = nullptr;
    QWidget *infoBar_ = nullptr;
    QLabel *infoAvatar_ = nullptr;
    ElidedLabel *infoTitle_ = nullptr;
    QLabel *infoName_ = nullptr;
    QLabel *infoSeparator_ = nullptr;
    QLabel *infoCategory_ = nullptr;
    QWidget *controlBar_ = nullptr;
    QPushButton *playButton_ = nullptr;
    QPushButton *volumeButton_ = nullptr;
    QSlider *volumeSlider_ = nullptr;
    QPushButton *fullscreenButton_ = nullptr;
    VideoOverlay *overlay_ = nullptr;
    AddChannelModal *modal_ = nullptr;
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
