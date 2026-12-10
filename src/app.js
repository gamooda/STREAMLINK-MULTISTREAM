const invoke = window.__TAURI__.core.invoke;
const listen = window.__TAURI__.event.listen;
const currentWindow = window.__TAURI__.window.getCurrentWindow();
const $ = id => document.getElementById(id);
const qualities = ["best", "1080p60", "720p60", "480p30", "360p30", "160p30", "audio_only"];
const metadata = new Map();
const channelCards = new Map();
const nasralCards = new Map();
let globalQuality = "best";
let channels = [];
let nasral = [];
let activeUrl = "";
let playbackReady = false;
let nasralExpanded = false;
let nasralChecked = false;
let nasralRefreshing = false;
let channelsRefreshing = false;
let playbackTimer = 0;
let controlsTimer = 0;
let muteVolume = 80;
let isMuted = false;
let isFullscreen = false;
let videoObserver = null;
let modalOpen = false;
let nasralNotificationTimer = 0;
let titlebarPointer = null;
let playbackRequestId = 0;
let systemStatsRefreshing = false;
let activeMetaRefreshing = false;
let pendingNotificationUrl = "";
let internetKnown = false;
let internetOnline = true;
let networkRecoveryUrl = "";
let streamTrafficLastRead = null;
let streamTrafficLastAt = 0;
let streamTrafficBytes = 0;
let streamTrafficRate = 0;
let notificationQueue = [];
let notificationTarget = "";
const liveObservedAt = new Map();

const GOODGAME_PATH = "M33.3465828,0.0261828204 L33.7215575,12.7248507 L36.9480836,12.7248507 L37.3143379,0.0261828204 L33.3465828,0.0261828204 Z M35.3348205,19 C36.4280778,19 37.3143379,18.1130014 37.3143379,17.0188333 C37.3143379,15.9246651 36.4280778,15.0376665 35.3348205,15.0376665 C34.2415633,15.0376665 33.3553032,15.9246651 33.3553032,17.0188333 C33.3553032,18.1130014 34.2415633,19 35.3348205,19 Z M39.0409653,0.0261828204 L39.4072196,12.7248507 L42.6337457,12.7248507 L43,0.0261828204 L39.0409653,0.0261828204 Z M41.0204827,19 C42.1137399,19 43,18.1130014 43,17.0188333 C43,15.9246651 42.1137399,15.0376665 41.0204827,15.0376665 C39.9272254,15.0376665 39.0409653,15.9246651 39.0409653,17.0188333 C39.0409653,18.1130014 39.9272254,19 41.0204827,19 Z M28.4980734,9.1116215 L28.1579801,9.1116215 L22.9955384,9.1116215 L22.9955384,12.7423059 L27.4777936,12.7423059 C26.0738187,14.6972898 23.4228351,15.692237 20.6846481,14.5663757 C19.4638004,14.0601746 18.4784019,13.0914102 17.9639018,11.8695452 C16.2895964,7.84611851 19.1934699,3.98851631 22.9955384,3.98851631 C23.1699452,3.98851631 23.3443521,3.99724391 23.5187589,4.01469913 C23.5536402,4.01469913 23.5885216,4.02342673 23.623403,4.02342673 C23.6582843,4.02342673 23.6844453,4.03215434 23.7193267,4.03215434 C23.7542081,4.04088195 23.7890894,4.04088195 23.8239708,4.04960955 C23.8588522,4.05833716 23.8850132,4.05833716 23.9198945,4.06706477 C23.9547759,4.07579237 23.9896573,4.07579237 24.0245386,4.08451998 C24.05942,4.09324759 24.085581,4.09324759 24.111742,4.1019752 C24.1466234,4.1107028 24.1815048,4.11943041 24.2163861,4.11943041 C24.2425472,4.12815802 24.2774285,4.13688562 24.3035895,4.13688562 C24.3384709,4.14561323 24.3733523,4.15434084 24.3995133,4.16306844 C24.4256743,4.17179605 24.4605557,4.18052366 24.4867167,4.18925126 C24.5215981,4.19797887 24.5477591,4.20670648 24.5826404,4.21543408 C24.6088015,4.22416169 24.6436828,4.2328893 24.6698438,4.2416169 C24.7047252,4.25034451 24.7308862,4.25907212 24.7657676,4.27652733 C24.7919286,4.28525494 24.82681,4.29398254 24.852971,4.30271015 C24.8878524,4.31143776 24.9140134,4.32889297 24.9488947,4.33762058 C24.9750558,4.34634819 25.0099371,4.3638034 25.0360982,4.37253101 C25.0709795,4.38125861 25.0971405,4.39871383 25.1320219,4.40744143 C25.1581829,4.41616904 25.1930643,4.43362425 25.2192253,4.44235186 C25.2453863,4.45980707 25.2802677,4.46853468 25.3064287,4.48598989 C25.3325897,4.4947175 25.3587508,4.51217271 25.3936321,4.52090032 C25.4197931,4.53835554 25.4546745,4.54708314 25.4808355,4.56453836 C25.5069966,4.58199357 25.5331576,4.59072118 25.5593186,4.60817639 C25.5854796,4.6256316 25.620361,4.64308682 25.646522,4.65181442 C25.672683,4.66926964 25.698844,4.67799724 25.7250051,4.69545246 C25.7511661,4.71290767 25.7860475,4.73036288 25.8122085,4.7478181 C25.8383695,4.76527331 25.8645305,4.78272853 25.8906915,4.79145613 C26.1784628,4.96600827 26.440073,5.16674322 26.6929629,5.393661 L29.4921923,2.59209922 C29.1433786,2.26045016 28.768404,1.96371153 28.3759886,1.68442811 C28.358548,1.6669729 28.3323869,1.65824529 28.3062259,1.64079008 C28.2451835,1.59715204 28.1841411,1.55351401 28.1143784,1.51860358 C28.0794971,1.49242076 28.0446157,1.47496555 28.001014,1.44878273 C27.9399716,1.40514469 27.8702089,1.37023427 27.8091665,1.32659623 C27.7742851,1.30914102 27.7394038,1.2829582 27.6958021,1.26550299 C27.6260393,1.23059256 27.564997,1.18695452 27.4952342,1.1520441 C27.4603529,1.13458888 27.4254715,1.11713367 27.3905901,1.09967846 C27.3208274,1.06476803 27.2510647,1.02113 27.181302,0.986219568 C27.1464206,0.968764355 27.1202596,0.951309141 27.0853782,0.942581534 C27.0068952,0.907671107 26.9284121,0.87276068 26.8586494,0.837850253 C26.6580815,0.750574185 26.4749544,0.672025723 26.2918272,0.602204869 C26.2656662,0.593477262 26.2307848,0.576022049 26.2046238,0.567294442 C26.1435814,0.541111621 26.0738187,0.523656408 26.004056,0.497473588 C25.9517339,0.480018374 25.8994119,0.46256316 25.8470898,0.445107947 C25.7860475,0.427652733 25.7250051,0.41019752 25.6639627,0.392742306 C25.6029203,0.375287092 25.5505983,0.357831879 25.4895559,0.340376665 C25.4285135,0.322921452 25.3674711,0.305466238 25.3064287,0.296738631 C25.2453863,0.279283418 25.1843439,0.261828204 25.1233016,0.253100597 C25.0622592,0.235645384 25.0012168,0.226917777 24.9488947,0.21819017 C24.8878524,0.200734956 24.8180896,0.19200735 24.7570473,0.183279743 C24.6960049,0.174552136 24.6436828,0.165824529 24.5826404,0.148369316 C24.5128777,0.139641709 24.4518353,0.122186495 24.3820726,0.113458888 C24.3210302,0.104731282 24.2687082,0.0960036748 24.2076658,0.087276068 C24.1379031,0.0785484612 24.0681403,0.0698208544 24.007098,0.0610932476 C23.9460556,0.0523656408 23.8937335,0.0523656408 23.8326911,0.043638034 C23.7629284,0.0349104272 23.6931657,0.0349104272 23.623403,0.0261828204 C23.5885216,0.0261828204 23.5536402,0.0174552136 23.5187589,0.0174552136 C23.318191,0.0087276068 23.1525046,0 22.9868181,0 C16.6209694,0 11.7114176,6.28387689 14.1356723,13.0041341 C15.0513081,15.5525953 17.1005881,17.5337621 19.6556479,18.4152503 C25.1145812,20.2829582 30.2508619,17.3242995 31.9077266,12.7073955 C32.2565403,11.7386311 32.1867775,11.319706 32.2042182,10.2374828 L32.2042182,9.59163987 L32.2042182,9.11162123 L28.4980734,9.1116215 Z M12.1474346,9.84474047 L11.6503752,9.84474047 L10.9789089,9.84474047 L9.91502738,9.84474047 L9.41796796,9.84474047 L8.23200162,9.84474047 L6.81930643,9.84474047 L6.32224701,9.84474047 L6.32224701,10.3422141 L6.32224701,12.2273771 L6.32224701,12.7248507 L6.81930643,12.7248507 L8.23200162,12.7248507 L8.85986615,12.7248507 L9.40924762,12.7248507 C9.40924762,12.8121268 9.40052728,12.8906752 9.39180694,12.9779513 C9.3830866,13.0826826 9.36564591,13.1786863 9.34820523,13.2746899 C9.34820523,13.2921452 9.33948489,13.318328 9.33948489,13.3357832 C9.33948489,13.3445108 9.33076455,13.361966 9.33076455,13.3706936 C9.32204421,13.405604 9.31332387,13.4405145 9.30460353,13.4754249 C9.30460353,13.4928801 9.29588319,13.5103353 9.28716285,13.5190629 C9.27844251,13.5539734 9.26972217,13.5801562 9.26100183,13.6150666 C9.25228148,13.6325218 9.25228148,13.649977 9.24356114,13.6587046 C9.2348408,13.6848875 9.22612046,13.7197979 9.20867978,13.7459807 C9.19995944,13.7634359 9.19995944,13.7721635 9.1912391,13.7896187 C9.18251876,13.8158016 9.16507808,13.850712 9.15635774,13.8768948 C9.1476374,13.89435 9.1476374,13.9030776 9.13891706,13.9205328 C9.12147637,13.9554433 9.10403569,13.9903537 9.09531535,14.0165365 C9.08659501,14.0252641 9.08659501,14.0339917 9.08659501,14.0427193 C9.02555263,14.1736334 8.94706956,14.2958199 8.86858649,14.4180064 C8.86858649,14.4180064 8.86858649,14.4180064 8.86858649,14.426734 C8.84242547,14.4616445 8.81626445,14.5052825 8.79010343,14.5401929 L8.78138309,14.5489205 C8.75522206,14.583831 8.72906104,14.6187414 8.69417968,14.6536518 L8.68545934,14.6623794 C8.65929832,14.6972898 8.62441695,14.7322003 8.58953559,14.7671107 C8.02271345,15.3780432 7.21172176,15.7620579 6.32224701,15.7620579 C4.62178057,15.7620579 3.22652606,14.3656408 3.22652606,12.6637575 L3.22652606,8.82361047 C3.22652606,7.13045475 4.62178057,5.73403767 6.32224701,5.73403767 C6.46177246,5.73403767 6.61001825,5.74276527 6.7495437,5.76022049 C6.76698438,5.76022049 6.78442507,5.76894809 6.80186575,5.76894809 C6.83674711,5.7776757 6.86290813,5.7776757 6.8977895,5.78640331 C6.90650984,5.78640331 6.91523018,5.78640331 6.92395052,5.79513091 C7.46461164,5.8998622 7.95295072,6.15296279 8.36280673,6.50206706 C8.41512878,6.55443271 8.46745082,6.59807074 8.51977287,6.65043638 C8.53721355,6.66789159 8.55465423,6.68534681 8.57209491,6.70280202 C8.7203407,6.85989894 8.85986615,7.03445108 8.97323058,7.21773082 L9.37436625,6.81626091 L10.9527479,5.23656408 L11.2666802,4.92237023 C11.1794768,4.79145613 11.0748327,4.66926964 10.9701886,4.55581075 C10.9353072,4.52090032 10.9091462,4.48598989 10.8742649,4.45107947 C10.8568242,4.43362425 10.8393835,4.41616904 10.8219428,4.39871383 C10.7696208,4.34634819 10.7172987,4.29398254 10.6649767,4.2416169 C10.6388157,4.21543408 10.621375,4.19797887 10.595214,4.18052366 C10.5516122,4.14561323 10.5167309,4.1107028 10.4731292,4.06706477 C10.4382478,4.03215434 10.4033665,4.00597152 10.3684851,3.9797887 C10.3248834,3.94487827 10.2812817,3.90996785 10.2464003,3.87505742 C10.211519,3.8488746 10.1679173,3.81396417 10.1330359,3.78778135 C10.0894342,3.75287092 10.0458325,3.7179605 10.0022308,3.69177768 C9.96734942,3.66559486 9.92374772,3.63941203 9.88886636,3.61322921 L9.88014602,3.60450161 C9.81038329,3.55213597 9.74062056,3.50849793 9.6621375,3.4648599 L9.65341716,3.45613229 C9.60981545,3.42994947 9.55749341,3.39503904 9.51389171,3.36885622 C9.47029,3.3426734 9.4266883,3.32521819 9.3830866,3.29903537 C9.33948489,3.27285255 9.28716285,3.24666973 9.24356114,3.22048691 C9.19995944,3.19430409 9.15635774,3.17684887 9.11275603,3.15066605 C9.06043399,3.12448323 9.01683229,3.10702802 8.96451024,3.0808452 C8.92090854,3.06338999 8.87730683,3.03720717 8.83370513,3.01975195 C8.78138309,3.00229674 8.73778138,2.97611392 8.68545934,2.9586587 C8.64185764,2.94120349 8.59825593,2.92374828 8.54593389,2.90629306 C8.49361184,2.88883785 8.4412898,2.87138264 8.38896776,2.85392742 C8.34536605,2.83647221 8.29304401,2.819017 8.2494423,2.81028939 C8.19712026,2.79283418 8.14479822,2.77537896 8.08375583,2.75792375 C8.04015413,2.74046853 7.98783208,2.73174093 7.94423038,2.72301332 C7.89190834,2.70555811 7.83086595,2.6968305 7.77854391,2.67937529 C7.7349422,2.67064768 7.68262016,2.66192007 7.63901845,2.64446486 C7.57797607,2.63573725 7.51693368,2.61828204 7.46461164,2.60955443 C7.42100994,2.60082683 7.37740823,2.59209922 7.33380653,2.58337161 C7.27276415,2.57464401 7.21172176,2.5659164 7.14195903,2.55718879 C7.09835733,2.54846119 7.05475563,2.54846119 7.01115392,2.53973358 C6.9413912,2.53100597 6.87162847,2.53100597 6.79314541,2.52227836 C6.75826404,2.52227836 6.72338268,2.51355076 6.68850132,2.51355076 C6.54025553,2.51355076 6.43561144,2.50482315 6.32224701,2.50482315 C2.84283107,2.50482315 0,5.35875057 0,8.83233808 L0,12.6724851 C0,16.1548002 2.84283107,19 6.32224701,19 L6.81930643,19 C10.0283918,19 12.644494,16.3729904 12.644494,13.1699587 L12.644494,12.6724851 L12.644494,10.8833257 L12.644494,10.5167662 L12.644494,10.3422141 L12.644494,9.84474047 L12.1474346,9.84474047 Z";

