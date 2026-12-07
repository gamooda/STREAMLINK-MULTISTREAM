const invoke = window.__TAURI__.core.invoke;
const listen = window.__TAURI__.event.listen;
const $ = (selector) => document.querySelector(selector);
const app = $("#app");
const nasralImage = "./event-nasral.png";
const qualities = ["best", "1080p60", "720p60", "480p30", "360p30", "160p30", "audio_only"];
const svgPaths = {
  play: "<path d='M8 5v14l11-7z'/>",
  pause: "<path d='M6 5h4v14H6zm8 0h4v14h-4z'/>",
  close: "<path d='M6 6l12 12M18 6L6 18'/>",
  chevron: "<path d='M7 9l5 5 5-5'/>",
  trash: "<path d='M4 7h16M9 7V4h6v3m3 0-1 13H7L6 7m4 3v7m4-7v7'/>",
  volume: "<path d='M3 9v6h4l5 5V4L7 9H3zm13.5 3c0-1.77-1.02-3.29-2.5-4.03v8.05c1.48-.73 2.5-2.25 2.5-4.02z'/>",
  mute: "<path d='M4 9v6h4l5 5V4L8 9H4zm12 1 5 5m0-5-5 5'/>",
  fullscreen: "<path d='M7 14H5v5h5v-2H7v-3zm-2-4h2V7h3V5H5v5zm12 7h-3v2h5v-5h-2v3zM14 5v2h3v3h2V5h-5z'/>",
  restore: "<rect x='8' y='8' width='11' height='11' rx='1'/><path d='M5 16V5h11'/>",
  add: "<path d='M12 5v14M5 12h14'/>"
};
const icon = (path, className = "") => `<svg class="${className}" viewBox="0 0 24 24" aria-hidden="true">${path}</svg>`;
let videoClickTimer = null;
let videoBadgeTimer = null;
const state = {
  channels: [],
  metadata: {},
  nasral: [],
  nasralLoading: {},
  nasralQualities: JSON.parse(localStorage.getItem("nasral-qualities") || "{}"),
  nasralExpanded: false,
  collapsed: localStorage.getItem("sidebar-collapsed") === "1",
  currentUrl: "",
  playback: "idle",
  paused: false,
  volume: 80,
  previousVolume: 80,
  muted: false,
  maximized: false,
  fullscreen: false,
  toastTimer: 0
};
const platformData = {
  twitch: { label: "Twitch", color: "#b28aff" },
  kick: { label: "Kick", color: "#53fc18" },
  vk: { label: "VK Video Live", color: "#4d9fff" },
  goodgame: { label: "GoodGame", color: "#ff955c" },
  wtv: { label: "W.TV", color: "#92929d" }
};
function platformKind(url) {
  const host = new URL(url).hostname.toLowerCase();
  if (host.includes("twitch.tv")) return "twitch";
  if (host.includes("kick.com")) return "kick";
  if (host.includes("vkvideo") || host.includes("vkplay")) return "vk";
  if (host.includes("goodgame.ru")) return "goodgame";
  if (host === "w.tv") return "wtv";
  return "wtv";
}
function platformSvg(url, live) {
  const type = platformKind(url);
  const color = live ? platformData[type].color : "#777781";
  if (type === "twitch") return `<svg viewBox="0 0 24 24"><path fill="${color}" d="M6 0 1.7 4.3v15.4h5.2V24l4.3-4.3h3.4L22.3 12V0H6zm14.6 11.1-3.4 3.5h-3.5l-3 3v-3H6.9V1.7h13.7v9.4zM11.6 4.7h1.7v5.2h-1.7zm4.7 0H18v5.2h-1.7z"/></svg>`;
  if (type === "kick") return `<svg viewBox="0 0 24 24"><path fill="${color}" d="M1.3 0h8v5.3H12V2.7h2.7V0h8v8H20v2.7h-2.7v2.6H20V16h2.7v8h-8v-2.7H12v-2.6H9.3V24h-8z"/></svg>`;
  if (type === "vk") return `<svg viewBox="0 0 48 48"><path fill="${live ? "#0077ff" : color}" d="M5 8a6 6 0 0 1 6-6h25a6 6 0 0 1 6 6v25a6 6 0 0 1-6 6H11a6 6 0 0 1-6-6z"/><path fill="${live ? "#ff365b" : color}" d="M11 4a6 6 0 0 1 6-6h25a6 6 0 0 1 6 6v25a6 6 0 0 1-6 6H17a6 6 0 0 1-6-6z"/><path fill="${live ? "#fff" : "#26262c"}" d="M21 12.5a2 2 0 0 1 3-1.73l10.5 6.06a2 2 0 0 1 0 3.46L24 26.35a2 2 0 0 1-3-1.73z"/></svg>`;
  if (type === "goodgame") return `<svg viewBox="0 0 43 19"><text x="1" y="15" fill="${color}" font-size="14" font-weight="900">GG</text></svg>`;
  return `<svg viewBox="0 0 32 24"><path fill="${color}" d="M1 3h5l4 15 5-12h4l5 12 4-15h4l-6 19h-5l-5-11-5 11H6z"/></svg>`;
}
function toast(message) {
  const node = $("#toast");
  node.textContent = message;
  node.classList.add("visible");
  clearTimeout(state.toastTimer);
  state.toastTimer = setTimeout(() => node.classList.remove("visible"), 3400);
}
function initials(name) {
  const value = (name || "?").trim();
  return [...value][0]?.toUpperCase() || "?";
}
function imageNode(meta, name, compact = false) {
  if (meta?.avatar_data) {
    const image = document.createElement("img");
    image.className = "avatar" + (meta.is_live ? " live" : " offline");
    image.src = meta.avatar_data;
    image.alt = "";
    return image;
  }
  const label = document.createElement("div");
  label.className = "avatar" + (meta?.is_live ? " live" : "");
  label.textContent = initials(name);
  return label;
}
function statusLabel(meta) {
  if (!meta?.status_known) return "Проверка эфира";
  if (!meta.is_live) return "Оффлайн";
  return meta.category?.trim() || "В эфире";
}
function renderChannelCard(entry) {
  const meta = state.metadata[entry.url] || {};
  const card = document.createElement("div");
  card.className = "channel-card" + (state.currentUrl === entry.url ? " active" : "");
  card.dataset.url = entry.url;
  card.title = `${entry.name}\n${statusLabel(meta)}`;
  card.append(imageNode(meta, entry.name));
  const copy = document.createElement("div");
  copy.className = "channel-copy";
  const name = document.createElement("div");
  name.className = "channel-name" + (meta.status_known && !meta.is_live ? " offline" : "");
  name.textContent = entry.name;
  const category = document.createElement("div");
  category.className = "channel-category";
  category.textContent = statusLabel(meta);
  copy.append(name, category);
  card.append(copy);
  const quality = document.createElement("select");
  quality.className = "channel-quality";
  quality.title = "Качество потока";
  for (const value of qualities) {
    const option = document.createElement("option");
    option.value = value;
    option.textContent = value;
    quality.append(option);
  }
  quality.value = entry.quality || "best";
  quality.addEventListener("change", async event => {
    event.stopPropagation();
    try {
      await invoke("set_channel_quality", { url: entry.url, quality: quality.value });
      entry.quality = quality.value;
      if (state.currentUrl === entry.url) startChannel(entry.url, quality.value);
    } catch (error) {
      toast(String(error));
    }
  });
  card.append(quality);
  const remove = document.createElement("button");
  remove.className = "channel-delete";
  remove.title = "Удалить канал";
  remove.innerHTML = icon(svgPaths.trash);
  remove.addEventListener("click", async event => {
    event.stopPropagation();
    try {
      await invoke("delete_channel", { url: entry.url });
      state.channels = state.channels.filter(channel => channel.url !== entry.url);
      delete state.metadata[entry.url];
      if (state.currentUrl === entry.url) {
        state.currentUrl = "";
        await invoke("stop_stream").catch(() => {});
        setPlaybackState({ state: "stopped" });
        renderInfo();
      }
      renderChannels();
    } catch (error) {
      toast(String(error));
    }
  });
  card.append(remove);
  card.addEventListener("click", () => {
    if (!meta.status_known || !meta.is_live) {
      toast("Канал сейчас не в эфире.");
      return;
    }
    startChannel(entry.url, entry.quality || "best");
  });
  return card;
}
function channelOrder() {
  return [...state.channels].sort((a, b) => {
    const liveA = !!state.metadata[a.url]?.is_live;
    const liveB = !!state.metadata[b.url]?.is_live;
    return Number(liveB) - Number(liveA);
  });
}
function renderChannels() {
  const list = $("#channel-list");
  list.replaceChildren();
  for (const entry of channelOrder()) list.append(renderChannelCard(entry));
}
function updateChannelCard(url) {
  const entry = state.channels.find(channel => channel.url === url);
  const list = $("#channel-list");
  if (!entry) return;
  const current = [...list.children].find(node => node.dataset.url === url);
  if (current) current.replaceWith(renderChannelCard(entry));
  else list.append(renderChannelCard(entry));
  const nodes = [...list.children];
  const order = channelOrder().map(channel => channel.url);
  nodes.sort((a, b) => order.indexOf(a.dataset.url) - order.indexOf(b.dataset.url));
  for (const node of nodes) list.append(node);
}
function renderNasralCard(streamer) {
  const card = document.createElement("div");
  card.className = "nasral-person";
  card.dataset.name = streamer.name;
  const avatarWrap = document.createElement("div");
  avatarWrap.className = "avatar-wrap";
  let avatarMeta = {};
  for (const url of streamer.urls) {
    const candidate = state.metadata[url];
    if (candidate?.avatar_data) { avatarMeta = candidate; break; }
  }
  avatarWrap.append(imageNode(avatarMeta, streamer.name));
  const spinner = document.createElement("div");
  spinner.className = "round-spinner" + (streamer.urls.some(url => state.nasralLoading[url]) ? " active" : "");
  avatarWrap.append(spinner);
  card.append(avatarWrap);
  const name = document.createElement("div");
  name.className = "nasral-name" + (streamerLive(streamer) ? "" : " offline");
  name.textContent = streamer.name;
  card.append(name);
  const quality = document.createElement("select");
  quality.className = "nasral-quality";
  for (const value of qualities) {
    const option = document.createElement("option");
    option.value = value;
    option.textContent = value;
    quality.append(option);
  }
  const chosen = streamer.urls.map(url => state.channels.find(channel => channel.url === url)?.quality || state.nasralQualities[url]).find(Boolean) || "best";
  quality.value = chosen;
  quality.addEventListener("change", async event => {
    event.stopPropagation();
    for (const url of streamer.urls) {
      state.nasralQualities[url] = quality.value;
      const channel = state.channels.find(item => item.url === url);
      if (channel) {
        channel.quality = quality.value;
        await invoke("set_channel_quality", { url, quality: quality.value }).catch(() => {});
      }
      if (state.currentUrl === url) startChannel(url, quality.value);
    }
    localStorage.setItem("nasral-qualities", JSON.stringify(state.nasralQualities));
  });
  card.append(quality);
  const platforms = document.createElement("div");
  platforms.className = "platforms";
  for (const url of streamer.urls) {
    const type = platformKind(url);
    const meta = state.metadata[url] || {};
    const live = !!meta.status_known && !!meta.is_live;
    const enabled = live && type !== "wtv";
    const button = document.createElement("button");
    button.className = "platform-button" + (type === "goodgame" ? " goodgame" : "");
    button.title = `${platformData[type].label}: ${live ? "эфир идёт" : "оффлайн или не поддерживается"}`;
    button.innerHTML = platformSvg(url, live);
    button.disabled = !enabled;
    button.addEventListener("click", event => {
      event.stopPropagation();
      if (enabled) startChannel(url, quality.value);
    });
    platforms.append(button);
  }
  card.append(platforms);
  return card;
}
function nasralOrder() {
  return [...state.nasral].sort((a, b) => Number(streamerLive(b)) - Number(streamerLive(a)));
}
function renderNasral() {
  const list = $("#nasral-list");
  list.replaceChildren();
  for (const streamer of nasralOrder()) list.append(renderNasralCard(streamer));
}
function reorderNasralCards() {
  const list = $("#nasral-list");
  const order = nasralOrder().map(streamer => streamer.name);
  const nodes = [...list.children];
  nodes.sort((a, b) => order.indexOf(a.dataset.name) - order.indexOf(b.dataset.name));
  for (const node of nodes) list.append(node);
}
function updateNasralCardForUrl(url) {
  if (!state.nasralExpanded) return;
  const streamer = state.nasral.find(item => item.urls.includes(url));
  if (!streamer) return;
  const list = $("#nasral-list");
  const current = [...list.children].find(node => node.dataset.name === streamer.name);
  if (current) current.replaceWith(renderNasralCard(streamer));
  else list.append(renderNasralCard(streamer));
  reorderNasralCards();
}
function updateNasralLoading(url) {
  const streamer = state.nasral.find(item => item.urls.includes(url));
  if (!streamer) return;
  const card = [...$("#nasral-list").children].find(node => node.dataset.name === streamer.name);
  if (!card) return;
  const spinner = card.querySelector(".round-spinner");
  if (spinner) spinner.classList.toggle("active", streamer.urls.some(item => state.nasralLoading[item]));
}
function streamerLive(streamer) {
  return streamer.urls.some(url => state.metadata[url]?.status_known && state.metadata[url]?.is_live);
}
function renderInfo() {
  const entry = state.channels.find(channel => channel.url === state.currentUrl);
  if (!entry) {
    $("#info-bar").hidden = true;
    return;
  }
  const meta = state.metadata[state.currentUrl] || {};
  $("#info-bar").hidden = false;
  $("#info-avatar").replaceWith(imageNode(meta, entry.name));
  const avatar = $("#info-bar .avatar");
  avatar.id = "info-avatar";
  avatar.classList.add("info-avatar");
  $("#info-stream-title").textContent = meta.is_live ? (meta.title || "Прямой эфир") : "Оффлайн";
  $("#info-name").textContent = entry.name;
  $("#info-category").textContent = meta.is_live ? (meta.category || "") : "";
  $("#info-separator").hidden = !meta.is_live || !meta.category;
}
function setPlaybackState(payload) {
  state.playback = payload.state;
  if (payload.state === "playing") {
    $("#control-bar").classList.add("visible");
    $("#video-message").classList.add("playing");
    $("#video-message").hidden = false;
    $("#control-status").textContent = "В ЭФИРЕ";
    $("#play-button").disabled = false;
    $("#mute-button").disabled = false;
    $("#volume-slider").disabled = false;
    $("#fullscreen-button").disabled = false;
    $("#play-button").innerHTML = icon(svgPaths.pause);
    $("#play-button").title = "Пауза";
    state.paused = false;
  } else if (payload.state === "paused") {
    $("#control-bar").classList.add("visible");
    $("#video-message").classList.add("playing");
    $("#control-status").textContent = "ПАУЗА";
    $("#play-button").disabled = false;
    $("#play-button").innerHTML = icon(svgPaths.play);
    $("#play-button").title = "Продолжить";
    state.paused = true;
  } else if (payload.state === "loading") {
    $("#control-bar").classList.remove("visible");
    $("#video-message").classList.remove("playing");
    $("#video-message").hidden = false;
    $("#video-spinner").hidden = false;
    $("#video-message-title").textContent = "Подключение к потоку";
    $("#video-message-detail").textContent = "Streamlink получает адрес трансляции...";
    $("#control-status").textContent = "ЗАГРУЗКА";
    disableControls(true);
  } else if (payload.state === "error") {
    $("#control-bar").classList.remove("visible");
    $("#video-message").classList.remove("playing");
    $("#video-message").hidden = false;
    $("#video-spinner").hidden = true;
    $("#video-message-title").textContent = "Не удалось запустить поток";
    $("#video-message-detail").textContent = payload.message || "Проверьте соединение и попробуйте снова.";
    $("#control-status").textContent = "ОШИБКА";
    disableControls(true);
    invoke("set_video_visible", { visible: false }).catch(() => {});
  } else {
    $("#control-bar").classList.remove("visible");
    $("#video-message").classList.remove("playing");
    $("#video-message").hidden = false;
    $("#video-spinner").hidden = true;
    $("#video-message-title").textContent = "Выберите канал для просмотра";
    $("#video-message-detail").textContent = "";
    $("#control-status").textContent = "ГОТОВ";
    disableControls(true);
    invoke("set_video_visible", { visible: false }).catch(() => {});
    state.paused = false;
  }
}
function disableControls(disabled) {
  $("#play-button").disabled = disabled;
  $("#mute-button").disabled = disabled;
  $("#volume-slider").disabled = disabled;
  $("#fullscreen-button").disabled = disabled;
  if (disabled) {
    $("#play-button").innerHTML = icon(svgPaths.play);
    $("#play-button").title = "Воспроизвести";
  }
}
async function startChannel(url, quality) {
  state.currentUrl = url;
  const channel = state.channels.find(item => item.url === url);
  if (channel) channel.quality = quality;
  renderChannels();
  renderInfo();
  try {
    await invoke("start_stream", { url, quality });
  } catch (error) {
    setPlaybackState({ state: "error", message: String(error) });
  }
}
function showVideoBadge(paused) {
  const badge = $("#video-badge");
  badge.innerHTML = icon(paused ? svgPaths.play : svgPaths.pause);
  badge.hidden = false;
  badge.classList.remove("animate");
  void badge.offsetWidth;
  badge.classList.add("animate");
  clearTimeout(videoBadgeTimer);
  videoBadgeTimer = setTimeout(() => {
    badge.hidden = true;
    badge.classList.remove("animate");
  }, 760);
}
async function togglePlayback(showBadge = false) {
  if (state.playback !== "playing" && state.playback !== "paused") return;
  try {
    const paused = await invoke("toggle_pause");
    state.paused = paused;
    if (showBadge) showVideoBadge(paused);
  } catch (error) {
    toast(String(error));
  }
}
async function toggleFullscreen() {
  try {
    state.fullscreen = await invoke("window_toggle_fullscreen");
    app.classList.toggle("fullscreen", state.fullscreen);
    $("#fullscreen-button").title = state.fullscreen ? "Выйти из полного экрана" : "На весь экран";
    requestAnimationFrame(syncVideoSurface);
  } catch (error) {
    toast(String(error));
  }
}
function setVolume(value) {
  const volume = Math.max(0, Math.min(100, Number(value)));
  state.volume = volume;
  $("#volume-value").textContent = volume + "%";
  $("#volume-slider").value = volume;
  invoke("set_volume", { value: volume }).catch(() => {});
  if (volume === 0) {
    state.muted = true;
    $("#mute-button").innerHTML = icon(svgPaths.mute);
  } else {
    state.muted = false;
    $("#mute-button").innerHTML = icon(svgPaths.volume);
  }
}
function toggleMute() {
  if (state.muted || state.volume === 0) {
    const value = state.previousVolume || 80;
    setVolume(value);
  } else {
    state.previousVolume = state.volume;
    setVolume(0);
  }
}
function setModal(open) {
  $("#add-modal").hidden = !open;
  if (open) {
    $("#modal-error").textContent = "";
    $("#channel-url").value = "";
    $("#channel-url").focus();
    invoke("set_video_visible", { visible: false }).catch(() => {});
  } else if (state.playback === "playing" || state.playback === "paused") {
    invoke("set_video_visible", { visible: true }).catch(() => {});
  }
}
async function syncVideoSurface() {
  const node = $("#video-surface");
  const rect = node.getBoundingClientRect();
  if (!rect.width || !rect.height) {
    await invoke("set_video_visible", { visible: false }).catch(() => {});
    return;
  }
  await invoke("update_video_surface", {
    x: rect.left,
    y: rect.top,
    width: rect.width,
    height: rect.height
  }).catch(() => {});
}
function applyCollapsed() {
  app.classList.toggle("sidebar-collapsed", state.collapsed);
  localStorage.setItem("sidebar-collapsed", state.collapsed ? "1" : "0");
  $("#sidebar-toggle").title = state.collapsed ? "Развернуть список" : "Свернуть список";
  $("#sidebar-toggle").innerHTML = state.collapsed
    ? "<svg viewBox='0 0 24 24'><path d='M9 6l6 6-6 6'/></svg>"
    : "<svg viewBox='0 0 24 24'><path d='M15 6l-6 6 6 6'/></svg>";
}
async function initialize() {
  document.querySelector(".nasral-logo").innerHTML = `<img src="${nasralImage}" alt="">`;
  applyCollapsed();
  const initial = await invoke("get_initial_state");
  state.channels = initial.channels || [];
  state.metadata = initial.metadata || {};
  state.nasral = initial.nasral || [];
  state.volume = initial.volume ?? 80;
  state.previousVolume = state.volume || 80;
  $("#volume-slider").value = state.volume;
  $("#volume-value").textContent = state.volume + "%";
  renderChannels();
  renderNasral();
  if (state.channels.length) {
    $("#video-message-title").textContent = "Выберите канал для просмотра";
    $("#video-message-detail").textContent = `Сохранено каналов: ${state.channels.length}`;
  }
  const startupError = await invoke("get_startup_error");
  if (startupError) toast(startupError);
  await syncVideoSurface();
  new ResizeObserver(() => syncVideoSurface()).observe($("#video-surface"));
  window.addEventListener("resize", syncVideoSurface);
  invoke("refresh_channels").catch(error => toast(String(error)));
  setInterval(() => {
    invoke("refresh_channels").catch(() => {});
    if (state.nasralExpanded) invoke("refresh_nasral").catch(() => {});
  }, 30000);
}
listen("channel-updated", event => {
  const { url, meta } = event.payload;
  state.metadata[url] = meta;
  updateChannelCard(url);
  updateNasralCardForUrl(url);
  if (state.currentUrl === url) renderInfo();
});
listen("channels-changed", async () => {
  const snapshot = await invoke("get_initial_state");
  state.channels = snapshot.channels || [];
  renderChannels();
});
listen("nasral-loading", event => {
  state.nasralLoading[event.payload.url] = !!event.payload.loading;
  updateNasralLoading(event.payload.url);
});
listen("playback-state", event => setPlaybackState(event.payload));
listen("app-error", event => toast(event.payload.message || "Ошибка приложения."));
$("#add-channel-button").addEventListener("click", () => setModal(true));
$("#modal-close").addEventListener("click", () => setModal(false));
$("#modal-cancel").addEventListener("click", () => setModal(false));
$("#add-modal").addEventListener("mousedown", event => {
  if (event.target === $("#add-modal")) setModal(false);
});
$("#add-channel-form").addEventListener("submit", async event => {
  event.preventDefault();
  const submit = $("#modal-submit");
  submit.disabled = true;
  $("#modal-error").textContent = "";
  try {
    await invoke("add_channel", { raw: $("#channel-url").value });
    setModal(false);
    const snapshot = await invoke("get_initial_state");
    state.channels = snapshot.channels || [];
    renderChannels();
  } catch (error) {
    $("#modal-error").textContent = String(error);
  } finally {
    submit.disabled = false;
  }
});
$("#sidebar-toggle").addEventListener("click", () => {
  state.collapsed = !state.collapsed;
  applyCollapsed();
  requestAnimationFrame(syncVideoSurface);
});
$("#nasral-toggle").addEventListener("click", async () => {
  state.nasralExpanded = !state.nasralExpanded;
  $("#nasral-toggle").setAttribute("aria-expanded", String(state.nasralExpanded));
  $("#nasral-list").hidden = !state.nasralExpanded;
  if (state.nasralExpanded) {
    renderNasral();
    await invoke("refresh_nasral").catch(error => toast(String(error)));
  }
});
$("#play-button").addEventListener("click", togglePlayback);
$("#mute-button").addEventListener("click", toggleMute);
$("#volume-slider").addEventListener("input", event => setVolume(event.target.value));
$("#fullscreen-button").addEventListener("click", toggleFullscreen);
$("#video-surface").addEventListener("click", () => {
  if (state.playback !== "playing" && state.playback !== "paused") return;
  clearTimeout(videoClickTimer);
  videoClickTimer = setTimeout(() => {
    videoClickTimer = null;
    togglePlayback(true);
  }, 260);
});
$("#video-surface").addEventListener("dblclick", () => {
  clearTimeout(videoClickTimer);
  videoClickTimer = null;
  if (state.playback === "playing" || state.playback === "paused") toggleFullscreen();
});
$("#minimize-button").addEventListener("click", () => invoke("window_minimize").catch(error => toast(String(error))));
$("#maximize-button").addEventListener("click", async () => {
  try {
    state.maximized = await invoke("window_toggle_maximize");
    $("#maximize-icon").innerHTML = state.maximized
      ? "<rect x='8' y='8' width='11' height='11' rx='1'/><path d='M5 16V5h11'/>"
      : "<rect x='5' y='5' width='14' height='14' rx='1'/>";
    requestAnimationFrame(syncVideoSurface);
  } catch (error) {
    toast(String(error));
  }
});
$("#close-button").addEventListener("click", async () => {
  await invoke("stop_stream").catch(() => {});
  await invoke("window_close").catch(() => {});
});
$("#titlebar").addEventListener("mousedown", event => {
  if (event.button !== 0 || event.target.closest("button")) return;
  invoke("window_start_dragging").catch(() => {});
});
$("#titlebar").addEventListener("dblclick", event => {
  if (event.target.closest("button")) return;
  $("#maximize-button").click();
});
document.addEventListener("keydown", event => {
  if (event.key === "Escape" && !$("#add-modal").hidden) setModal(false);
  else if (event.key === "Escape" && state.fullscreen) $("#fullscreen-button").click();
  if (event.code === "Space" && !event.target.matches("input, select, textarea") && $("#add-modal").hidden) {
    event.preventDefault();
    togglePlayback(true);
  }
});
initialize().catch(error => toast(String(error)));
