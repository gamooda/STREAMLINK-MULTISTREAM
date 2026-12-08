const invoke = window.__TAURI__.core.invoke;
const listen = window.__TAURI__.event.listen;
const emit = window.__TAURI__.event.emit;
const $ = id => document.getElementById(id);
let lastVolume = 80;
let clickTimer = 0;
let leaveTimer = 0;
let currentVolume = 80;
const playerIcons = {
  play: '<svg viewBox="0 0 24 24" aria-hidden="true"><path class="icon-fill" d="M7 4.8a1 1 0 0 1 1.5-.86l11 7.2a1 1 0 0 1 0 1.72l-11 7.2A1 1 0 0 1 7 19.2z"/></svg>',
  pause: '<svg viewBox="0 0 24 24" aria-hidden="true"><path class="icon-fill" d="M6 5.5A1.5 1.5 0 0 1 7.5 4h2A1.5 1.5 0 0 1 11 5.5v13a1.5 1.5 0 0 1-1.5 1.5h-2A1.5 1.5 0 0 1 6 18.5zM14 5.5A1.5 1.5 0 0 1 15.5 4h2A1.5 1.5 0 0 1 19 5.5v13a1.5 1.5 0 0 1-1.5 1.5h-2a1.5 1.5 0 0 1-1.5-1.5z"/></svg>',
  mute: '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M4 9v6h4l5 4V5L8 9z"/><path d="m17 9 5 6m0-6-5 6"/></svg>',
  low: '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M4 9v6h4l5 4V5L8 9z"/><path d="M16 9a5 5 0 0 1 0 6"/></svg>',
  medium: '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M4 9v6h4l5 4V5L8 9z"/><path d="M16 8a6 6 0 0 1 0 8m3-11a10 10 0 0 1 0 14"/></svg>',
  high: '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M4 9v6h4l5 4V5L8 9z"/><path d="M16 7a7 7 0 0 1 0 10m3-13a11 11 0 0 1 0 16m3-19a15 15 0 0 1 0 22"/></svg>',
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
}
function setFullscreen(fullscreen) {
  setPlayerIcon("overlay-fullscreen-icon", fullscreen ? playerIcons.exitFullscreen : playerIcons.fullscreen);
  $("overlay-fullscreen").setAttribute("aria-label", fullscreen ? "Выйти из полного экрана" : "Полный экран");
}
function showControls() {
  if (leaveTimer) {
    clearTimeout(leaveTimer);
    leaveTimer = 0;
  }
  $("overlay-root").classList.add("hover-active");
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
  $("overlay-title").textContent = info.title || info.name || "Без названия";
  $("overlay-name").textContent = info.name || "";
  $("overlay-platform").textContent = info.platform || "";
  $("overlay-category").textContent = info.category ? "• " + info.category : "";
  $("overlay-separator").style.display = info.platform ? "" : "none";
  $("overlay-live").style.display = info.isLive ? "inline-flex" : "none";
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
  if (event.target.closest("button,select,input")) return;
  if (clickTimer) clearTimeout(clickTimer);
  clickTimer = setTimeout(() => {
    clickTimer = 0;
    emit("player-overlay-toggle-pause").catch(() => {});
  }, 500);
});
$("overlay-root").addEventListener("dblclick", event => {
  if (event.target.closest("button,select,input")) return;
  if (clickTimer) clearTimeout(clickTimer);
  clickTimer = 0;
  emit("player-overlay-toggle-fullscreen").catch(() => {});
});
$("overlay-play").addEventListener("click", event => {
  event.stopPropagation();
  emit("player-overlay-toggle-pause").catch(() => {});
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
$("overlay-volume").addEventListener("input", event => {
  applyVolume(Number(event.target.value));
  showControls();
});
$("overlay-quality").addEventListener("change", async event => {
  const quality = event.target.value;
  try {
    await invoke("set_global_quality", {quality});
    emit("player-overlay-quality-changed", quality).catch(() => {});
  } catch {}
  showControls();
});
listen("player-overlay-info", event => updateInfo(event.payload));
listen("player-overlay-pause-state", event => setPaused(!!event.payload.paused));
listen("player-overlay-fullscreen-state", event => setFullscreen(!!event.payload.fullscreen));
listen("player-overlay-quality-state", event => { $("overlay-quality").value = event.payload; });
setPaused(false);
setFullscreen(false);
setVolumeIcon(80);
Promise.all([invoke("get_global_quality"), invoke("get_volume")]).then(([quality, volume]) => {
  $("overlay-quality").value = quality;
  updateVolume(volume);
}).catch(() => {});
emit("player-overlay-ready").catch(() => {});