function platformSvg(url, live) {
  const key = platformKey(url);
  const color = live
    ? ({twitch:"#b28aff",kick:"#53fc18",vk:"#4d9fff",goodgame:"#ff955c",wtv:"#777781"})[key]
    : "#777781";
  if (key === "twitch") {
    return '<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24"><path fill="' + color + '" d="M11.571 4.714h1.715v5.143H11.57zm4.715 0H18v5.143h-1.714zM6 0L1.714 4.286v15.428h5.143V24l4.286-4.286h3.428L22.286 12V0zm14.571 11.143l-3.428 3.428h-3.429l-3 3v-3H6.857V1.714h13.714Z"/></svg>';
  }
  if (key === "kick") {
    return '<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24"><path fill="' + color + '" d="M1.333 0h8v5.333H12V2.667h2.667V0h8v8H20v2.667h-2.667v2.666H20V16h2.667v8h-8v-2.667H12v-2.666H9.333V24h-8Z"/></svg>';
  }
  if (key === "vk") {
    const back = live ? "#0077ff" : "#777781";
    const front = live ? "#ff365b" : "#777781";
    const play = live ? "#ffffff" : "#26262c";
    return '<svg xmlns="http://www.w3.org/2000/svg" width="48" height="48" viewBox="0 0 48 48"><path fill="' + back + '" d="M5 8a6 6 0 0 1 6-6h25a6 6 0 0 1 6 6v25a6 6 0 0 1-6 6H11a6 6 0 0 1-6-6z"/><path fill="' + front + '" d="M11 4a6 6 0 0 1 6-6h25a6 6 0 0 1 6 6v25a6 6 0 0 1-6 6H17a6 6 0 0 1-6-6z"/><path fill="' + play + '" d="M21 12.5a2 2 0 0 1 3-1.73l10.5 6.06a2 2 0 0 1 0 3.46L24 26.35a2 2 0 0 1-3-1.73z"/></svg>';
  }
  if (key === "goodgame") {
    return '<svg xmlns="http://www.w3.org/2000/svg" width="43" height="19" viewBox="0 0 43 19"><path fill="' + color + '" d="' + GOODGAME_PATH + '"/></svg>';
  }
  if (key === "wtv") {
    return '<svg xmlns="http://www.w3.org/2000/svg" width="48" height="48" viewBox="0 0 48 48"><path fill="' + color + '" d="M2 4h7l5 22 6-17h6l6 17 5-22h7L34 43h-7l-8-18-7 18H5z"/><path fill="' + color + '" d="M31 24h5l6 19h-5zM37 15h5l6 28h-5z"/></svg>';
  }
  return '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><circle cx="12" cy="12" r="8" fill="none" stroke="' + color + '" stroke-width="2"/></svg>';
}

