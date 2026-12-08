const invoke = window.__TAURI__.core.invoke;
const listen = window.__TAURI__.event.listen;
const emit = window.__TAURI__.event.emit;
const $ = id => document.getElementById(id);
let lastVolume = 80;
let clickTimer = 0;
let leaveTimer = 0;
let currentVolume = 80;
function setVolumeIcon(value) {
  const icon = $("overlay-volume-icon");
  icon.className = "player-icon " + (value <= 0 ? "icon-mute" : value <= 33 ? "icon-volume-low" : value <= 66 ? "icon-volume-medium" : "icon-volume-high");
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
  $("overlay-play-icon").className = "player-icon " + (paused ? "icon-play" : "icon-pause");
  $("overlay-play").setAttribute("aria-label", paused ? "Продолжить" : "Пауза");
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
listen("player-overlay-fullscreen-state", event => {
  $("overlay-fullscreen-icon").className = "player-icon " + (event.payload.fullscreen ? "icon-exit-fullscreen" : "icon-fullscreen");
});
listen("player-overlay-quality-state", event => { $("overlay-quality").value = event.payload; });
Promise.all([invoke("get_global_quality"), invoke("get_volume")]).then(([quality, volume]) => {
  $("overlay-quality").value = quality;
  updateVolume(volume);
}).catch(() => {});
emit("player-overlay-ready").catch(() => {});
