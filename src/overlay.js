const invoke = window.__TAURI__.core.invoke;
const listen = window.__TAURI__.event.listen;
const emit = window.__TAURI__.event.emit;
const $ = id => document.getElementById(id);
let lastVolume = 80;
let clickTimer = 0;
let leaveTimer = 0;
let currentVolume = 80;
let wasPaused = false;
let pauseFadeTimer = 0;
let currentChatUrl = "";
let overlayNotificationTimer = 0;
let overlayNotificationUrl = "";
let currentQuality = "best";
const playerIcons = {
  play: '<svg viewBox="0 0 24 24" aria-hidden="true"><path class="icon-fill" d="M7 4.8a1 1 0 0 1 1.5-.86l11 7.2a1 1 0 0 1 0 1.72l-11 7.2A1 1 0 0 1 7 19.2z"/></svg>',
  pause: '<svg viewBox="0 0 24 24" aria-hidden="true"><path class="icon-fill" d="M6 5.5A1.5 1.5 0 0 1 7.5 4h2A1.5 1.5 0 0 1 11 5.5v13a1.5 1.5 0 0 1-1.5 1.5h-2A1.5 1.5 0 0 1 6 18.5zM14 5.5A1.5 1.5 0 0 1 15.5 4h2A1.5 1.5 0 0 1 19 5.5v13a1.5 1.5 0 0 1-1.5 1.5h-2a1.5 1.5 0 0 1-1.5-1.5z"/></svg>',
  mute: '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M4 9v6h4l5 4V5L8 9z"/><path d="m17 9 5 6m0-6-5 6"/></svg>',
  low: '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M4 9v6h4l5 4V5L8 9z"/><path d="M16 9a5 5 0 0 1 0 6"/></svg>',
  medium: '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M4 9v6h4l5 4V5L8 9z"/><path d="M16 9c1.8 1.8 1.8 4.2 0 6"/></svg>',
  high: '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M4 9v6h4l5 4V5L8 9z"/><path d="M16 9c1.8 1.8 1.8 4.2 0 6M18.5 6.5c3.5 3.5 3.5 7.5 0 11"/></svg>',
  fullscreen: '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M8 3H3v5m13-5h5v5M3 16v5h5m13-5v5h-5"/></svg>',
  exitFullscreen: '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M9 3v6H3m18 0h-6V3M3 15h6v6m6 0v-6h6"/></svg>'
};
function setPlayerIcon(id, markup) {
  $(id).innerHTML = markup;
}
function setVolumeIcon(value) {
  const icon = value <= 0 ? playerIcons.mute : value <= 33 ? playerIcons.low : value <= 66 ? playerIcons.medium : playerIcons.high;
  setPlayerIcon("overlay-volume-icon", icon);
  $("overlay-mute").setAttribute("aria-label", value <= 0 ? "Включить звук" : "Выключить звук");
}
function updateVolume(value) {
  currentVolume = Math.max(0, Math.min(100, Number(value) || 0));
  if (currentVolume > 0) lastVolume = currentVolume;
  $("overlay-volume").value = String(currentVolume);
  $("overlay-volume").style.setProperty("--volume-fill", currentVolume + "%");
  $("overlay-volume-value").textContent = currentVolume + "%";
  setVolumeIcon(currentVolume);
}
async function applyVolume(value) {
  updateVolume(value);
  try { await invoke("set_volume", {value:currentVolume}); } catch {}
}
function setPaused(paused) {
  setPlayerIcon("overlay-play-icon", paused ? playerIcons.play : playerIcons.pause);
  $("overlay-play").setAttribute("aria-label", paused ? "Продолжить" : "Пауза");
  const indicator = $("overlay-center-indicator");
  if (pauseFadeTimer) clearTimeout(pauseFadeTimer);
  indicator.classList.remove("fade-out", "visible");
  if (paused) {
    indicator.innerHTML = playerIcons.pause;
    indicator.classList.add("visible");
  } else if (wasPaused) {
    indicator.innerHTML = playerIcons.play;
    indicator.classList.add("visible");
    requestAnimationFrame(() => indicator.classList.add("fade-out"));
    pauseFadeTimer = setTimeout(() => indicator.classList.remove("visible", "fade-out"), 650);
  }
  wasPaused = paused;
}
function setFullscreen(fullscreen) {
  setPlayerIcon("overlay-fullscreen-icon", fullscreen ? playerIcons.exitFullscreen : playerIcons.fullscreen);
  $("overlay-fullscreen").setAttribute("aria-label", fullscreen ? "Выйти из полного экрана" : "Полный экран");
}
function showControls() {
  const root = $("overlay-root");
  if (root.classList.contains("loading")) return;
  if (leaveTimer) {
    clearTimeout(leaveTimer);
    leaveTimer = 0;
  }
  root.classList.add("hover-active");
}
function hideControls() {
  if (leaveTimer) clearTimeout(leaveTimer);
  leaveTimer = setTimeout(() => {
    $("overlay-root").classList.remove("hover-active");
    leaveTimer = 0;
  }, 120);
}
function updateInfo(info) {
  if (!info) return;
  currentChatUrl = info.chatUrl || "";
  $("overlay-chat").style.display = currentChatUrl ? "grid" : "none";
  const viewerCount = Number(info.viewerCount);
  $("overlay-viewers").textContent = info.viewerCount != null && Number.isFinite(viewerCount) && viewerCount >= 0
    ? "• " + new Intl.NumberFormat("ru-RU").format(viewerCount) + " зр."
    : "";
  $("overlay-title").textContent = info.title || info.name || "Без названия";
  $("overlay-name").textContent = info.name || "";
  $("overlay-platform").textContent = info.platform || "";
  $("overlay-category").textContent = info.category ? "• " + info.category : "";
  $("overlay-timer").textContent = info.liveDuration ? "• " + info.liveDuration : "";
  $("overlay-timer").style.display = info.liveDuration ? "" : "none";
  $("overlay-separator").style.display = info.platform ? "" : "none";
  $("overlay-live").style.display = info.isLive ? "inline-flex" : "none";
  $("overlay-live").disabled = !info.isLive;
  $("overlay-live").title = "Перейти к ближайшему доступному сегменту эфира";
  $("overlay-live").disabled = !info.isLive;
  $("overlay-live").lastChild.textContent = "LIVE";
  $("overlay-live").classList.remove("busy");
}
$("overlay-root").addEventListener("pointermove", showControls);
$("overlay-root").addEventListener("pointerenter", showControls);
$("overlay-root").addEventListener("pointerleave", hideControls);
$("overlay-root").addEventListener("mousemove", showControls);
$("overlay-root").addEventListener("mouseenter", showControls);
$("overlay-root").addEventListener("mouseleave", hideControls);
document.addEventListener("pointermove", showControls, {passive:true});
window.addEventListener("mousemove", showControls, {passive:true});
$("overlay-root").addEventListener("click", event => {
  if (event.target !== $("overlay-root")) return;
});
$("overlay-root").addEventListener("dblclick", event => {
  if (event.target.closest("button,select,input,.overlay-controls,.overlay-top")) return;
  if (clickTimer) clearTimeout(clickTimer);
  clickTimer = 0;
  emit("player-overlay-toggle-fullscreen").catch(() => {});
});
$("overlay-live").addEventListener("click", async event => {
  event.preventDefault();
  event.stopPropagation();
  const button = $("overlay-live");
  if (button.disabled) return;
  button.disabled = true;
  button.classList.add("busy");
  button.lastChild.textContent = "ПЕРЕХОД…";
  try {
    await emit("player-overlay-go-live");
  } catch {
    button.disabled = false;
    button.classList.remove("busy");
    button.lastChild.textContent = "LIVE";
  }
  showControls();
});
$("overlay-center-indicator").addEventListener("click", event => {
  event.stopPropagation();
  emit("player-overlay-toggle-pause").catch(() => {});
});
$("overlay-play").addEventListener("click", event => {
  event.preventDefault();
  event.stopPropagation();
  emit("player-overlay-toggle-pause").catch(() => {});
  showControls();
});
$("overlay-chat").addEventListener("click", async event => {
  event.stopPropagation();
  if (!currentChatUrl) return;
  try { await invoke("open_external", {url:currentChatUrl}); } catch {}
  showControls();
});
$("overlay-fullscreen").addEventListener("click", event => {
  event.stopPropagation();
  emit("player-overlay-toggle-fullscreen").catch(() => {});
  showControls();
});
$("overlay-mute").addEventListener("click", async event => {
  event.stopPropagation();
  await applyVolume(currentVolume > 0 ? 0 : lastVolume || 80);
  showControls();
});
$("overlay-volume").addEventListener("pointerdown", event => event.stopPropagation());
$("overlay-volume").addEventListener("click", event => event.stopPropagation());
$("overlay-volume").addEventListener("input", event => {
  event.stopPropagation();
  applyVolume(Number(event.target.value));
  showControls();
});
function updateQualityMenu(quality) {
  currentQuality = quality || "best";
  for (const option of document.querySelectorAll(".overlay-quality-option")) {
    const selected = option.dataset.quality === currentQuality;
    option.classList.toggle("selected", selected);
    option.setAttribute("aria-checked", String(selected));
  }
}
function closeQualityMenu() {
  $("overlay-quality-menu").classList.remove("visible");
  $("overlay-settings-button").setAttribute("aria-expanded", "false");
}
$("overlay-settings-button").addEventListener("click", event => {
  event.stopPropagation();
  const menu = $("overlay-quality-menu");
  const opening = !menu.classList.contains("visible");
  menu.classList.toggle("visible", opening);
  $("overlay-settings-button").setAttribute("aria-expanded", String(opening));
  showControls();
});
$("overlay-quality-menu").addEventListener("click", async event => {
  event.stopPropagation();
  const option = event.target.closest("[data-quality]");
  if (!option) return;
  const quality = option.dataset.quality;
  updateQualityMenu(quality);
  closeQualityMenu();
  try {
    await invoke("set_global_quality", {quality});
    emit("player-overlay-quality-changed", quality).catch(() => {});
  } catch {}
  showControls();
});
document.addEventListener("pointerdown", event => {
  if (!event.target.closest(".overlay-settings")) closeQualityMenu();
}, true);
document.addEventListener("keydown", event => {
  if (event.key === "Escape") closeQualityMenu();
});
function hideOverlayNotification() {
  $("overlay-notification").classList.remove("visible");
  if (overlayNotificationTimer) clearTimeout(overlayNotificationTimer);
  overlayNotificationTimer = 0;
  overlayNotificationUrl = "";
}
function showOverlayNotification(payload) {
  if (!payload || !payload.url) return;
  overlayNotificationUrl = payload.url;
  $("overlay-notification-name").textContent = payload.name || "Стример";
  $("overlay-notification-platform").textContent = payload.platform || "Прямой эфир начался";
  $("overlay-notification").classList.remove("visible");
  void $("overlay-notification").offsetWidth;
  $("overlay-notification").classList.add("visible");
  if (overlayNotificationTimer) clearTimeout(overlayNotificationTimer);
  overlayNotificationTimer = setTimeout(hideOverlayNotification, 10000);
}
$("overlay-notification-connect").addEventListener("click", event => {
  event.stopPropagation();
  const url = overlayNotificationUrl;
  hideOverlayNotification();
  if (url) emit("player-overlay-connect-notification", {url}).catch(() => {});
});
$("overlay-notification-close").addEventListener("click", event => {
  event.stopPropagation();
  hideOverlayNotification();
  emit("player-overlay-notification-dismissed").catch(() => {});
});
listen("player-overlay-hide-notification", hideOverlayNotification);
listen("stream-notification", event => showOverlayNotification(event.payload));
const loadingListenerReady = listen("player-overlay-loading", event => {
  const payload = event.payload || {};
  const root = $("overlay-root");
  root.classList.toggle("loading", !!payload.visible);
  if (payload.visible) {
    $("overlay-loading-title").textContent = payload.message || "Подключение к потоку…";
    $("overlay-loading-detail").textContent = payload.detail || "";
    $("overlay-loading-detail").style.display = payload.detail ? "block" : "none";
    root.classList.remove("hover-active");
    if (leaveTimer) {
      clearTimeout(leaveTimer);
      leaveTimer = 0;
    }
    closeQualityMenu();
  } else {
    root.classList.remove("hover-active");
  }
});
listen("player-overlay-info", event => updateInfo(event.payload));
listen("player-overlay-pause-state", event => setPaused(!!event.payload.paused));
listen("player-overlay-fullscreen-state", event => setFullscreen(!!event.payload.fullscreen));
listen("player-overlay-quality-state", event => updateQualityMenu(event.payload));
listen("player-overlay-live-status", event => {
  const button = $("overlay-live");
  const state = event.payload?.state;
  if (state === "loading") {
    button.disabled = true;
    button.classList.add("busy");
    button.lastChild.textContent = "ПЕРЕХОД…";
  } else {
    button.disabled = false;
    button.classList.remove("busy");
    button.lastChild.textContent = "LIVE";
  }
});
setPaused(false);
setFullscreen(false);
setVolumeIcon(80);
Promise.all([invoke("get_global_quality"), invoke("get_volume")]).then(([quality, volume]) => {
  updateQualityMenu(quality);
  updateVolume(volume);
}).catch(() => {});
document.addEventListener("contextmenu", event => event.preventDefault());
let snapshotRequestId = 0;
const snapshotListenerReady = listen("player-overlay-snapshot", async event => {
  const requestId = ++snapshotRequestId;
  const url = event.payload?.url || "";
  const layer = $("overlay-snapshot");
  if (!url) {
    layer.classList.remove("visible");
    layer.style.backgroundImage = "";
    return;
  }
  try {
    const dataUrl = await invoke("get_last_frame", {url});
    if (requestId !== snapshotRequestId) return;
    if (!dataUrl) {
      layer.classList.remove("visible");
      layer.style.backgroundImage = "";
      return;
    }
    const preview = new Image();
    preview.onload = () => {
      if (requestId !== snapshotRequestId) return;
      layer.style.backgroundImage = 'url("' + dataUrl + '")';
      layer.classList.add("visible");
    };
    preview.onerror = () => {
      if (requestId === snapshotRequestId) {
        layer.classList.remove("visible");
        layer.style.backgroundImage = "";
      }
    };
    preview.src = dataUrl;
  } catch {
    if (requestId === snapshotRequestId) {
      layer.classList.remove("visible");
      layer.style.backgroundImage = "";
    }
  }
});

Promise.all([snapshotListenerReady, loadingListenerReady]).then(() => emit("player-overlay-ready")).catch(() => {});