const svgPaths = {
  play: '<path d="m8 5 12 7-12 7z"/>',
  pause: '<path d="M6 5h4v14H6zm8 0h4v14h-4z"/>',
  volume: '<path d="M3 9v6h4l5 5V4L7 9zm13.5 3a3.5 3.5 0 0 0-2.5-3.35v6.7a3.5 3.5 0 0 0 2.5-3.35z"/>',
  mute: '<path d="M3 9v6h4l5 5V4L7 9zm13.5 3c0-1.5-.8-2.8-2-3.4v6.8c1.2-.6 2-1.9 2-3.4zm-1.5-8v2.1c2.3.8 4 3.1 4 5.9s-1.7 5.1-4 5.9V21c3.4-.9 6-4.1 6-8s-2.6-7.1-6-8z"/>',
  fullscreen: '<path d="M4 9V4h5M15 4h5v5M20 15v5h-5M9 20H4v-5"/>',
  exitFullscreen: '<path d="M9 4v5H4m11-5v5h5M4 15h5v5m11-5h-5v5"/>',
  close: '<path d="m6 6 12 12M18 6 6 18"/>',
  chevronLeft: '<path d="m15 6-6 6 6 6"/>',
  chevronRight: '<path d="m9 6 6 6-6 6"/>',
  plus: '<path d="M12 5v14M5 12h14"/>',
  trash: '<path d="M4 7h16M10 11v7m4-7v7M6 7l1 14h10l1-14M9 7V4h6v3"/>'
};

function icon(markup) {
  return '<svg viewBox="0 0 24 24" aria-hidden="true">' + markup + '</svg>';
}

function platformKey(url) {
  const host = new URL(url).hostname.toLowerCase();
  if (host.includes("twitch.tv")) return "twitch";
  if (host.includes("kick.com")) return "kick";
  if (host.includes("vkvideo.ru") || host.includes("vkplay.ru") || host.includes("vkplay.live")) return "vk";
  if (host.includes("goodgame.ru")) return "goodgame";
  if (host === "w.tv" || host.endsWith(".w.tv")) return "wtv";
  return "other";
}

function platformName(url) {
  return ({twitch:"Twitch",kick:"Kick",vk:"VK Video Live",goodgame:"GoodGame",wtv:"W.TV",other:"Другая платформа"})[platformKey(url)];
}

function buildChatUrl(url) {
  try {
    const parsed = new URL(url);
    const slug = parsed.pathname.split("/").filter(Boolean)[0];
    if (!slug) return "";
    const name = encodeURIComponent(slug);
    const key = platformKey(url);
    if (key === "kick") return `https://kick.com/popout/${name}/chat`;
    if (key === "twitch") return `https://www.twitch.tv/popout/${name}/chat?popout=`;
    return "";
  } catch {
    return "";
  }
}

function formatViewerCompact(value) {
  const count = Number(value);
  if (!Number.isFinite(count) || count < 0) return "";
  return new Intl.NumberFormat("ru-RU", {maximumFractionDigits:0}).format(count) + " зр.";
}

function parseLiveStart(startedAt, key) {
  if (!startedAt) return null;
  const raw = String(startedAt).trim();
  if (/^\d{10,13}$/.test(raw)) {
    const numeric = Number(raw);
    return numeric < 1000000000000 ? numeric * 1000 : numeric;
  }
  let normalized = raw;
  if (platformKey(key) === "kick" && !/(?:z|[+-]\d{2}:?\d{2})$/i.test(normalized)) {
    normalized = normalized.replace(" ", "T");
    if (!normalized.includes("T")) return null;
    normalized += "Z";
  }
  const timestamp = Date.parse(normalized);
  return Number.isFinite(timestamp) ? timestamp : null;
}

function platformSupported(url) {
  return platformKey(url) !== "wtv" && platformKey(url) !== "other";
}

function livePlatformPriority(url) {
  const key = platformKey(url);
  if (key === "twitch") return 0;
  if (key === "kick") return 1;
  if (key === "vk") return 2;
  if (key === "goodgame") return 3;
  return 4;
}

function selectLiveMeta(urls) {
  const candidates = urls
    .map(getMeta)
    .filter(meta => meta.statusKnown && meta.isLive && meta.supported);
  candidates.sort((a, b) => {
    const timestampPriority = Number(!!b.liveStartedAt) - Number(!!a.liveStartedAt);
    return timestampPriority || livePlatformPriority(a.url) - livePlatformPriority(b.url);
  });
  return candidates[0] || null;
}

async function startBestLiveStream(urls) {
  const candidates = urls
    .filter(url => {
      const meta = getMeta(url);
      return meta.statusKnown && meta.isLive && meta.supported;
    })
    .sort((a, b) => livePlatformPriority(a) - livePlatformPriority(b));

  if (!candidates.length) {
    showMessage("Сейчас нет доступного эфира");
    return;
  }

  await startStream(candidates[0], globalQuality);
}

function getMeta(url) {
  return metadata.get(url) || {
    name: channelName(url),
    url,
    platform: platformName(url),
    avatarData: null,
    avatarUrl: "",
    title: "",
    category: "",
    isLive: false,
    statusKnown: false,
    supported: platformSupported(url)
  };
}

function formatLiveDuration(startedAt, key) {
  const parsed = parseLiveStart(startedAt, key);
  if (parsed !== null) liveObservedAt.set(key, parsed);
  if (!liveObservedAt.has(key)) liveObservedAt.set(key, Date.now());
  const seconds = Math.max(0, Math.floor((Date.now() - liveObservedAt.get(key)) / 1000));
  const hours = Math.floor(seconds / 3600);
  const minutes = Math.floor((seconds % 3600) / 60);
  const rest = seconds % 60;
  const value = hours > 0
    ? `${String(hours).padStart(2,"0")}:${String(minutes).padStart(2,"0")}:${String(rest).padStart(2,"0")}`
    : `${String(minutes).padStart(2,"0")}:${String(rest).padStart(2,"0")}`;
  return parsed !== null ? value : "~" + value;
}

function renderLiveTimers() {
  for (const [url, item] of channelCards) updateChannelCard(url);
  for (const name of nasralCards.keys()) updateNasralCard(name);
  updatePlayerOverlayInfo();
}

function channelName(url) {
  try {
    return new URL(url).pathname.split("/").filter(Boolean)[0] || url;
  } catch {
    return url;
  }
}

function setMeta(meta) {
  if (!meta || !meta.url) return;
  if (!meta.isLive) liveObservedAt.delete(meta.url);
  else if (meta.liveStartedAt) {
    const started = parseLiveStart(meta.liveStartedAt, meta.url);
    if (started !== null) liveObservedAt.set(meta.url, started);
  }
  metadata.set(meta.url, meta);
  updateChannelCard(meta.url);
  updateNasralCardByUrl(meta.url);
  updatePlayerOverlayInfo();
  sortChannelCards();
  sortNasralCards();
}

function avatarInitial(name) {
  const value = String(name || "").trim();
  return Array.from(value)[0]?.toLocaleUpperCase("ru-RU") || "?";
}

function setAvatarInitial(avatar, name) {
  avatar.replaceChildren();
  avatar.classList.add("avatar-initial");
  avatar.textContent = avatarInitial(name);
}

function createAvatar(data, name, remoteUrl = "", platform = "") {
  const avatar = document.createElement("div");
  avatar.className = "avatar";
  const candidates = [];
  if (data) candidates.push(data);
  if (remoteUrl) candidates.push(remoteUrl);
  if (remoteUrl) {
    const encoded = encodeURIComponent(remoteUrl);
    candidates.push("https://wsrv.nl/?url=" + encoded + "&output=webp");
    candidates.push("https://images.weserv.nl/?url=" + encoded + "&output=webp");
  }
  if (platform === "Kick" || (remoteUrl && /kick\.com|files\.kick\.com|unavatar\.io\/kick/i.test(remoteUrl))) {
    candidates.push("https://unavatar.io/kick/" + encodeURIComponent(name.toLowerCase()) + "?fallback=false");
  }
  const unique = [...new Set(candidates)];
  if (!unique.length) {
    setAvatarInitial(avatar, name);
    return avatar;
  }
  const image = document.createElement("img");
  image.alt = "";
  image.draggable = false;
  image.referrerPolicy = "strict-origin-when-cross-origin";
  image.dataset.source = data || remoteUrl || (platform === "Kick" ? "kick:" + name.toLowerCase() : "");
  let index = 0;
  const tryNext = () => {
    if (index >= unique.length) {
      image.remove();
      setAvatarInitial(avatar, name);
      return;
    }
    image.src = unique[index++];
  };
  image.addEventListener("error", tryNext);
  avatar.append(image);
  tryNext();
  return avatar;
}

