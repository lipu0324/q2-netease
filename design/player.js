"use strict";
// Rendered on the same 375 × 320 coordinate system as the card app.
const $ = (selector) => document.querySelector(selector);
const app = $("#app"),
  screenRoot = $("#screen"),
  hint = $("#hint");
const escapeText = (value) =>
  String(value).replace(
    /[&<>"']/g,
    (ch) =>
      ({
        "&": "&amp;",
        "<": "&lt;",
        ">": "&gt;",
        '"': "&quot;",
        "'": "&#39;",
      })[ch],
  );
const paths = {
  wave: "M3 9v6m4.5-12v18M12 7v10m4.5-12v14M21 9v6",
  back: "M15.5 4l-8 8 8 8",
  more: "M9 5l7 7-7 7",
  heart:
    "M20.5 5.3A5.6 5.6 0 0 0 12 6.5a5.6 5.6 0 0 0-8.5-1.2C1 7.6 1 11.5 3.7 14L12 22l8.3-8c2.7-2.5 2.7-6.4.2-8.7Z",
  radio:
    "M4 9l14-7M4 8h16a2.2 2.2 0 0 1 2 2v9a2.2 2.2 0 0 1-2 2H4a2 2 0 0 1-2-2v-9a2 2 0 0 1 2-2Zm8 6.5a3.2 3.2 0 1 0-6.4 0 3.2 3.2 0 1 0 6.4 0ZM16 12h3m-2 5h1",
  arrow: "M5 12h14m-6-6 6 6-6 6",
  folder: "M2 5h7l3 3h10v12H2ZM2 11h20",
  star: "M12 2l3.2 6.5 7.3 1-5.3 5.2 1.2 7.3L12 18.5 5.6 22l1.2-7.3-5.3-5.2 7.3-1Z",
  search: "M17 10A7.3 7.3 0 1 1 2.4 10 7.3 7.3 0 0 1 17 10Zm-2 5 7 7",
  pulse: "M2 12h4l3-8 4 16 4-12 2 4h3",
  ordered: "M2 6h12M2 12h12M2 18h12m4-9 4 3-4 3Z",
  repeat: "M3 12V7h17l-4-4M21 12v5H4l4 4",
  single: "M3 12V6h17l-3-3M21 12v6H4l3 3M10 11l2-2v6",
  shuffle: "M2 6h4l3 4m6 4 3 4h4l-2-2M2 18h4l12-12h4l-2 2",
  queue: "M2 6h19M2 12h10M2 18h8m6-8 6 4-6 4Z",
  play: "M6.5 4 20 12 6.5 20Z",
  pause: "M7 4h3v16H7ZM15 4h3v16h-3Z",
  plus: "M4 12h16M12 4v16",
  cross: "M6 6l12 12M6 18 18 6",
  trash: "M3 5h18M9 2h6M5 8l1 13h12l1-13M10 10v8m4-8v8",
  refresh: "M20 9a8.5 8.5 0 1 0 0 7M20 3v6h-6",
  equalizer: "M3 6h18M3 12h18M3 18h18M8 4v4m8 2v4m-8 2v4",
  user: "M16 7a4 4 0 1 1-8 0 4 4 0 1 1 8 0ZM4 21v-1a8 6 0 0 1 16 0v1Z",
  clock: "M21 12a9 9 0 1 1-18 0 9 9 0 1 1 18 0Zm-9-5v5l4 2",
  power: "M7 5a9 9 0 1 0 10 0M12 2v10",
  note: "M9 17a3.5 3.5 0 1 1-7 0 3.5 3.5 0 1 1 7 0Zm0 0V5l11-2v12m0 0a3.5 3.5 0 1 1-7 0 3.5 3.5 0 1 1 7 0Z",
};
function icon(name) {
  const fill = ["play", "pause"].includes(name) ? 'fill="currentColor"' : "";
  return `<svg class="${name === "more" ? "chev" : ""}" aria-hidden="true" viewBox="0 0 24 24"><path ${fill} d="${paths[name]}"/></svg>`;
}
function button(action, content, cls = "", label = "", attrs = "") {
  const aria = label ? `aria-label="${escapeText(label)}"` : "";
  return `<button type="button" class="${cls}" data-action="${escapeText(action)}" ${aria} ${attrs}>${content}</button>`;
}
function tool(action, glyph, label, cls = "") {
  return button(action, icon(glyph), cls, label);
}
function landscape(seed) {
  const palettes = [
    ["#74878d", "#f0bda8", "#d4b1a6", "#617a83", "#223b4e", "#112432"],
    ["#23294d", "#826fc0", "#e18aa1", "#4e4382", "#243366", "#101534"],
    ["#0c2844", "#326496", "#79aacc", "#254c75", "#162e56", "#091631"],
    ["#235457", "#a8c3a0", "#ffe8b4", "#55796e", "#204b47", "#112c36"],
  ];
  const p = palettes[seed];
  let state = seed * 97 + 7;
  const rand = () => (state = (Math.imul(state, 1664525) + 1013904223) >>> 0) / 4294967296;
  let art = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 400 400" width="400" height="400">
    <defs><linearGradient id="s" x2="0" y2="1"><stop stop-color="${p[0]}"/><stop offset=".67" stop-color="${p[1]}"/><stop offset="1" stop-color="${p[2]}"/></linearGradient></defs>
    <path fill="url(#s)" d="M0 0h400v400H0z"/>`;
  const sx = [264, 116, 247, 161][seed];
  for (let i = 0; i < 110; ++i)
    art += `<circle cx="${~~(400 * rand())}" cy="${~~(230 * rand())}" r="${(0.2 + rand() * 0.95).toFixed(2)}" fill="#fff" opacity="${rand().toFixed(2)}"/>`;
  for (const [r, a] of [
    [86, 0.06],
    [66, 0.13],
    [47, 0.96],
  ])
    art += `<circle cx="${sx}" cy="124" r="${r}" fill="#fff1da" opacity="${a}"/>`;
  for (let k = 0; k < 5; k++) {
    let d = "M-4 401";
    const phase = rand() * 5;
    for (let x = -4; x <= 404; x += 4) {
      const h =
        195 + 32 * k + 30 * Math.sin(x * 0.015 + phase) + 12 * Math.sin(x * 0.045 + k) + rand() * 7;
      d += ` L${x} ${~~h}`;
    }
    art += `<path fill="${p[Math.min(5, 3 + Math.floor(k / 2))]}" opacity="${0.48 + k * 0.13}" d="${d} L404 401 Z"/>`;
  }
  if (seed === 2) {
    art += `<path fill="#132442" d="M0 265H400V400H0Z"/>`;
    for (let i = 0; i < 130; i++) {
      const y = 265 + rand() * 135,
        x = sx + (rand() - 0.5) * (y - 193);
      art += `<path stroke="#abcfff" opacity="${(rand() * 0.56).toFixed(2)}" d="M${~~x} ${~~y}h${~~(2 + 24 * rand())}"/>`;
    }
  }
  if (seed === 3)
    for (let i = 0; i < 32; i++) {
      const x = ~~(400 * rand()),
        y = ~~(215 + 110 * rand());
      art += `<path fill="#0b292a" d="M${x} ${y}l-12 60h4l-10 45h8l-15 85h50l-15-85h8l-10-45h4Z"/>`;
    }
  return "data:image/svg+xml;charset=utf-8," + encodeURIComponent(art + "</svg>");
}
const tracks = [
  [
    "潮汐来信",
    "海岸线乐队",
    assets.tide,
    214,
    "chaoxi laixin",
    "灯塔亮起的瞬间|小船越过地平线|暮色轻轻落在海面|潮汐带来远方的信|晚风吹过安静的夏天|海鸟向着星光飞去|明天再听浪花说一遍",
  ],
  [
    "雾起南山",
    "黎川",
    landscape(0),
    237,
    "wuqi nanshan",
    "雾从树顶升起|缠住山谷的黎明|你走过那片松林|留下的只有风声|石阶还带着露水|脚步落进回音|等天光翻过山顶",
  ],
  [
    "仲夏夜航",
    "迢远电台",
    landscape(1),
    196,
    "zhongxia yehang",
    "海风停在七月|夜色靠近窗边|路灯连成一条线|月亮漂向港湾|你说还有很远|我说正好慢一点|等风再次扬起帆",
  ],
  [
    "星河入海",
    "木棉",
    landscape(2),
    263,
    "xinghe ruhai",
    "一颗星坠入深蓝|看潮声一层层漫开|光从指缝间流走|星河慢慢汇入海|此刻只想靠近|沙滩上渺小的我们|让时间绕过海岸",
  ],
  [
    "落日余温",
    "星野与风",
    assets.dusk,
    208,
    "luori yuwen feng",
    "向晚的橘子色|染亮了旧车站|口袋里的车票|还留着落日余温|把今天折成信|寄给明天的风|慢一点也没有关系",
  ],
  [
    "风吹过旷野",
    "原野",
    landscape(3),
    241,
    "feng chuiguo kuangye",
    "风从远处吹来|树影落在脚边|越过静默的河岸|听见旷野的呼吸|每一片叶都知道|春天走过的方向|一切都在慢慢生长",
  ],
].map(([name, artist, cover, duration, spelling, text], id) => ({
  name,
  artist,
  cover,
  duration,
  spelling,
  id,
  lines: text.split("|"),
}));
const all = tracks.map((t) => t.id);
const collections = [
  ["暮色里的旋律", [0, 4, 3, 2]],
  ["漫长的夏天", [2, 5, 0, 3]],
  ["沿海公路", [3, 0, 1, 4]],
  ["独自旅行", [5, 4, 1]],
  ["窗边的雨声", [1, 5, 3, 0, 2]],
  ["海风吹来", [0, 2, 3, 5]],
  ["傍晚散步", [4, 1, 5]],
];
const qualities = ["128 kbps", "320 kbps", "无损", "Hi-Res"];
let quality = 0;
const modes = ["顺序播放", "列表循环", "单曲循环", "随机播放", "心动模式"];
const modeIcon = ["ordered", "repeat", "single", "shuffle", "pulse"];
const playerPages = ["playing", "lyrics", "details"];
let page = { id: "home" },
  stack = [],
  queue = [],
  savedQueue = null,
  recommendations = new Set(),
  at = -1,
  liked = new Set([3, 5]);
let playing = false,
  seconds = 0,
  clock = 0,
  order = 0,
  radio = false;
let search = "",
  digits = "",
  mode = 0,
  choicePage = 0,
  recent = [],
  toastTimer;
const current = () => tracks[queue[at]];
const inPlayer = () => playerPages.includes(page.id);
function time(value) {
  const two = (n) => String(Math.floor(n)).padStart(2, "0");
  return two(value / 60) + ":" + two(value % 60);
}
function position() {
  return seconds + (playing ? (performance.now() - clock) / 1000 : 0);
}
function start(offset = 0, resume = true) {
  seconds = offset;
  playing = resume;
  clock = performance.now();
  if (playing && current()) synth.play(current().id, seconds);
  else synth.stop();
}
function toggle() {
  if (!current()) return;
  const pos = position();
  start(pos >= current().duration ? 0 : pos, !playing);
  refresh();
}
function step(d, auto = false) {
  if (!current()) return;
  let next = at + d;
  if (order === 2 && auto && !radio) next = at;
  else if (order === 3 && queue.length > 1 && !radio)
    next = (at + 1 + Math.floor(Math.random() * (queue.length - 1))) % queue.length;
  if (auto && next >= queue.length && !radio && order === 0) {
    start(current().duration, false);
    refresh();
    return;
  }
  at = (next + queue.length) % queue.length;
  start();
  if (page.id === "queue") page.selection = at;
  render();
}
function toast(text) {
  hint.textContent = text;
  hint.classList.add("show");
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => hint.classList.remove("show"), 1500);
}
function go(id, extra = {}) {
  page.scroll = $(".scroller")?.scrollTop || 0;
  stack.push(page);
  page = { id, ...extra };
  render();
}
function back() {
  if (stack.length) page = stack.pop();
  else if (page.id === "home") page = { id: "background" };
  else return;
  render();
}
function cycle(d = 1) {
  const i = playerPages.indexOf(page.id);
  if (i < 0) return;
  page.id = playerPages[(i + d + 3) % 3];
  render();
}
function openPlayer() {
  if (!current()) return;
  let prior = stack.length - 1;
  while (prior >= 0 && !playerPages.includes(stack[prior].id)) prior--;
  if (prior < 0) go("details");
  else {
    page = stack[prior];
    stack.length = prior;
    render();
  }
}
function list() {
  if (page.id === "queue") return queue;
  if (page.source === "liked") return [...liked];
  return page.ids || [];
}
function openQueue() {
  if (page.id === "queue") back();
  else if (current()) go("queue", { title: "播放队列", selection: at });
}
function select(i) {
  if (page.id !== "queue") {
    savedQueue = null;
    if (order === 4) order = 0;
    if (page.source === "heartbeat") order = 4;
    queue = [...list()];
    recommendations = page.recommended || new Set();
    radio = page.source === "radio";
  }
  at = i;
  page.selection = i;
  start();
  openPlayer();
}
function clearQueue() {
  start(0, false);
  queue = [];
  savedQueue = null;
  if (order === 4) order = 0;
  recommendations = new Set();
  at = -1;
  radio = false;
  while (stack.length && (page.id === "queue" || inPlayer())) page = stack.pop();
  render();
  toast("队列已清空");
}
function remove(i) {
  if (queue.length === 1) return clearQueue();
  queue.splice(i, 1);
  if (i === at) {
    at = Math.min(at, queue.length - 1);
    start();
  } else if (i < at) at--;
  page.selection = at;
  render();
}
function changeMode() {
  const details = page.id === "details";
  if (radio) {
    if (!details) return toast("私人漫游自动续播");
    radio = false;
    order = 0;
  } else if (order === 4) {
    if (savedQueue) {
      const id = current().id;
      queue = savedQueue.tracks;
      recommendations = savedQueue.recommendations;
      at = id === queue[savedQueue.at] ? savedQueue.at : queue.indexOf(id);
      if (at < 0) {
        at = savedQueue.at + 1;
        queue.splice(at, 0, id);
      }
      savedQueue = null;
      if (page.id === "queue") page.selection = at;
    }
    order = 0;
  } else if (details && order === 3) {
    savedQueue = { tracks: queue, at, recommendations };
    const seed = current().id;
    queue = [seed, ...all.filter((id) => id !== seed)];
    recommendations = new Set(queue.slice(1).filter((id) => !liked.has(id)));
    at = 0;
    order = 4;
  } else if (details && order === 0) order = 2;
  else order = (order + 1) % 4;
  render();
  toast(modes[order]);
}
function header(title, extra = "") {
  return `<header class="bar">${tool("back", "back", "返回")}<h2>${escapeText(title)}</h2>${extra}</header>`;
}
function mini(expanded = false) {
  const t = current();
  if (!t) return "";
  const brief = `<img src="${t.cover}" alt=""><span class="grow"><strong class="truncate">${t.name}</strong><small class="truncate">${t.artist}</small></span>`;
  const bar = `<div class="mini ${expanded ? "" : "glass smoke"}">
    ${expanded ? "" : '<div class="line"></div>'}
    ${button("player", brief, "brief grow")}
    ${tool("toggle", playing ? "pause" : "play", playing ? "暂停" : "播放", "toggle")}
    ${tool("queue", "queue", expanded ? "收起队列" : "播放队列")}
  </div>`;
  return expanded
    ? `<section class="now glass smoke">
    <div class="seek"><div class="times"><span id="elapsed"></span><span>${time(t.duration)}</span></div>
    <input type="range" id="progress" aria-label="播放位置" min="0" max="${t.duration}" value="0" step=".1"></div>${bar}</section>`
    : bar;
}
function home() {
  const day = new Intl.DateTimeFormat("zh-CN", {
    month: "long",
    day: "numeric",
    weekday: "short",
  }).format(new Date());
  const tile = button(
    "daily",
    `<img src="${assets.dusk}" alt=""><small>${day}</small>
     <span class="daily-title">每日推荐</span><span class="arrow">${icon("arrow")}</span>`,
    "tile glass daily",
  );
  const rows = [
    ["liked", "heart", "我喜欢"],
    ["radio", "radio", "私人漫游"],
    ["created", "folder", "创建的歌单"],
    ["saved", "star", "收藏的歌单"],
  ]
    .map(([id, ic, title]) => button(id, icon(ic) + title + icon("more")))
    .join("");
  return `<div class="view home ${current() ? "with-mini" : ""}">
    <header class="brand"><h1 class="grow">网易云音乐</h1>
    ${tool("find", "search", "搜索音乐")}${tool("options", "equalizer", "设置")}</header>
    ${tile}<nav class="library">${rows}</nav>${mini()}</div>`;
}
function browse() {
  const isQueue = page.id === "queue";
  const extras = isQueue
    ? tool("order", modeIcon[order], modes[order], "mode") + tool("clearQueue", "trash", "清空队列")
    : (page.source === "liked" && liked.size
        ? button("heartbeat", icon("heart") + "心动模式", "heartbeat glass")
        : "") + tool("refresh", "refresh", "重新加载", "refresh round glass");
  const rows = list()
    .map((id, i) => {
      const live = isQueue ? at === i : current()?.id === id,
        selected = (page.selection || 0) === i;
      const rowClass = "row " + (selected ? "selected" : "");
      if (page.id === "lists") {
        const [name, ids] = collections[id];
        const album = `<img class="thumb" alt="" src="${tracks[ids[0]].cover}"><span class="grow truncate">${name}</span>
      <small class="duration">${ids.length} 首</small>${icon("more")}`;
        return `<div class="${rowClass}">${button("album:" + id, album, "track")}</div>`;
      }
      const t = tracks[id];
      const badge = (isQueue ? recommendations : page.recommended)?.has(id)
        ? '<b class="recommendation">荐</b>' : "";
      const text = `<span class="index">${live ? icon("wave") : i + 1}</span>
      <span class="grow meta"><span style="font-weight:${live || selected ? 650 : 400}">${badge}${t.name}</span>
      <small>${t.artist}</small></span><span class="duration">${time(t.duration)}</span>`;
      const edit = isQueue
        ? tool("remove:" + i, "cross", "移除" + t.name)
        : tool("add:" + i, "plus", "追加" + t.name);
      return `<div class="${rowClass}">${button("select:" + i, text, "track")}${edit}</div>`;
    })
    .join("");
  const empty = `<div class="empty">${icon("note")}${page.source === "search" ? "没有找到匹配的歌曲" : "这里还没有内容"}${button("back", "返回", "glass")}</div>`;
  return `<div class="view feed">${header(page.title, extras)}
    ${rows ? '<section class="scroller">' + rows + "</section>" : empty}${mini(isQueue)}</div>`;
}
function lines(t, compact) {
  const lines = t.lines
    .map(
      (text, i) =>
        `<div class="verse ${text.length >= 9 ? "long" : ""}" data-line="${i}"><span>${text}</span></div>`,
    )
    .join("");
  return `<div class="lyrics ${compact ? "compact" : ""}"><div class="roll">${lines}</div></div>`;
}
function player() {
  const t = current(),
    likedNow = liked.has(t.id);
  const art = `<img src="${t.cover}" alt="${t.name} · ${t.artist}" class="artwork">`;
  const heart = button(
    "heart",
    icon("heart"),
    "heart round glass",
    likedNow ? "取消喜欢" : "喜欢",
    `aria-pressed="${likedNow}"`,
  );
  const mode = tool("order", radio ? "radio" : modeIcon[order], radio ? "私人漫游" : modes[order],
    "glass" + (order === 4 && !radio ? " pulse" : ""));
  const rate = button("quality", qualities[quality].replace(" kbps", "K"), "glass rate", "音质 " + qualities[quality]);
  const detail = `<div class="split"><img src="${t.cover}" alt="${t.name}"><strong>${t.name}</strong>
    <small class="truncate">${t.artist}</small>
    <div class="detail-actions">${mode}${heart}${rate}</div></div>${lines(t, true)}`;
  const body = page.id === "playing" ? art : page.id === "lyrics" ? lines(t, false) : detail;
  return `<div class="player view" data-action="cycle" aria-label="轻点切换封面、歌词和播放详情" tabindex="0">${body}</div>`;
}
function options() {
  const items = [
    ["quality", "equalizer", "在线音质", qualities[quality]],
    ["order", modeIcon[order], "播放模式", radio ? "私人漫游" : modes[order]],
    ["forget", "clock", "清空搜索历史", ""],
    ["ask", "user", "退出登录", "云端旅人"],
    ["close", "power", "停止并退出", ""],
  ]
    .map(([id, ic, title, subtitle]) =>
      button(
        id,
        icon(ic) + title + `<small>${subtitle}</small>` + icon("more"),
        id === "ask" ? "danger" : "",
      ),
    )
    .join("");
  return `<div class="view">${header("设置")}<section class="options glass">${items}</section><div class="version">Q2 Netease　 /　 0.4.3</div></div>`;
}
function promptPage() {
  if (page.id === "background") {
    const song = current();
    return `<div class="view"><div class="dialog"><h2>流媒体</h2>
      <p id="background-song">${song ? song.name + " · " + time(position()) : "选择应用"}</p>
      <div class="actions">${button("restore", "网易云音乐", "coral")}</div>
      </div></div>`;
  }
  const leaving = page.id === "logout",
    signedOut = page.id === "signedOut";
  const title = leaving ? "退出当前账号？" : signedOut ? "网易云音乐" : "已关闭应用";
  const body = leaving
    ? "将清除原型中的收藏和搜索记录"
    : signedOut
      ? "使用示例账号体验播放与收藏"
      : "已停止播放示例音乐";
  const actions = leaving
    ? button("back", "取消", "glass coral") + button("exit", "退出登录", "glass")
    : button("restart", signedOut ? "使用示例账号" : "重新打开", "glass coral");
  return `<div class="view"><div class="glass smoke dialog"><h2>${title}</h2><p>${body}</p><div class="actions">${actions}</div></div></div>`;
}
const dictionary = new Map();
for (const line of assets.pinyin.trim().split("\n")) {
  const [pinyin, values] = line.trim().split(" ");
  const key = Array.from(pinyin, (ch) => "22233344455566677778889999"[ch.charCodeAt(0) - 97]).join("");
  if (!dictionary.has(key)) dictionary.set(key, []);
  dictionary.get(key).push({ pinyin, values });
}
function candidates() {
  const entries = dictionary.get(digits) || [];
  const chars = new Set(entries.flatMap((x) => [...x.values]));
  const priority = Array.from(
    new Set("风潮汐来信海歌月光星云山晚夏夜" + tracks.map((t) => t.name + t.artist).join("")),
  );
  const ordered = Array.from(new Set([...priority.filter((c) => chars.has(c)), ...chars]));
  return {
    hint: entries.map((x) => x.pinyin).join(" · ") || digits,
    chars: ordered,
    choices: ordered.slice(choicePage * 7, choicePage * 7 + 7),
  };
}
function keyboard() {
  const data = candidates();
  const key = (value, label = value) => button("key:" + value, escapeText(label), "glass");
  let content = "";
  if (digits) {
    content += choicePage ? key("prev", "‹") : "<span style='flex:1'></span>";
    content += data.choices.map((c) => key(c)).join("");
    if (data.chars.length > 7 * (choicePage + 1)) content += key("next", "›");
  } else
    content = recent
      .slice(0, 3)
      .map((q, i) => button("history:" + i, `<span class="truncate">${escapeText(q)}</span>`, "glass"))
      .join("");
  const tip = digits
    ? data.hint
    : recent.length
      ? "最近搜索"
      : mode === 0
        ? "拼音按数字输入，如 3364 → 风"
        : mode === 1
          ? "输入歌名或歌手的英文或拼音"
          : "输入数字";
  const rows =
    mode === 1
      ? ["qwertyuiop", "asdfghjkl", "zxcvbnm"].map(
          (s, i) =>
            Array.from(s, (k) => key(k, k.toUpperCase())).join("") + (i === 2 ? key("del", "删") : ""),
        )
      : ["123", "456", "789"].map((s) =>
          Array.from(s, (n) =>
            key(
              n,
              mode === 2
                ? n
                : ["", "空格", "2 ABC", "3 DEF", "4 GHI", "5 JKL", "6 MNO", "7 PQRS", "8 TUV", "9 WXYZ"][
                    n
                  ],
            ),
          ).join(""),
        );
  rows.push(
    mode === 1
      ? key("numbers", "123") + key("space", "空格") + key("pinyin", "拼音")
      : mode === 2
        ? key("pinyin", "拼音") + key("0") + key("del", "删除")
        : key("abc", "ABC") + key("numbers", "123") + key("del", "删除"),
  );
  return `<div class="view">
    <div class="searchbar">${tool("back", "back", "返回")}<div class="grow glass smoke searchbox">${icon("search")}
    <input id="query" type="text" inputmode="none" autocomplete="off" maxlength="32" aria-label="歌名、歌手" placeholder="歌名、歌手" value="${escapeText(search)}"></div>
    ${button("submit", "搜索", "glass coral")}</div>
    <section class="suggestions"><div class="tip"><span class="truncate">${escapeText(tip)}</span>
    ${!digits && recent.length ? button("forget", "清空", "glass") : ""}</div>
    <div class="candidates ${digits ? "" : "recent"}">${content}</div></section>
    <div class="keyset">${rows.map((row, i) => `<div class="keyrow ${mode === 1 && i < 3 ? "alpha" : ""}">${row}</div>`).join("")}</div>
    </div>`;
}
function submit(text = search) {
  if (digits && candidates().choices.length) text += candidates().choices[0];
  search = text.trim();
  digits = "";
  choicePage = 0;
  if (!search) return toast("请输入歌名或歌手");
  recent = [search, ...recent.filter((x) => x !== search)].slice(0, 8);
  const q = search.toLowerCase().replace(/\s/g, "");
  const ids = all.filter((id) => {
    const t = tracks[id];
    return (t.name + t.artist + t.spelling).toLowerCase().replace(/\s/g, "").includes(q);
  });
  go("songs", { source: "search", title: search, ids });
}
function typeKey(key) {
  const modes = { abc: 1, pinyin: 0, numbers: 2 };
  if (key === "prev" || key === "next") choicePage += key === "next" ? 1 : -1;
  else {
    choicePage = 0;
    if (key in modes) {
      mode = modes[key];
      digits = "";
    } else if (key === "del") {
      if (digits) digits = digits.slice(0, -1);
      else search = [...search].slice(0, -1).join("");
    } else if (mode === 0 && /^[2-9]$/.test(key)) digits = (digits + key).slice(0, 6);
    else {
      search = (search + (key === "space" || (key === "1" && mode === 0) ? " " : key)).slice(0, 32);
      digits = "";
    }
  }
  render();
}
function activate(action) {
  const [kind, arg] = action.split(":");
  const i = Number(arg);
  switch (kind) {
    case "back":
      return back();
    case "options":
      return go("options");
    case "daily":
      return go("songs", { title: "每日推荐", ids: all, source: "daily" });
    case "liked":
      return go("songs", { title: "我喜欢的音乐", source: "liked" });
    case "heartbeat": {
      // Fictional local tracks illustrate the UI. No account requests are made.
      const seed = liked.has(current()?.id) ? current().id : [...liked][0];
      if (seed === undefined) return;
      const ids = [seed, ...all.filter((id) => id !== seed)];
      const recommended = new Set(ids.filter((id) => !liked.has(id)));
      go("songs", { title: "心动模式", ids, source: "heartbeat", recommended });
      return select(0);
    }
    case "radio":
      return go("songs", { title: "私人漫游", ids: [3, 1, 4, 5, 2, 0], source: "radio" });
    case "created":
      return go("lists", { title: "创建的歌单", ids: [0, 1, 2, 3, 4] });
    case "saved":
      return go("lists", { title: "收藏的歌单", ids: [5, 6] });
    case "album":
      return go("songs", { title: collections[i][0], ids: collections[i][1] });
    case "find":
      search = "";
      digits = "";
      mode = choicePage = 0;
      return go("find");
    case "submit":
      return submit();
    case "history":
      return submit(recent[i]);
    case "key":
      return typeKey(arg);
    case "forget":
      recent = [];
      render();
      return toast("已清空搜索历史");
    case "select":
      return select(i);
    case "add":
      if (radio) return toast("私人漫游使用独立队列");
      if (queue.length >= 600) return toast("队列已满");
      queue.push(list()[i]);
      if (at < 0) {
        at = 0;
        start();
      }
      render();
      return toast("已加入播放队列");
    case "remove":
      return remove(i);
    case "clearQueue":
      return clearQueue();
    case "queue":
      return openQueue();
    case "toggle":
      return toggle();
    case "player":
      return openPlayer();
    case "cycle":
      return cycle();
    case "heart": {
      const id = current().id;
      if (liked.has(id)) liked.delete(id);
      else liked.add(id);
      const button = $(".heart");
      button.setAttribute("aria-pressed", liked.has(id));
      button.setAttribute("aria-label", liked.has(id) ? "取消喜欢" : "喜欢");
      return;
    }
    case "order":
      return changeMode();
    case "quality":
      quality = (quality + 1) % qualities.length;
      render();
      return toast("演示音质设置 · 合成音频不变");
    case "refresh":
      if (page.source === "radio") {
        page.ids = [...page.ids.slice(2), ...page.ids.slice(0, 2)];
        page.selection = 0;
      }
      render();
      return toast("已刷新");
    case "ask":
      return go("logout");
    case "exit":
    case "close":
      if (kind === "exit") {
        recent = [];
        liked = new Set([3, 5]);
        order = 0;
      }
      start(0, false);
      at = -1;
      queue = [];
      savedQueue = null;
      if (order === 4) order = 0;
      radio = false;
      stack = [];
      page = { id: kind === "exit" ? "signedOut" : "closed" };
      return render();
    case "restore":
      stack = [];
      page = { id: "home" };
      return current() ? openPlayer() : render();
    case "restart":
      stack = [];
      page = { id: "home" };
      return render();
  }
}
function refresh() {
  const t = current();
  if (!t) return;
  const pos = position();
  const background = $("#background-song");
  if (background) background.textContent = t.name + " · " + time(pos) + (playing ? "" : " · 已暂停");
  app.style.setProperty("--progress", 100 * Math.min(1, pos / t.duration) + "%");
  const slider = $("#progress"),
    status = $(".toggle");
  if (slider) {
    slider.value = pos;
    $("#elapsed").textContent = time(pos);
  }
  if (status && status.dataset.playing !== String(playing)) {
    status.dataset.playing = String(playing);
    status.innerHTML = icon(playing ? "pause" : "play");
    status.setAttribute("aria-label", playing ? "暂停" : "播放");
  }
  const roll = $(".roll");
  if (roll) {
    const active = Math.floor(pos / 4) % t.lines.length;
    const height = roll.firstElementChild.offsetHeight;
    if (roll.dataset.active === String(active) && roll.dataset.height === String(height)) return;
    roll.dataset.height = height;
    const snap = !roll.dataset.active || Math.abs(active - Number(roll.dataset.active)) > 1;
    if (snap) roll.style.transition = "none";
    roll.dataset.active = active;
    roll.style.transform = `translateY(${-active * height}px)`;
    [...roll.children].forEach((el, i) => {
      const size = el.textContent.length >= 9 ? " long" : "";
      const distance = Math.abs(i - active);
      el.className = "verse d" + distance + size;
      if (i === active) el.setAttribute("aria-current", "true");
      else el.removeAttribute("aria-current");
    });
    if (snap) {
      void roll.offsetHeight;
      roll.style.removeProperty("transition");
    }
  }
}
function render() {
  const oldScroll = $(".scroller")?.scrollTop;
  const prior = screenRoot.dataset.page;
  screenRoot.dataset.page = page.id;
  hint.classList.remove("show");
  const haze = $("#haze");
  if (!current()) haze.removeAttribute("src");
  else if (haze.getAttribute("src") !== current().cover) haze.src = current().cover;
  screenRoot.innerHTML =
    page.id === "home"
      ? home()
      : inPlayer()
        ? player()
        : ["queue", "songs", "lists"].includes(page.id)
          ? browse()
          : page.id === "find"
            ? keyboard()
            : page.id === "options"
              ? options()
              : promptPage();
  if (prior === page.id) $(".view").style.animation = "none";
  const scroll = $(".scroller");
  if (scroll) {
    scroll.scrollTop = (prior === page.id ? oldScroll : page.scroll) || 0;
    if (page.id === "queue") scroll.querySelector(".selected")?.scrollIntoView({ block: "nearest" });
  }
  refresh();
}
function layout() {
  const scale = Math.min(innerWidth / 375, innerHeight / 320);
  const height = Math.max(320, innerHeight / scale);
  app.style.transform = `scale(${scale})`;
  app.style.height = height + "px";
  app.style.width = Math.max(375, innerWidth / scale) + "px";
  app.dataset.scale = scale;
  app.classList.toggle("tall", height >= 490);
  refresh();
}
let touch = null,
  suppress = false;
app.addEventListener("pointerdown", (event) => {
  if (!event.isPrimary || event.button !== 0) return;
  suppress = false;
  if (event.target.closest("input")) return;
  touch = {
    x: event.clientX,
    y: event.clientY,
    time: performance.now(),
    target: event.target.closest("[data-action]"),
  };
});
app.addEventListener("pointercancel", () => {
  touch = null;
});
window.addEventListener("pointerup", (event) => {
  if (!touch || !event.isPrimary) return;
  const start = touch;
  touch = null;
  const scale = Number(app.dataset.scale);
  const dx = (event.clientX - start.x) / scale,
    dy = (event.clientY - start.y) / scale;
  if (Math.abs(dx) > 42 && Math.abs(dx) > Math.abs(dy)) {
    suppress = true;
    if (inPlayer()) cycle(dx < 0 ? 1 : -1);
    else if (dx > 0 || page.id === "queue") back();
  } else if (Math.abs(dy) > 40 && inPlayer()) {
    suppress = true;
    if (dy < 0) openQueue();
    else back();
  } else if (Math.hypot(dx, dy) > 18) suppress = true;
  else if (
    page.id === "songs" &&
    performance.now() - start.time > 550 &&
    start.target?.dataset.action.startsWith("select:")
  ) {
    suppress = true;
    activate(start.target.dataset.action.replace("select:", "add:"));
  }
});
app.addEventListener("click", (event) => {
  if (suppress && event.detail !== 0) {
    suppress = false;
    return;
  }
  const hit = event.target.closest("[data-action]");
  if (hit) activate(hit.dataset.action);
});
app.addEventListener("input", (event) => {
  if (event.target.id === "progress") {
    start(Number(event.target.value), playing);
    refresh();
  }
  if (event.target.id === "query") {
    search = event.target.value;
    digits = "";
  }
});
app.addEventListener(
  "wheel",
  (event) => {
    if (inPlayer()) {
      synth.level(-Math.sign(event.deltaY));
      event.preventDefault();
    }
  },
  { passive: false },
);
document.addEventListener("keydown", (event) => {
  const key = event.key;
  if (key === "Escape") {
    event.preventDefault();
    back();
    return;
  }
  if (page.id === "find") {
    if (key === "Enter") {
      event.preventDefault();
      submit();
      return;
    }
    if (event.target.tagName === "INPUT") return;
    if (key === "Backspace") {
      typeKey("del");
      return;
    }
    if (!event.ctrlKey && !event.metaKey && key.length === 1) {
      event.preventDefault();
      typeKey(key);
    }
    return;
  }
  if (["ArrowLeft", "ArrowRight"].includes(key) && event.target.id === "progress") return;
  if (key === " " || key === "MediaPlayPause") {
    event.preventDefault();
    toggle();
    return;
  }
  if (key === "ArrowRight" || key === "MediaTrackNext") {
    event.preventDefault();
    step(1);
    return;
  }
  if (key === "ArrowLeft" || key === "MediaTrackPrevious") {
    event.preventDefault();
    step(-1);
    return;
  }
  if (key === "Enter" && inPlayer() && !event.target.closest(".detail-actions button:focus-visible")) {
    event.preventDefault();
    cycle();
    return;
  }
  if (key.toLowerCase() === "q") openQueue();
  if (key === "ArrowUp" || key === "ArrowDown") {
    const delta = key === "ArrowUp" ? -1 : 1;
    if (inPlayer()) {
      synth.level(-delta);
      event.preventDefault();
      return;
    }
    if ($(".scroller") && list().length) {
      event.preventDefault();
      page.selection = Math.max(0, Math.min(list().length - 1, (page.selection || 0) + delta));
      render();
      $(".row.selected .track")?.focus();
    }
  }
});
window.addEventListener("resize", layout);
window.addEventListener("pagehide", () => {
  if (playing) start(position(), false);
});
setInterval(() => {
  if (!playing || !current()) return;
  if (position() >= current().duration) step(1, true);
  else refresh();
}, 110);
layout();
const initialView = location.hash.slice(1);
if (playerPages.includes(initialView)) {
  queue = [...all];
  at = 0;
  seconds = 13;
  stack = [{ id: "home" }, { id: "songs", source: "daily", ids: all, title: "每日推荐" }];
  page = { id: initialView };
}
render();
