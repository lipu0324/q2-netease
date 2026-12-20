// Run the single-file preview with the browser offline. No account or web server needed.
const { chromium } = require("playwright-core");
const { strict: assert } = require("node:assert");
const { resolve } = require("node:path");
const { pathToFileURL } = require("node:url");

async function exercise(browser, width, height, entry) {
  const errors = [];
  const page = await browser.newPage({
    viewport: { width, height },
    hasTouch: true,
    offline: true,
    locale: "zh-CN",
    reducedMotion: "reduce",
  });
  page.setDefaultTimeout(3500);
  page.on("pageerror", (e) => errors.push(e.message));
  page.on("request", (r) => {
    if (/^https?:/.test(r.url())) errors.push("network request");
  });
  const hit = (action) =>
    page
      .locator('[data-action="' + action + '"]')
      .first()
      .tap();
  const key = (value) => page.keyboard.press(value);
  const visible = async (id) =>
    assert.equal(await page.locator("#screen").getAttribute("data-page"), id);
  const noTransport = async () =>
    assert.equal(await page.locator(".mini,.seek,input[type=range]").count(), 0);
  const swipe = async (x, y, toX, toY) => {
    await page.mouse.move(width * x, height * y);
    await page.mouse.down();
    await page.mouse.move(width * toX, height * toY, { steps: 6 });
    await page.mouse.up();
    await page.waitForTimeout(65);
  };
  const content = (selector) => page.locator(selector).first().innerText();
  try {
    await page.goto(entry);
    await visible("home");
    await hit("daily");
    await visible("songs");
    await hit("select:0");
    await visible("details");
    await noTransport();
    await key("Enter");
    await visible("playing");
    assert.equal(await page.locator(".player button,.player span").count(), 0);
    assert.equal(await page.locator(".artwork").evaluate((e) => e.naturalWidth > 300), true);
    await page.touchscreen.tap(width * 0.5, height * 0.88);
    await visible("lyrics");
    await noTransport();
    await page.touchscreen.tap(width * 0.65, height * 0.5);
    await visible("details");
    await noTransport();
    assert.equal(await page.locator(".player button").count(), 3);
    const title = await content(".split strong");
    for (const mode of ["单曲循环", "随机播放", "心动模式", "顺序播放"]) {
      await hit("order");
      await visible("details");
      assert.equal(await page.locator('.detail-actions [data-action="order"]').getAttribute("aria-label"), mode);
      assert.equal(await content(".split strong"), title);
    }
    for (const rate of ["320K", "无损", "Hi-Res", "128K"]) {
      await hit("quality");
      await visible("details");
      assert.equal(await content(".detail-actions .rate"), rate);
    }
    await hit("heart");
    await visible("details");
    assert.equal(await page.locator(".heart").getAttribute("aria-pressed"), "true");
    await swipe(0.5, 0.8, 0.5, 0.24);
    await visible("queue");
    await page.locator("#progress").evaluate((e) => {
      e.value = 13;
      e.dispatchEvent(new Event("input", { bubbles: true }));
    });
    await hit("toggle");
    await hit("back");
    await visible("details");
    assert.equal(await content("[aria-current]"), "潮汐带来远方的信");
    await page.touchscreen.tap(width * 0.6, height * 0.5);
    await visible("playing");
    await swipe(0.25, 0.5, 0.8, 0.5);
    await visible("details");
    await swipe(0.8, 0.5, 0.25, 0.5);
    await visible("playing");
    await key("Enter");
    await visible("lyrics");
    await key("Enter");
    await visible("details");
    await key("ArrowRight");
    assert.equal(await content(".split strong"), "雾起南山");
    await key("ArrowLeft");
    await key("Space");
    await key("Space");
    await key("Escape");
    await visible("songs");
    await hit("player");
    await visible("details");
    await swipe(0.25, 0.5, 0.8, 0.5);
    await visible("lyrics");
    await swipe(0.5, 0.24, 0.5, 0.8);
    await visible("songs");
    await hit("back");
    await key("Escape");
    await visible("background");
    await key("ArrowRight");
    assert.ok((await content("#background-song")).includes("雾起南山"));
    assert.equal(await content('[data-action="restore"]'), "网易云音乐");
    await hit("restore");
    await visible("details");
    assert.equal(await content(".split strong"), "雾起南山");
    await key("Escape");
    await visible("home");
    await hit("liked");
    assert.equal(await page.locator(".track").count(), 3);
    await hit("heartbeat");
    await visible("details");
    await key("Escape");
    await visible("songs");
    assert.equal(await content(".bar h2"), "心动模式");
    assert.equal(await page.locator(".recommendation").count(), 3);
    await hit("back");
    await hit("back");
    await hit("find");
    for (const n of "3364") await hit("key:" + n);
    await hit("key:风");
    await hit("submit");
    await visible("songs");
    assert.ok((await page.locator(".track").count()) >= 1);
    await hit("add:0");
    await hit("queue");
    await visible("queue");
    assert.equal(await page.locator(".track").count(), 7);
    await hit("remove:0");
    assert.equal(await page.locator(".track").count(), 6);
    await hit("order");
    await hit("clearQueue");
    await visible("songs");
    await hit("back");
    await hit("history:0");
    await visible("songs");
    await hit("back");
    await hit("key:del");
    await hit("key:abc");
    for (const k of "feng") await hit("key:" + k);
    await hit("submit");
    assert.ok((await page.locator(".track").count()) >= 1);
    await hit("back");
    await hit("back");
    await hit("created");
    await hit("album:1");
    await hit("select:1");
    await visible("details");
    await key("Escape");
    await hit("back");
    await hit("back");
    await hit("saved");
    await hit("album:5");
    await visible("songs");
    await hit("back");
    await hit("back");
    await hit("radio");
    await hit("refresh");
    await hit("select:0");
    await visible("details");
    await key("Escape");
    await hit("back");
    await hit("options");
    for (const option of ["320 kbps", "无损", "Hi-Res", "128 kbps"]) {
      await hit("quality");
      assert.equal(await content('[data-action="quality"] small'), option);
    }
    await hit("forget");
    await hit("ask");
    await hit("exit");
    await visible("signedOut");
    await hit("restart");
    await visible("home");
    assert.deepEqual(errors, []);
    console.log(
      width +
        "x" +
        height +
        " passed, offline navigation, player, queue, lyrics, search, lists, radio and logout",
    );
  } finally {
    await page.close();
  }
}

(async () => {
  const entry = pathToFileURL(resolve(process.argv[2] || "dist/q2-netease-v0.4.3-preview.html")).href;
  const browser = await chromium.launch({
    executablePath: process.env.CHROMIUM_PATH || "/usr/bin/chromium",
    headless: true,
  });
  try {
    for (const [width, height] of [
      [375, 320],
      [390, 844],
      [844, 390],
    ])
      await exercise(browser, width, height, entry);
  } finally {
    await browser.close();
  }
})().catch((e) => {
  console.error(e.stack.slice(0, 1300));
  process.exitCode = 1;
});