function createNasralCard(streamer) {
  const card = document.createElement("article");
  card.className = "streamer-card";
  card.dataset.name = streamer.name;

  const avatarWrap = document.createElement("div");
  avatarWrap.className = "avatar-wrap";
  const avatar = createAvatar(null, streamer.name);
  avatarWrap.append(avatar);

  const name = document.createElement("div");
  name.className = "streamer-name";
  name.textContent = streamer.name;

  const timer = document.createElement("span");
  timer.className = "streamer-timer";
  timer.textContent = "";
  const viewers = document.createElement("span");
  viewers.className = "streamer-viewers";

  const streamerCopy = document.createElement("div");
  streamerCopy.className = "streamer-copy";
  streamerCopy.append(name, timer, viewers);

  const actions = document.createElement("div");
  actions.className = "streamer-actions";

  const platforms = document.createElement("div");
  platforms.className = "platform-buttons";
  const buttons = new Map();

  for (const url of streamer.urls) {
    const key = platformKey(url);
    const button = document.createElement("button");
    button.type = "button";
    button.className = "platform-button";
    button.title = platformName(url) + " — статус не проверен";
    button.innerHTML = platformSvg(url, false);
    button.disabled = key !== "wtv";
    button.addEventListener("click", event => {
      event.stopPropagation();
      if (key === "wtv") {
        invoke("open_external", {url}).catch(error => showMessage(String(error)));
        return;
      }
      const meta = getMeta(url);
      if (meta.statusKnown && meta.isLive && meta.supported) {
        startStream(url, globalQuality);
      }
    });
    buttons.set(url, button);
    platforms.append(button);
  }

  actions.append(platforms);
  card.append(avatarWrap, streamerCopy, actions);
  card.addEventListener("click", event => {
    if (event.target.closest("button,select")) return;
    startBestLiveStream(streamer.urls);
  });

  nasralCards.set(streamer.name, {card, avatar, name, timer, viewers, buttons, streamer});
  updateNasralCard(streamer.name);
  return card;
}

function updateNasralCard(name) {
  const item = nasralCards.get(name);
  if (!item) return;
  const urls = item.streamer.urls;
  const metas = urls.map(getMeta);
  const live = metas.some(meta => meta.statusKnown && meta.isLive && meta.supported);
  item.card.classList.toggle("live", live);
  item.card.classList.toggle("active", urls.some(url => url === activeUrl));
  item.card.classList.toggle("connecting", urls.some(url => url === activeUrl) && !playbackReady);
  item.card.classList.toggle("connected", urls.some(url => url === activeUrl) && playbackReady);
  const timerMeta = selectLiveMeta(urls);
  item.timer.textContent = timerMeta ? formatLiveDuration(timerMeta.liveStartedAt, timerMeta.url) : "";
  item.viewers.textContent = timerMeta && timerMeta.viewerCount != null ? formatViewerCompact(timerMeta.viewerCount) : "";

  const sourceMeta = metas.find(meta => meta.avatarData || meta.avatarUrl) || metas.find(meta => meta.platform === "Kick") || null;
  const sourceAvatar = sourceMeta?.avatarData || null;
  const sourceAvatarUrl = sourceMeta?.avatarUrl || "";
  const sourcePlatform = sourceMeta?.platform || "";
  const sourceKey = sourceAvatar || sourceAvatarUrl;
  const currentImage = item.avatar.querySelector("img");
  if (sourceKey && (!currentImage || currentImage.dataset.source !== sourceKey)) {
    const replacement = createAvatar(sourceAvatar, name, sourceAvatarUrl, sourcePlatform);
    item.avatar.replaceWith(replacement);
    item.avatar = replacement;
  } else if (!sourceKey && currentImage) {
    const replacement = createAvatar(null, name);
    item.avatar.replaceWith(replacement);
    item.avatar = replacement;
  } else if (!sourceKey && !currentImage) {
    setAvatarInitial(item.avatar, name);
  }

  for (const url of urls) {
    const button = item.buttons.get(url);
    const meta = getMeta(url);
    const key = platformKey(url);
    const supported = meta.supported ?? platformSupported(url);
    const isExternal = key === "wtv";
    const isLive = meta.statusKnown && meta.isLive && supported;
    button.disabled = !isExternal && !isLive;
    button.classList.toggle("live", isLive);
    button.innerHTML = platformSvg(url, isLive);
    button.classList.toggle("wide", key === "goodgame");
    button.title = isExternal
      ? "W.TV — открыть в браузере"
      : isLive
        ? platformName(url) + " — эфир идёт"
        : platformName(url) + " — " + (supported ? (meta.statusKnown ? "не в эфире" : "проверка не завершена") : "проверка недоступна");
  }
}

function updateNasralCardByUrl(url) {
  for (const [name, item] of nasralCards) {
    if (item.streamer.urls.includes(url)) updateNasralCard(name);
  }
}

function sortNasralCards() {
  if (!nasralExpanded) return;
  const originalOrder = new Map(nasral.map((streamer, index) => [streamer.name, index]));
  const getRank = streamer => {
    const liveMetas = streamer.urls
      .map(getMeta)
      .filter(meta => meta.statusKnown && meta.isLive && meta.supported);
    return {
      live: liveMetas.length > 0,
      viewers: liveMetas.reduce((maximum, meta) => Math.max(maximum, Number(meta.viewerCount) || 0), 0)
    };
  };
  const sorted = [...nasral].sort((a,b) => {
    const aSpecial = a.name.toLowerCase() === "mistafaker";
    const bSpecial = b.name.toLowerCase() === "mistafaker";
    if (aSpecial !== bSpecial) return aSpecial ? -1 : 1;
    const aRank = getRank(a);
    const bRank = getRank(b);
    if (aRank.live !== bRank.live) return aRank.live ? -1 : 1;
    if (aRank.viewers !== bRank.viewers) return bRank.viewers - aRank.viewers;
    return originalOrder.get(a.name) - originalOrder.get(b.name);
  });
  const panel = $("nasral-panel");
  const desired = sorted.map(streamer => nasralCards.get(streamer.name)?.card).filter(Boolean);
  const current = Array.from(panel.children);
  if (current.length === desired.length && current.every((card, index) => card === desired[index])) return;
  const fragment = document.createDocumentFragment();
  for (const card of desired) fragment.append(card);
  panel.append(fragment);
}

async function refreshNasralStatuses() {
  if (nasralRefreshing || !nasralExpanded || document.hidden) return;
  nasralRefreshing = true;
  for (const item of nasralCards.values()) item.card.classList.add("checking");
  const urls = [...new Set(nasral.flatMap(streamer => streamer.urls))];
  let nextIndex = 0;
  const worker = async () => {
    while (nextIndex < urls.length) {
      const url = urls[nextIndex++];
      if (!platformSupported(url)) {
        setMeta({
          name: channelName(url),
          url,
          platform: platformName(url),
          avatarData: null,
          avatarUrl: "",
          title: "",
          category: "",
          isLive: false,
          statusKnown: true,
          supported: false
        });
        continue;
      }
      const previous = getMeta(url);
      try {
        const result = await invoke("refresh_channel", {url});
        if (nasralChecked && !previous.isLive && result.statusKnown && result.isLive && result.supported && ["twitch", "kick"].includes(platformKey(url))) {
          showNasralNotification(result.name || channelName(url), result.platform, url);
        }
        setMeta(result);
      } catch {
        if (!metadata.has(url)) {
          setMeta({
            name: channelName(url),
            url,
            platform: platformName(url),
            avatarData: null,
            avatarUrl: "",
            title: "",
            category: "",
            isLive: false,
            statusKnown: false,
            supported: true
          });
        }
      }
    }
  };
  try {
    await Promise.all(Array.from({length: Math.min(4, urls.length)}, () => worker()));
  } finally {
    for (const item of nasralCards.values()) item.card.classList.remove("checking");
    nasralRefreshing = false;
    nasralChecked = true;
    sortNasralCards();
  }
}

