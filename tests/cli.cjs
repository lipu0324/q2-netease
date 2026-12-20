// Deterministic CLI contract double. The test uses a real mpv and loopback HTTPS.
const fs = require("fs");
const { spawn } = require("child_process");
const root = process.env.HOME;
const args = process.argv.slice(2);
const cmd = args.slice(0, 2).join(" ");
const state = root + "/.config/ncm-cli/";
const tokens = state + "tokens.enc.json";
const arg = name => args[args.indexOf(name) + 1];
const out = o => console.log(JSON.stringify(o));
const ok = data => out({ success: true, data });
const detach = (binary, argv) => {
  const child = spawn(binary, argv, { detached: true, stdio: "ignore" });
  fs.appendFileSync(root + "/children", String(child.pid) + "\n");
  child.unref();
};
fs.mkdirSync(state, { recursive: true });
if (cmd === "config set") {
  if (!args[3]) process.exit(1);
  fs.writeFileSync(state + "credentials.enc.json", "test");
} else if (args[0] === "simulate") {
  setTimeout(() => fs.writeFileSync(tokens, "test"), 520);
} else if (cmd === "login --background") {
  detach(process.execPath, [__filename, "simulate"]);
  out({ success: true, qrCodeUrl: "https://example.invalid/cli" });
} else if (cmd === "login --check") {
  out({ success: fs.existsSync(tokens) });
} else if (args[0] === "logout") {
  fs.unlinkSync(tokens);
  ok({});
} else if (cmd === "play --song") {
  if (arg("--original-id") !== String(parseInt(arg("--encrypted-id"), 16))) process.exit(2);
  if (!process.env.Q2_AUDIO_PIPE) process.exit(3);
  if (!["128","320","999","1999"].includes(arg("--bitrate"))) process.exit(12);
  fs.appendFileSync(root + "/requests",arg("--bitrate") + "\n");
  // The real daemon keeps the first play invocation's environment.
  const envFile = root + "/pipe-" + process.ppid;
  if (fs.existsSync(envFile)) process.env.Q2_AUDIO_PIPE = fs.readFileSync(envFile, "utf8");
  else fs.writeFileSync(envFile, process.env.Q2_AUDIO_PIPE);
  fs.appendFileSync(root + "/playcalls", arg("--original-id") + "\n");
  if (fs.existsSync(root + "/timeout")) {
    fs.unlinkSync(root + "/timeout");
    out({success:false, message:"daemon 无响应（3s超时）"});
    process.exit(0);
  }
  const media = fs.existsSync(root + "/source") ? fs.readFileSync(root + "/source", "utf8") : root + "/song.mp3";
  detach("mpv", ["--no-terminal", "--no-video", "--no-ytdl", "--idle=yes",
                 "--input-ipc-server=" + root + "/mpv.sock", media]);
  // Official play can succeed with an empty stdout.
  if (fs.existsSync(root + "/play-json")) ok({ playing: true });
} else {
  if (!args.includes("--userInput") || !arg("--userInput")) process.exit(5);
  const titles = ["潮汐来信", "雾起南山", "仲夏夜航", "星河入海", "落日余温", "林间回声"];
  const artists = ["海岸线乐队", "黎川", "遥远电台", "木棉", "星野与风", "南山"];
  const song = i => ({
    id: i.toString(16).padStart(32,"0"), originalId: i, duration: 9000,
    name: titles[i - 1] || "晨间旋律 " + i, album: { name: "季风海岸", picUrl: fs.readFileSync(root + "/cover", "utf8") },
    artists: [{name: artists[i - 1] || "录音室"}], visible: i !== 2, plLevel: i === 3 ? "none" : "standard"
  });
  const playlists = [{id: "playlist", name: "歌单一", trackCount: 32}];
  const page = rows => {
    if (arg("--limit") !== "31" || !args.includes("--offset")) process.exit(8);
    return rows.slice(Number(arg("--offset")), Number(arg("--offset")) + Number(arg("--limit")));
  };
  if (cmd === "user info") ok({profile: {nickname: "云端旅人"}});
  else if (cmd === "playlist created") {
    const records = Array.from({length:61}, (_, i) => ({id: "list" + i, name: ["暮色里的旋律","漫长的夏天","沿海公路","独自旅行","窗边的雨声","喜欢的现场"][i] || "测试歌单 " + i, trackCount: 32}));
    ok({records: page(records), recordCount: records.length});
  }
  else if (cmd === "playlist collected") ok({records:page(playlists),recordCount:1});
  else if (cmd === "playlist tracks") {
    fs.appendFileSync(root + "/calls","playlist " + arg("--offset") + "\n");
    ok(page(Array.from({length:32},(_,i)=>song(i+1))));
  }
  else if (cmd === "user favorite") {
    if (fs.existsSync(root+"/inline")) ok({playlist: {encryptedId:"playlist", tracks:[song(1)]}});
    else ok({id: "playlist", trackCount:32});
  }
  else if (cmd === "recommend heartbeat") {
    if (arg("--playlistId") !== "playlist" || !/^[0-9a-f]{32}$/.test(arg("--songId")) ||
        arg("--count") !== "20") process.exit(9);
    fs.appendFileSync(root + "/seeds", arg("--songId") + "\n");
    if (fs.existsSync(root+"/unsupported")) out({success:false,message:"当前不支持此命令"});
    else if (fs.existsSync(root+"/blocked")) ok([song(2),song(3)]);
    else if (fs.existsSync(root+"/empty")) ok([]);
    else if (fs.existsSync(root+"/late")) setTimeout(()=>ok([song(1)]), 1000);
    else ok({songs:[song(2),song(4),{...song(1),liked:true},song(5)]});
  }
  else if (cmd === "recommend daily") ok({dailySongs: [1,2,3,4,5].map(song)});
  else if (cmd === "recommend fm") {
    if (arg("--type") !== "mode" || arg("--code") !== "DEFAULT" || arg("--limit") !== "3") process.exit(9);
    ok([4,5,6].map(song));
  }
  else if (cmd === "search song") {
    if (arg("--keyword") === "等待") setTimeout(() => ok([]), 30000);
    else if (arg("--keyword") === "大歌单")
      ok({records: page(Array.from({length:1200}, (_, i) => song(i+1))), recordCount:1200});
    else if (arg("--keyword") === "缺少编号")
      ok({result:{songs:[{...song(5), originalId:undefined}]}});
    else if (arg("--keyword") === "编号不符")
      ok({result:{songs:[{...song(6), originalId:undefined}]}});
    else ok({result: {songs:[song(4)]}});
  }
  else if (cmd === "song lyric" && fs.existsSync(root + "/stall")) {
    fs.renameSync(root + "/stall",root + "/stalled");
    setTimeout(()=>ok({lyric:""}),30000);
  }
  else if (cmd === "song lyric" && parseInt(arg("--songId"), 16) === 5) {
    fs.appendFileSync(root + "/calls", "lyrics5\n");
    ok({originalId: 5, songId: arg("--songId"), lyric: "[00:00]回声\n[00:02]归来"});
  }
  else if (cmd === "song lyric" && parseInt(arg("--songId"), 16) === 6)
    ok({originalId: 7, songId: "other-track", lyric:"[00:00]incorrect"});
  else if (cmd === "song lyric") ok({lrc:{lyric:"[00:00]灯塔亮起的瞬间\n[00:01]小船越过地平线\n[00:02]暮色轻轻落在海面\n[00:03]潮汐带来远方的信\n[00:05]晚风吹过安静的夏天\n[00:06]海鸟向着星光飞去\n[00:08]明天再听浪花说一遍"}});
  else if (cmd === "song like" || cmd === "song dislike") ok({});
  else process.exit(7);
}
