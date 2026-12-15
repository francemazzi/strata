(() => {
  const platforms = ["macos", "windows", "linux"];
  const sources = ["home", "guide", "blog"];

  function detectPlatform() {
    const ua = navigator.userAgent;
    const platform = navigator.userAgentData?.platform || navigator.platform || ua;
    if (/iPhone|iPad|iPod|Android|CrOS|Mobile/i.test(ua) ||
        (/Mac/i.test(platform) && navigator.maxTouchPoints > 1)) return null;
    if (/Mac|Darwin/i.test(platform)) return "macos";
    if (/Win/i.test(platform)) return "windows";
    if (/Linux/i.test(platform)) return "linux";
    return null;
  }

  const detected = detectPlatform();
  function choice(url) {
    const params = new URL(url).searchParams;
    const os = params.get("os");
    const from = params.get("from");
    return {
      platform: platforms.includes(os) ? os : null,
      source: sources.includes(from) ? from : "home"
    };
  }

  // Also runs on single-language articles that don't load the translation bundle.
  document.querySelectorAll("a[data-download-from]").forEach((link) => {
    const url = new URL(link.href);
    if (url.origin !== location.origin || url.pathname !== "/scarica.html") return;
    const platform = link.dataset.downloadAsset || detected;
    if (platform) url.searchParams.set("os", platform);
    url.searchParams.set("from", link.dataset.downloadFrom);
    link.href = url.href;
  });

  window.STRATA_DOWNLOADS = { detected, choice };
})();