function createChannelCard(entry) {
  const card = document.createElement("article");
  card.className = "channel-card";
  card.dataset.url = entry.url;

  const avatarWrap = document.createElement("div");
  avatarWrap.className = "avatar-wrap";
  const avatar = createAvatar(null, entry.name);
  avatarWrap.append(avatar);

  const textColumn = document.createElement("div");
  textColumn.className = "channel-copy";
  const name = document.createElement("div");
  name.className = "channel-name";
  name.textContent = entry.name;
  const detail = document.createElement("div");
  detail.className = "channel-detail";
  const timer = document.createElement("div");
  timer.className = "channel-timer";
  textColumn.append(name, detail, timer);

  const actions = document.createElement("div");
  actions.className = "channel-actions";

  const play = document.createElement("button");
  play.type = "button";
  play.className = "channel-play";
  play.setAttribute("aria-label", "Смотреть канал");
  play.innerHTML = '<svg viewBox="0 0 24 24"><path d="m8 5 12 7-12 7z"/></svg>';
  play.addEventListener("click", event => {
    event.stopPropagation();
    startBestLiveStream([entry.url]);
  });

  const remove = document.createElement("button");
  remove.type = "button";
  remove.className = "delete-channel";
  remove.setAttribute("aria-label", "Удалить канал");
  remove.innerHTML = '<svg viewBox="0 0 24 24"><path d="' + svgPaths.trash + '" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round"/></svg>';
  remove.addEventListener("click", async event => {
    event.stopPropagation();
    try {
      await invoke("delete_channel", {url:entry.url});
      channels = channels.filter(item => item.url !== entry.url);
      channelCards.delete(entry.url);
      metadata.delete(entry.url);
      card.remove();
      updateEmptyState();
      if (activeUrl === entry.url) clearPlayback();
    } catch (error) {
      showMessage(String(error));
    }
  });

  actions.append(play, remove);
  card.append(avatarWrap, name, actions);

  card.addEventListener("click", event => {
    if (event.target.closest("button,select")) return;
    startBestLiveStream([entry.url]);
  });

  channelCards.set(entry.url, {card, avatar, name, detail, timer, play, entry});
  updateChannelCard(entry.url);
  return card;
}

function updateChannelCard(url) {
  const item = channelCards.get(url);
  if (!item) return;
  const meta = getMeta(url);
  const live = meta.statusKnown && meta.isLive && meta.supported;
  item.card.classList.toggle("live", live);
  item.card.classList.toggle("active", activeUrl === url);
  item.card.classList.toggle("connecting", activeUrl === url && !playbackReady);
  item.card.classList.toggle("connected", activeUrl === url && playbackReady);
  item.card.classList.toggle("checking", !meta.statusKnown);
  item.play.disabled = !live;
  item.name.textContent = meta.name || item.entry.name;
  const viewers = live && meta.viewerCount != null ? formatViewerCompact(meta.viewerCount) : "";
  item.detail.textContent = !meta.statusKnown
    ? "Проверка эфира"
    : (!meta.isLive ? "Оффлайн" : [meta.category || "В эфире", viewers].filter(Boolean).join(" · "));
  item.timer.textContent = live ? formatLiveDuration(meta.liveStartedAt, url) : "";

  const avatarSource = meta.avatarData || meta.avatarUrl || "";
  if (avatarSource) {
    const image = item.avatar.querySelector("img");
    if (!image || image.dataset.source !== avatarSource) {
      const replacement = createAvatar(meta.avatarData, item.entry.name, meta.avatarUrl, meta.platform);
      item.avatar.replaceWith(replacement);
      item.avatar = replacement;
    }
  } else if (item.avatar.querySelector("img")) {
    const replacement = createAvatar(null, item.entry.name);
    item.avatar.replaceWith(replacement);
    item.avatar = replacement;
  }
}

function sortChannelCards() {
  const sorted = [...channels].sort((a,b) => {
    const ma = getMeta(a.url);
    const mb = getMeta(b.url);
    return Number(mb.statusKnown && mb.isLive) - Number(ma.statusKnown && ma.isLive);
  });
  const list = $("channel-list");
  const desired = sorted.map(entry => channelCards.get(entry.url)?.card).filter(Boolean);
  const current = Array.from(list.children);
  if (current.length !== desired.length || !current.every((card, index) => card === desired[index])) {
    const fragment = document.createDocumentFragment();
    for (const card of desired) fragment.append(card);
    list.append(fragment);
  }
  updateEmptyState();
}

function updateEmptyState() {
  $("sidebar-empty").classList.toggle("hidden", channels.length > 0);
}

function updatePlayerOverlayInfo() {
  if (!activeUrl) return;
  const meta = getMeta(activeUrl);
  window.__TAURI__.event.emit("player-overlay-info", {
    name: meta.name || channelName(activeUrl),
    title: meta.title || "",
    category: meta.category || "",
    liveDuration: meta.isLive ? formatLiveDuration(meta.liveStartedAt, activeUrl) : "",
    viewerCount: meta.isLive ? meta.viewerCount ?? null : null,
    chatUrl: buildChatUrl(activeUrl),
    platform: meta.platform || platformName(activeUrl),
    isLive: !!meta.isLive
  }).catch(() => {});
}

function setVideoMessage(title, detail = "") {
  $("video-state-title").textContent = title;
  $("video-state-detail").textContent = detail;
  $("video-state").classList.toggle("loading", title.toLowerCase().includes("подключение"));
  $("video-state").style.display = "flex";
}

function hideVideoMessage() {
  $("video-state").classList.remove("loading");
  $("video-state").style.display = "none";
}

function setPlayerLoading(visible, message = "", detail = "") {
  return window.__TAURI__.event.emit("player-overlay-loading", {visible, message, detail});
}

function applyInternetStatus(known, online) {
  if (!known || typeof online !== "boolean") return;
  const wasKnown = internetKnown;
  const wasOnline = internetOnline;
  internetKnown = true;
  internetOnline = online;
  if (!online) {
    if (activeUrl) {
      networkRecoveryUrl = activeUrl;
      if (wasOnline) {
        const snapshotUrl = activeUrl;
        invoke("capture_last_frame").then(() => {
          if (activeUrl === snapshotUrl || networkRecoveryUrl === snapshotUrl) {
            window.__TAURI__.event.emit("player-overlay-snapshot", {url:snapshotUrl}).catch(() => {});
          }
        }).catch(() => {});
      }
    }
    if (activeUrl || networkRecoveryUrl) {
      setControlsEnabled(false);
      setVideoMessage("Нет подключения к интернету", "Ожидаем восстановления сети…");
      setPlayerLoading(true, "Нет подключения к интернету");
    } else {
      setVideoMessage("Нет подключения к интернету", "Ожидаем восстановления сети…");
    }
    return;
  }
  if (wasKnown && !wasOnline) {
    const url = networkRecoveryUrl || activeUrl;
    if (url) {
      setVideoMessage("Интернет восстановлен", "Переподключаем поток…");
      startStream(url, globalQuality);
    } else {
      setPlayerLoading(false);
      setVideoMessage("Интернет восстановлен", "Выберите канал для просмотра");
    }
  }
}

function setControlsEnabled(enabled) {
  playbackReady = enabled;
  renderLiveTimers();
  queueVideoBounds();
}

