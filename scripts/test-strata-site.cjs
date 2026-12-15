// Run with Playwright and its Chromium installed: node scripts/test-strata-site.cjs
// All requests, including analytics, feedback and binary downloads, stay in the test.
const assert = require("node:assert/strict");
const path = require("node:path");
const { chromium } = require("playwright");

const root = path.resolve(__dirname, "../docs");
const site = "https://getstrata.org";
const files = { macos: "Strata.dmg", windows: "Strata-win64.exe", linux: "Strata.AppImage" };
const assets = Object.values(files).map(name => ({
  name, browser_download_url: "https://github.com/francemazzi/strata/releases/download/strata-v1.2.3/" + name
}));
const releases = [
  { tag_name: "strata-v2.0.0", assets: assets.slice(0, 1) },
  { tag_name: "strata-v1.3.0", prerelease: true, assets },
  { tag_name: "strata-v1.2.3", assets }
];

async function test(browser, platform, locale, consent) {
  const mobile = platform === "iPad";
  const context = await browser.newContext({
    locale, viewport: { width: mobile ? 390 : 1280, height: 900 },
    permissions: ["clipboard-read", "clipboard-write"]
  });
  const errors = [], events = [], posts = [], downloads = [], feedback = [];
  let releaseError = false, surveyError = false;
  const surveyRequests = [];
  const thirdParties = [];
  await context.exposeFunction("recordEvent", (name, data) => events.push({ name, data }));
  await context.addInitScript(({ platform, mobile }) => {
    Object.defineProperty(navigator, "userAgentData", { value: undefined });
    Object.defineProperty(navigator, "platform", { value: mobile ? "MacIntel" : platform });
    Object.defineProperty(navigator, "maxTouchPoints", { value: mobile ? 5 : 0 });
    window.dataLayer = { push([action, name, data]) {
      if (action !== "event") return;
      window.recordEvent(name, JSON.parse(JSON.stringify(data)));
      // Simulate a tag that never calls back. The link still needs to work.
    }};
  }, { platform, mobile });
  await context.route("**/*", route => {
    const req = route.request();
    const url = new URL(req.url());
    if (url.origin === site) {
      const file = path.join(root, url.pathname, url.pathname.endsWith("/") ? "index.html" : "");
      return route.fulfill({ path: file });
    }
    if (url.pathname === "/v1/survey" && url.origin === "https://api.getstrata.org") {
      surveyRequests.push({ body: req.postDataJSON(), headers: req.headers() });
      return route.fulfill({ status: surveyError ? 503 : 200, json: { ok: !surveyError },
        headers: { "access-control-allow-origin": site } });
    }
    if (req.frame().url().endsWith("/questionario.html")) thirdParties.push(url.hostname);
    if (url.hostname === "api.github.com") {
      return releaseError ? route.abort() : route.fulfill({ json: releases });
    }
    if (url.hostname === "github.com") {
      downloads.push(path.basename(url.pathname));
      return route.fulfill({ status: 200, headers: { "content-disposition": "attachment" }, body: "test" });
    }
    if (url.hostname === "api.getstrata.org" && req.method() === "POST") {
      (url.pathname === "/v1/site-events" ? posts : feedback).push(req.postDataJSON());
      return route.fulfill({ json: { ok: true }, headers: { "access-control-allow-origin": site } });
    }
    return route.abort();
  });
  const page = await context.newPage();
  page.setDefaultTimeout(5000);
  page.on("pageerror", error => errors.push(error.message));
  const open = url => page.goto(site + url);
  await open("/");
  const lang = locale.startsWith("it") ? "it" : "en";
  assert.equal(await page.locator("html").getAttribute("lang"), lang);
  const primary = '[data-placement="hero"]';
  const os = { MacIntel: "macos", Win32: "windows", "Linux x86_64": "linux" }[platform];
  assert.equal(new URL(await page.locator(primary).getAttribute("href")).searchParams.get("os"), os || null);
  await page.click(consent ? ".analytics-consent button:last-child" : ".analytics-consent button:first-child");
  await page.click('[data-map-mode="merged"]');
  assert.match(await page.locator("output").innerText(), /58[.,]279/);
  if (mobile) {
    await page.click(primary);
    await page.waitForURL("**/scarica.html?from=home");
    assert.equal(events.length + posts.length + downloads.length, 0);
  }
  async function check(selector, selected, source, placement) {
    const count = downloads.length;
    const transfer = page.waitForEvent("download");
    await page.click(selector);
    await transfer;
    assert.equal(downloads.length, count + 1);
    assert.equal(downloads.at(-1), files[selected]);
    const measured = events.filter(e => e.name === "strata_download_click");
    assert.equal(measured.length, consent ? count + 1 : 0);
    assert.equal(posts.length, measured.length);
    if (consent) {
      assert.deepEqual(posts.at(-1), { source, platform: selected });
      assert.equal(measured.at(-1).data.download_os, selected);
      assert.equal(measured.at(-1).data.download_placement, placement);
    }
    await page.reload();
    await page.locator("[data-download-target]").waitFor({ state: "visible" });
    assert.equal(downloads.length, count + 1);
    assert.equal(posts.length, measured.length);
  }
  if (mobile) {
    await check('[data-download-asset="windows"]', "windows", "home", "selector");
  } else {
    await check(primary, os, "home", "hero");
    await open("/");
    await check('[data-download-asset="linux"] .os-mark', "linux", "home", "os_list");
    await open("/blog/buffer-qgis-metri.html");
    await check("nav [data-download-from]", os, "blog", "navigation");
    await open("/prima-prova.html");
    await check('[data-download-asset="macos"]', "macos", "guide", "guide_install");
  }
  await open("/prima-prova.html#buffer");
  await page.click("#buffer a[download]:visible");
  await page.click("#buffer [data-copy-prompt]:visible");
  await page.getByText(lang === "it" ? "Copiato" : "Copied", { exact: true }).waitFor();
  await page.click("#ndvi a[download]:visible");
  await page.click('#feedback a[href="./questionario.html"]:visible');
  await page.waitForURL("**/questionario.html");
  await page.locator("#period").waitFor();
  assert.equal(await page.locator('input, textarea, script[src*="analytics"]').count(), 0);
  assert.equal(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth), true);
  await page.click("#preview");
  assert.equal(await page.isVisible("#review"), false);
  await page.selectOption("#period", "30to89");
  await page.selectOption("#stage", "installed");
  assert.equal(await page.isDisabled("#usage"), true);
  assert.equal(await page.inputValue("#usage"), "none");
  await page.click("#preview");
  await page.click("#edit");
  await page.selectOption("#stage", "completed");
  assert.equal(await page.inputValue("#usage"), "");
  await page.selectOption("#usage", "2to4");
  await page.click("#preview");
  await page.click(lang === "it" ? '[data-lang="en"]' : '[data-lang="it"]');
  assert.match(await page.locator("#review").innerText(), /30.*89/);
  assert.deepEqual(surveyRequests, []);
  surveyError = !consent;
  if (surveyError) {
    await page.click("#send");
    await page.locator("#send:enabled").waitFor();
    assert.equal(surveyRequests.length, 1);
    surveyError = false;
  }
  await page.click("#send");
  await page.locator("form").waitFor({ state: "hidden" });
  assert.equal(surveyRequests.length, consent ? 1 : 2);
  assert.deepEqual(surveyRequests.at(-1).body, { channel: "web", period: "30to89",
    stage: "completed", usage: "2to4", barrier: "skip" });
  assert.equal(surveyRequests[0].headers.referer, undefined);
  assert.equal(surveyRequests[0].headers.cookie, undefined);
  assert.deepEqual(thirdParties, []);
  assert.deepEqual(feedback, []);
  assert.deepEqual(events.filter(e => e.name !== "strata_download_click").map(e => e.name),
    consent ? ["strata_buffer_example", "strata_prompt_copy", "strata_ndvi_example"] : []);
  await open("/scarica.html");
  await page.click("#reminders summary");
  const calendar = page.waitForEvent("download");
  await page.click("#reminders button:nth-child(2)");
  const file = await calendar;
  const text = require("node:fs").readFileSync(await file.path(), "utf8");
  assert.match(text, /URL:https:\/\/getstrata.org\/questionario.html\r\n/);
  assert.doesNotMatch(text, /mailto|ATTENDEE|ORGANIZER|questionario.html\?/i);
  assert.equal(surveyRequests.length, consent ? 1 : 2);
  releaseError = true;
  await open("/scarica.html?os=linux&from=blog");
  await page.locator("[data-download-status]").filter({ hasText: "GitHub Releases" }).waitFor();
  assert.equal(await page.locator("[data-download-target]").isVisible(), false);
  assert.deepEqual(errors, []);
  console.log("OK", platform, locale, consent ? "accepted" : "rejected");
  await context.close();
}

(async () => {
  const browser = await chromium.launch({ executablePath: process.env.CHROME_BIN });
  try {
    await test(browser, "MacIntel", "it-IT", true);
    await test(browser, "Win32", "en-US", true);
    await test(browser, "Linux x86_64", "de-DE", true);
    await test(browser, "iPad", "en-GB", true);
    await test(browser, "Win32", "it-IT", false);
  } finally {
    await browser.close();
  }
})().catch(error => { console.error(error); process.exitCode = 1; });