async function startStream(url, quality = globalQuality, jumpToLive = false) {
  resetStreamTrafficSampler();
  const requestId = ++playbackRequestId;
  const playbackStartedAt = performance.now();
  let firstFrameLogged = false;
  const logTiming = (stage, state = null) => {
    invoke("log_playback_timing", {
      stage,
      elapsedMs: Math.max(0, Math.round(performance.now() - playbackStartedAt)),
      width: Number(state?.videoWidth) || 0,
      height: Number(state?.videoHeight) || 0,
      displayedFrames: Number(state?.displayedVideoFrames) || 0
    }).catch(() => {});
  };
  const meta = getMeta(url);
  if ((!meta.statusKnown || !meta.isLive || !meta.supported) && networkRecoveryUrl !== url) {
    showMessage("Канал сейчас не в эфире");
    return;
  }
  if (playbackTimer) {
    clearInterval(playbackTimer);
    playbackTimer = 0;
  }
  if (controlsTimer) {
    clearTimeout(controlsTimer);
    controlsTimer = 0;
  }
  if (activeUrl) {
    const previousUrl = activeUrl;
    try {
      await invoke("capture_last_frame");
      await window.__TAURI__.event.emit("player-overlay-snapshot", {url:previousUrl});
    } catch {}
  }
  if (requestId !== playbackRequestId) return;
  playbackReady = false;
  activeUrl = url;
  if (!internetOnline) networkRecoveryUrl = url;
  await setPlayerLoading(true, "Подключение к потоку…", meta.name + " · " + quality).catch(() => {});
  await window.__TAURI__.event.emit("player-overlay-snapshot", {url}).catch(() => {});
  document.body.classList.remove("controls-hidden");
  for (const [key, item] of channelCards) {
    item.card.classList.toggle("active", key === url);
  }
  updatePlayerOverlayInfo();
  setControlsEnabled(false);
  setVideoMessage("Подключение к потоку…", meta.name + " · " + quality);
  try {
    await invoke("stop_stream");
    logTiming("previous_stream_stopped");
    if (requestId !== playbackRequestId) return;
    await updateVideoBounds();
    await invoke("play_stream", {url, quality, liveEdge:jumpToLive});
    logTiming("streamlink_vlc_started");
    if (requestId !== playbackRequestId) return;
    await new Promise(resolve => requestAnimationFrame(resolve));
    await updateVideoBounds();
    await invoke("set_video_visible", {visible:!modalOpen});
    const startedAt = Date.now();
    playbackTimer = setInterval(async () => {
      try {
        const state = await invoke("get_playback_state");
        if (requestId !== playbackRequestId) {
          clearInterval(playbackTimer);
          playbackTimer = 0;
          return;
        }
        if (state.error) {
          if (!firstFrameLogged) {
            firstFrameLogged = true;
            logTiming("playback_error", state);
          }
          clearInterval(playbackTimer);
          playbackTimer = 0;
          if (!internetOnline && activeUrl) networkRecoveryUrl = activeUrl;
          await clearPlayback(requestId);
          if (!internetOnline) {
            setVideoMessage("Нет подключения к интернету", "Ожидаем восстановления сети…");
            setPlayerLoading(true, "Нет подключения к интернету");
          } else {
            setPlayerLoading(false);
            setVideoMessage("Ошибка воспроизведения", state.error);
          }
        } else if (internetOnline && state.playing && (
          quality === "audio_only" ||
          (state.hasVideo && (!state.statsAvailable || Number(state.displayedVideoFrames) > 0))
        )) {
          if (!firstFrameLogged) {
            firstFrameLogged = true;
            logTiming(quality === "audio_only" ? "audio_playing" : "video_ready", state);
          }
          clearInterval(playbackTimer);
          playbackTimer = 0;
          setControlsEnabled(true);
          networkRecoveryUrl = "";
          renderLiveTimers();
          invoke("set_video_visible", {visible:!modalOpen}).catch(() => {});
          window.__TAURI__.event.emit("player-overlay-pause-state", {paused:false}).catch(() => {});
          setPlayerLoading(false);
          hideVideoMessage();
          window.__TAURI__.event.emit("player-overlay-snapshot", {url:""}).catch(() => {});
          queueVideoBounds();
        } else if (Date.now() - startedAt > 45000) {
          if (!firstFrameLogged) {
            firstFrameLogged = true;
            logTiming("playback_start_timeout", state);
          }
          clearInterval(playbackTimer);
          playbackTimer = 0;
          if (!internetOnline && activeUrl) networkRecoveryUrl = activeUrl;
          await clearPlayback(requestId);
          if (!internetOnline) {
            setVideoMessage("Нет подключения к интернету", "Ожидаем восстановления сети…");
            setPlayerLoading(true, "Нет подключения к интернету");
          } else {
            setPlayerLoading(false);
            setVideoMessage("VLC не начал воспроизведение", "Проверьте подключение и попробуйте ещё раз");
          }
        }
      } catch (error) {
        clearInterval(playbackTimer);
        playbackTimer = 0;
        if (requestId !== playbackRequestId) return;
        if (!internetOnline && activeUrl) networkRecoveryUrl = activeUrl;
        await clearPlayback(requestId);
        if (!internetOnline) {
          setVideoMessage("Нет подключения к интернету", "Ожидаем восстановления сети…");
          setPlayerLoading(true, "Нет подключения к интернету");
        } else {
          setPlayerLoading(false);
          setVideoMessage("Ошибка воспроизведения", String(error));
        }
      }
    }, 250);
  } catch (error) {
    if (requestId !== playbackRequestId) return;
    if (!internetOnline && activeUrl) networkRecoveryUrl = activeUrl;
    await clearPlayback(requestId);
    if (!internetOnline) {
      setVideoMessage("Нет подключения к интернету", "Ожидаем восстановления сети…");
      setPlayerLoading(true, "Нет подключения к интернету");
    } else {
      setPlayerLoading(false);
      setVideoMessage("Не удалось открыть поток", String(error));
    }
    showMessage(String(error));
  }
}

async function clearPlayback(expectedRequestId = null) {
  if (expectedRequestId !== null && expectedRequestId !== playbackRequestId) return;
  playbackRequestId++;

  if (playbackTimer) {
    clearInterval(playbackTimer);
    playbackTimer = 0;
  }
  if (activeUrl) {
    const previousUrl = activeUrl;
    try {
      await invoke("capture_last_frame");
      await window.__TAURI__.event.emit("player-overlay-snapshot", {url:previousUrl});
    } catch {}
  }
  try {
    await invoke("stop_stream");
  } catch {}
  activeUrl = "";
  resetStreamTrafficSampler();
  document.body.classList.remove("controls-hidden");
  if (controlsTimer) {
    clearTimeout(controlsTimer);
    controlsTimer = 0;
  }
  for (const item of channelCards.values()) {
    item.card.classList.remove("active", "connecting", "connected");
  }
  for (const item of nasralCards.values()) {
    item.card.classList.remove("active", "connecting", "connected");
  }
  setControlsEnabled(false);
  renderLiveTimers();
}

async function togglePause() {
  if (!activeUrl || !playbackReady) return;
  try {
    const paused = await invoke("toggle_pause");
    window.__TAURI__.event.emit("player-overlay-pause-state", {paused}).catch(() => {});
  } catch (error) {
    showMessage(String(error));
  }
}

function showMessage(message) {
  $("modal-error").textContent = message;
  if (!activeUrl) setVideoMessage(message);
}

function formatNetworkRate(value) {
  if (value >= 1024 * 1024) return (value / 1024 / 1024).toFixed(1) + " MB/s";
  return Math.round(value / 1024) + " KB/s";
}

function formatNetworkTotal(value) {
  if (value >= 1024) return (value / 1024).toFixed(2) + " GB";
  return value.toFixed(0) + " MB";
}

function formatBytes(value) {
  const bytes = Math.max(0, Number(value) || 0);
  if (bytes >= 1024 * 1024 * 1024) return (bytes / 1024 / 1024 / 1024).toFixed(2) + " GB";
  if (bytes >= 1024 * 1024) return (bytes / 1024 / 1024).toFixed(1) + " MB";
  if (bytes >= 1024) return (bytes / 1024).toFixed(1) + " KB";
  return Math.round(bytes) + " B";
}

function resetStreamTrafficSampler() {
  streamTrafficLastRead = null;
  streamTrafficLastAt = 0;
  streamTrafficRate = 0;
}

async function updateStreamTraffic() {
  if (!activeUrl) {
    resetStreamTrafficSampler();
    return;
  }
  try {
    const playback = await invoke("get_playback_state");
    if (!playback.statsAvailable) return;
    const current = Number(playback.inputReadBytes) >>> 0;
    const now = performance.now();
    if (streamTrafficLastRead === null) {
      streamTrafficLastRead = current;
      streamTrafficLastAt = now;
      streamTrafficRate = 0;
      return;
    }
    const delta = (current - streamTrafficLastRead + 4294967296) % 4294967296;
    const elapsed = Math.max(0.001, (now - streamTrafficLastAt) / 1000);
    if (delta <= 512 * 1024 * 1024) {
      streamTrafficBytes += delta;
      streamTrafficRate = delta / elapsed;
    }
    streamTrafficLastRead = current;
    streamTrafficLastAt = now;
  } catch {}
}

async function updateSystemStats() {
  if (systemStatsRefreshing) return;
  systemStatsRefreshing = true;
  try {
    const stats = await invoke("get_system_stats");
    await updateStreamTraffic();
    const cpu = Number(stats.appCpuPercent || 0);
    const ram = Number(stats.appRamMb || 0);
    const item = $("system-stats");
    const downloadRate = Number(stats.networkDownloadBytesSec || 0);
    const uploadRate = Number(stats.networkUploadBytesSec || 0);
    const downloadTotal = Number(stats.networkSessionDownloadMb || 0);
    const uploadTotal = Number(stats.networkSessionUploadMb || 0);
    const connection = !stats.internetKnown ? "ПРОВЕРКА" : stats.internetOnline ? "ONLINE" : "OFFLINE";
    const latency = Number(stats.internetLatencyMs || 0);
    const connectionLine = "NET " + connection + (latency ? " · " + latency + " ms" : "");
    const pcLine = "ПК ↓ " + formatNetworkRate(downloadRate) + " ↑ " + formatNetworkRate(uploadRate);
    const streamLine = activeUrl
      ? "VLC ↓ " + formatNetworkRate(streamTrafficRate) + " · " + formatBytes(streamTrafficBytes)
      : "VLC —";
    item.textContent = "APP " + cpu.toFixed(1) + "% CPU · " + ram + " MB RAM\n" + connectionLine + "\n" + pcLine + " · " + streamLine;
    item.classList.toggle("network-offline", !!stats.internetKnown && !stats.internetOnline);
    item.title = [
      "Интернет: " + connection + (latency ? " · задержка " + latency + " мс" : ""),
      "Трафик всех сетевых адаптеров ПК: сейчас ↓ " + formatNetworkRate(downloadRate) + " · ↑ " + formatNetworkRate(uploadRate),
      "Системный трафик с запуска приложения: скачано " + formatNetworkTotal(downloadTotal) + " · отправлено " + formatNetworkTotal(uploadTotal),
      "VLC / текущий поток: скорость загрузки " + formatNetworkRate(streamTrafficRate) + " · принято с запуска приложения " + formatBytes(streamTrafficBytes),
      "Системные счётчики включают трафик других приложений. Счётчик VLC показывает прочитанные входящие байты медиапотока.",
      "Всё приложение: CPU " + cpu.toFixed(1) + "% · RAM " + ram + " MB · процессов " + Number(stats.processCount || 0),
      "Основной EXE + VLC: CPU " + Number(stats.mainProcessCpuPercent || 0).toFixed(1) + "% · RAM " + Number(stats.mainProcessRamMb || 0) + " MB",
      "WebView2: " + Number(stats.webview2ProcessCount || 0) + " процессов · CPU " + Number(stats.webview2CpuPercent || 0).toFixed(1) + "% · RAM " + Number(stats.webview2RamMb || 0) + " MB",
      "Streamlink: " + (stats.streamlinkRunning ? "запущен" : "не запущен") + " · CPU " + Number(stats.streamlinkCpuPercent || 0).toFixed(1) + "% · RAM " + Number(stats.streamlinkRamMb || 0) + " MB",
      "Лог: папка logs рядом с EXE"
    ].join("\n");
    applyInternetStatus(!!stats.internetKnown, !!stats.internetOnline);
  } catch {}
  finally {
    systemStatsRefreshing = false;
  }
}

function hideNasralNotification(clearQueue = false) {
  const toast = $("stream-notification");
  if (toast) toast.classList.remove("visible");
  if (nasralNotificationTimer) clearTimeout(nasralNotificationTimer);
  nasralNotificationTimer = 0;
  pendingNotificationUrl = "";
  notificationTarget = "";
  window.__TAURI__.event.emit("player-overlay-hide-notification").catch(() => {});
  if (clearQueue) notificationQueue = [];
}

function showNextNasralNotification() {
  if (pendingNotificationUrl || !notificationQueue.length) return;
  const next = notificationQueue.shift();
  if (!next || !["twitch", "kick"].includes(platformKey(next.url))) {
    showNextNasralNotification();
    return;
  }
  pendingNotificationUrl = next.url;
  const toast = $("stream-notification");
  if (activeUrl || networkRecoveryUrl) {
    notificationTarget = "overlay";
    window.__TAURI__.event.emit("stream-notification", next).catch(() => {});
  } else {
    notificationTarget = "main";
    if (!toast) {
      pendingNotificationUrl = "";
      notificationTarget = "";
      showNextNasralNotification();
      return;
    }
    $("notification-name").textContent = next.name;
    $("notification-platform").textContent = next.platform || "Прямой эфир начался";
    toast.classList.remove("visible");
    void toast.offsetWidth;
    toast.classList.add("visible");
  }
  nasralNotificationTimer = setTimeout(dismissNasralNotification, 10000);
}

function dismissNasralNotification() {
  if (nasralNotificationTimer) clearTimeout(nasralNotificationTimer);
  nasralNotificationTimer = 0;
  const toast = $("stream-notification");
  if (toast) toast.classList.remove("visible");
  window.__TAURI__.event.emit("player-overlay-hide-notification").catch(() => {});
  pendingNotificationUrl = "";
  notificationTarget = "";
  showNextNasralNotification();
}

function showNasralNotification(name, platform, url) {
  if (!["twitch", "kick"].includes(platformKey(url))) return;
  if (pendingNotificationUrl === url || notificationQueue.some(item => item.url === url)) return;
  notificationQueue.push({name, platform:platform || "", url});
  showNextNasralNotification();
}

$("notification-connect").addEventListener("click", () => {
  const url = pendingNotificationUrl;
  hideNasralNotification(true);
  if (url) startStream(url, globalQuality);
});
$("notification-close").addEventListener("click", dismissNasralNotification);

function openModal() {
  modalOpen = true;
  $("modal-error").textContent = "";
  $("channel-url").value = "";
  $("modal-backdrop").classList.remove("hidden");
  invoke("set_video_visible", {visible:false}).catch(() => {});
  queueVideoBounds();
  $("channel-url").focus();
}

function closeModal() {
  $("modal-backdrop").classList.add("hidden");
  modalOpen = false;
  invoke("set_video_visible", {visible:playbackReady && !!activeUrl}).catch(() => {});
  queueVideoBounds();
}

async function refreshChannels() {
  if (channelsRefreshing) return;
  channelsRefreshing = true;
  await Promise.all(channels.map(async entry => {
    try {
      const meta = await invoke("refresh_channel", {url:entry.url});
      setMeta(meta);
    } catch {
      if (!metadata.has(entry.url)) {
        setMeta({
          name: entry.name,
          url: entry.url,
          platform: platformName(entry.url),
          avatarData: null,
          avatarUrl: "",
          title: "",
          category: "",
          isLive: false,
          statusKnown: false,
          supported: platformSupported(entry.url)
        });
      }
    }
  }));
  channelsRefreshing = false;
}

async function loadInitialState() {
  try {
    const [entries, streamers, storedMetadata, startup, savedQuality] = await Promise.all([
      invoke("get_channels"),
      invoke("get_nasral"),
      invoke("get_metadata"),
      invoke("get_startup_info"),
      invoke("get_global_quality")
    ]);
    channels = entries || [];
    nasral = streamers || [];
    globalQuality = qualities.includes(savedQuality) ? savedQuality : "best";
    syncQualitySelectors();
    for (const meta of storedMetadata || []) metadata.set(meta.url, meta);

    for (const entry of channels) {
      const card = createChannelCard(entry);
      $("channel-list").append(card);
    }
    updateEmptyState();
    if (!startup.ready) {
      setVideoMessage("VLC не инициализирован", startup.error || "Проверьте папку VLC рядом с приложением");
    }
    refreshChannels();
  } catch (error) {
    setVideoMessage("Не удалось загрузить данные", String(error));
  }
}

function buildNasral() {
  $("nasral-panel").replaceChildren();
  nasralCards.clear();
  nasral.forEach((streamer, index) => {
    const card = createNasralCard(streamer);
    card.style.setProperty("--nasral-index", String(index));
    $("nasral-panel").append(card);
  });
}

async function updateVideoBounds() {
  const slot = $("video-slot");
  const rect = slot.getBoundingClientRect();
  try {
    const [position, scale] = await Promise.all([currentWindow.innerPosition(), currentWindow.scaleFactor()]);
    const bounds = {
      x: Math.round(rect.left * scale),
      y: Math.round(rect.top * scale),
      width: Math.max(0, Math.round(rect.width * scale)),
      height: Math.max(0, Math.round(rect.height * scale))
    };
    await invoke("set_video_bounds", bounds);
    await invoke("set_player_overlay_bounds", {
      x: position.x + bounds.x,
      y: position.y + bounds.y,
      width: bounds.width,
      height: bounds.height,
      visible: !!(activeUrl || networkRecoveryUrl) && !document.hidden && !modalOpen && bounds.width > 1 && bounds.height > 1
    });
  } catch {}
}

function queueVideoBounds() {
  if (videoObserver) return;
  videoObserver = requestAnimationFrame(() => {
    videoObserver = requestAnimationFrame(async () => {
      videoObserver = null;
      try {
        await updateVideoBounds();
      } catch {}
    });
  });
}

async function toggleFullscreen() {
  if (!playbackReady) return;
  isFullscreen = !isFullscreen;
  document.body.classList.toggle("fullscreen", isFullscreen);
  try {
    await invoke("window_toggle_fullscreen", {fullscreen:isFullscreen});
    window.__TAURI__.event.emit("player-overlay-fullscreen-state", {fullscreen:isFullscreen}).catch(() => {});
  } catch (error) {
    isFullscreen = !isFullscreen;
    document.body.classList.toggle("fullscreen", isFullscreen);
    window.__TAURI__.event.emit("player-overlay-fullscreen-state", {fullscreen:isFullscreen}).catch(() => {});
    showMessage(String(error));
  }
  await new Promise(resolve => setTimeout(resolve, 140));
  await updateVideoBounds();
}

function stopTitlebarDrag() {
  titlebarPointer = null;
  document.removeEventListener("pointermove", startTitlebarDrag);
  document.removeEventListener("pointerup", stopTitlebarDrag);
  document.removeEventListener("pointercancel", stopTitlebarDrag);
}

function startTitlebarDrag(event) {
  if (!titlebarPointer || event.pointerId !== titlebarPointer.id) return;
  const deltaX = event.screenX - titlebarPointer.x;
  const deltaY = event.screenY - titlebarPointer.y;
  if (Math.hypot(deltaX, deltaY) < 5) return;
  stopTitlebarDrag();
  currentWindow.startDragging().catch(() => {});
}

$("titlebar").addEventListener("pointerdown", event => {
  if (event.button !== 0 || event.target.closest(".window-actions,button")) return;
  stopTitlebarDrag();
  titlebarPointer = {id:event.pointerId,x:event.screenX,y:event.screenY};
  document.addEventListener("pointermove", startTitlebarDrag);
  document.addEventListener("pointerup", stopTitlebarDrag);
  document.addEventListener("pointercancel", stopTitlebarDrag);
});
$("titlebar").addEventListener("dblclick", event => {
  if (event.target.closest(".window-actions,button")) return;
  event.preventDefault();
  stopTitlebarDrag();
  invoke("window_toggle_maximize").catch(() => {});
});
document.addEventListener("contextmenu", event => event.preventDefault());
$("minimize").addEventListener("click", () => invoke("window_minimize"));
$("maximize").addEventListener("click", () => invoke("window_toggle_maximize"));
$("close").addEventListener("click", () => invoke("window_close"));
$("sidebar-toggle").addEventListener("click", () => {
  document.body.classList.toggle("sidebar-collapsed");
  $("sidebar-toggle").innerHTML = icon(document.body.classList.contains("sidebar-collapsed") ? svgPaths.chevronRight : svgPaths.chevronLeft);
  queueVideoBounds();
});
$("nasral-panel").addEventListener("transitionend", event => {
  if (event.target !== $("nasral-panel") || event.propertyName !== "max-height") return;
  if (nasralExpanded) {
    $("nasral-panel").style.maxHeight = "none";
    $("nasral-panel").style.overflow = "visible";
  }
});
$("nasral-toggle").addEventListener("click", async () => {
  nasralExpanded = !nasralExpanded;
  const section = $("event-section");
  const panel = $("nasral-panel");
  $("nasral-toggle").setAttribute("aria-expanded", String(nasralExpanded));
  section.classList.toggle("expanded", nasralExpanded);
  section.classList.remove("reveal");
  $("nasral-toggle").querySelector(".event-chevron").style.transform = nasralExpanded ? "rotate(180deg)" : "";
  if (nasralExpanded) {
    panel.style.overflow = "hidden";
    if (!nasral.length) {
      try {
        nasral = await invoke("get_nasral");
      } catch {}
    }
    if (!nasralCards.size) buildNasral();
    if (!nasralChecked) refreshNasralStatuses();
    else sortNasralCards();
    void section.offsetWidth;
    section.classList.add("reveal");
    requestAnimationFrame(() => { panel.style.maxHeight = panel.scrollHeight + "px"; });
    window.setTimeout(() => section.classList.remove("reveal"), Math.max(500, nasralCards.size * 35 + 400));
  } else {
    panel.style.overflow = "hidden";
    panel.style.maxHeight = panel.scrollHeight + "px";
    void panel.offsetHeight;
    panel.style.maxHeight = "0px";
  }
});
$("nasral-panel").style.maxHeight = "0px";
$("add-channel").addEventListener("click", openModal);
$("modal-close").addEventListener("click", closeModal);
$("modal-cancel").addEventListener("click", closeModal);
$("modal-backdrop").addEventListener("click", event => {
  if (event.target === $("modal-backdrop")) closeModal();
});
$("add-modal").addEventListener("submit", async event => {
  event.preventDefault();
  const raw = $("channel-url").value.trim();
  if (!raw) {
    $("modal-error").textContent = "Вставьте ссылку на канал";
    return;
  }
  try {
    const entry = await invoke("add_channel", {raw});
    channels.push(entry);
    const card = createChannelCard(entry);
    $("channel-list").append(card);
    updateEmptyState();
    closeModal();
    await refreshSingleChannel(entry.url);
  } catch (error) {
    $("modal-error").textContent = String(error);
  }
});
$("empty-quality").addEventListener("change", async () => {
  const quality = $("empty-quality").value;
  try {
    await invoke("set_global_quality", {quality});
    globalQuality = quality;
    syncQualitySelectors();
    if (activeUrl) startStream(activeUrl, globalQuality);
  } catch (error) {
    showMessage(String(error));
  }
});
listen("player-overlay-toggle-pause", togglePause);
listen("player-overlay-go-live", async () => {
  if (!activeUrl || !playbackReady) return;
  const requestId = ++playbackRequestId;
  playbackReady = false;
  renderLiveTimers();
  setVideoMessage("Переход к LIVE…", channelName(activeUrl));
  setPlayerLoading(true, "Переход к LIVE…", channelName(activeUrl));
  window.__TAURI__.event.emit("player-overlay-live-status", {state:"loading"}).catch(() => {});
  try {
    await invoke("go_live");
    if (requestId !== playbackRequestId) return;
    const startedAt = Date.now();
    playbackTimer = setInterval(async () => {
      if (requestId !== playbackRequestId) {
        clearInterval(playbackTimer);
        playbackTimer = 0;
        return;
      }
      const state = await invoke("get_playback_state");
      if (state.error) {
        clearInterval(playbackTimer);
        playbackTimer = 0;
        playbackReady = true;
        renderLiveTimers();
        window.__TAURI__.event.emit("player-overlay-live-status", {state:"error"}).catch(() => {});
        setPlayerLoading(false);
        setVideoMessage("Ошибка перехода к LIVE", state.error);
      } else if (state.playing && (state.hasVideo || state.hasTime)) {
        clearInterval(playbackTimer);
        playbackTimer = 0;
        playbackReady = true;
        renderLiveTimers();
        window.__TAURI__.event.emit("player-overlay-live-status", {state:"ready"}).catch(() => {});
        setPlayerLoading(false);
        hideVideoMessage();
      } else if (Date.now() - startedAt > 45000) {
        clearInterval(playbackTimer);
        playbackTimer = 0;
        setVideoMessage("Не удалось перейти к LIVE", "Поток не начал воспроизведение");
        playbackReady = true;
        window.__TAURI__.event.emit("player-overlay-live-status", {state:"error"}).catch(() => {});
        setPlayerLoading(false);
      }
    }, 300);
  } catch (error) {
    if (requestId !== playbackRequestId) return;
    playbackReady = true;
    renderLiveTimers();
    window.__TAURI__.event.emit("player-overlay-live-status", {state:"error"}).catch(() => {});
    setPlayerLoading(false);
    setVideoMessage("Ошибка перехода к LIVE", String(error));
  }
});
listen("player-overlay-toggle-fullscreen", () => {
  if (playbackReady) toggleFullscreen();
});
listen("player-overlay-quality-changed", event => {
  const quality = event.payload;
  if (!qualities.includes(quality)) return;
  globalQuality = quality;
  syncQualitySelectors();
  if (activeUrl) startStream(activeUrl, globalQuality);
});
listen("player-overlay-ready", async () => {
  updatePlayerOverlayInfo();
  const loadingUrl = activeUrl || networkRecoveryUrl;
  if (loadingUrl && !playbackReady) {
    await setPlayerLoading(true, internetOnline ? "Подключение к потоку…" : "Нет подключения к интернету").catch(() => {});
    await window.__TAURI__.event.emit("player-overlay-snapshot", {url:loadingUrl}).catch(() => {});
  } else {
    await window.__TAURI__.event.emit("player-overlay-snapshot", {url:""}).catch(() => {});
  }
});
listen("player-overlay-connect-notification", event => {
  const url = event.payload?.url;
  hideNasralNotification(true);
  if (url) startStream(url, globalQuality);
});
listen("player-overlay-notification-dismissed", dismissNasralNotification);
listen("internet-status", event => {
  applyInternetStatus(!!event.payload?.known, event.payload?.online);
});
setInterval(renderLiveTimers, 1000);
setInterval(updateSystemStats, 2000);
updateSystemStats();
document.addEventListener("visibilitychange", queueVideoBounds);
listen("tauri://resize", queueVideoBounds);
listen("tauri://move", queueVideoBounds);
window.addEventListener("resize", queueVideoBounds);
window.addEventListener("keydown", event => {
  if (event.key === "Escape") {
    if (!$("modal-backdrop").classList.contains("hidden")) closeModal();
    else if (isFullscreen) toggleFullscreen();
  }
});

function syncQualitySelectors() {
  const empty = $("empty-quality");
  if (empty && empty.value !== globalQuality) empty.value = globalQuality;
}

async function refreshSingleChannel(url) {
  try {
    const meta = await invoke("refresh_channel", {url});
    setMeta(meta);
  } catch (error) {
    showMessage(String(error));
  }
}

async function refreshActiveChannel() {
  if (!activeUrl || activeMetaRefreshing) return;
  activeMetaRefreshing = true;
  try {
    const meta = await invoke("refresh_channel", {url:activeUrl});
    setMeta(meta);
  } catch {} finally {
    activeMetaRefreshing = false;
  }
}

setInterval(() => {
  if (document.hidden) return;
  const activeIsInExpandedNasral = activeUrl && nasralExpanded && nasral.some(streamer => streamer.urls.includes(activeUrl));
  if (activeUrl && !activeIsInExpandedNasral) refreshActiveChannel();
  else if (!activeUrl && !channelsRefreshing) refreshChannels();
  if (nasralExpanded && !nasralRefreshing) refreshNasralStatuses();
}, 20000);

new ResizeObserver(queueVideoBounds).observe($("video-slot"));
loadInitialState();
