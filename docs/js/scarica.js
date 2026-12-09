(function () {
  const EVENTS_URL = "https://api.getstrata.org/v1/site-events";
  const SOURCES = new Set(["home", "guide", "blog"]);
  const PLATFORMS = new Set(["macos", "windows", "linux"]);

  function readQuery() {
    const params = new URLSearchParams(window.location.search);
    const source = params.get("from");
    const platform = params.get("os");
    return {
      source: SOURCES.has(source) ? source : "home",
      platform: PLATFORMS.has(platform) ? platform : "unknown",
    };
  }

  function record(event) {
    void fetch(EVENTS_URL, {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify(event),
      keepalive: true,
      mode: "cors",
    }).catch(() => {});
  }

  async function resolveAsset(platform) {
    const api = window.STRATA_I18N;
    const fallback = api?.RELEASES_URL || "https://github.com/francemazzi/strata/releases";
    if (!api || platform === "unknown") return fallback;
    const response = await fetch(api.RELEASES_API_URL, {
      headers: { Accept: "application/vnd.github+json" },
    });
    if (!response.ok) throw new Error(String(response.status));
    const release = api.findLatestCompleteRelease(await response.json());
    return release?.requiredAssets?.[platform]?.browser_download_url || release?.html_url || fallback;
  }

  document.addEventListener("DOMContentLoaded", async () => {
    const event = readQuery();
    record(event);
    const fallback = window.STRATA_I18N?.RELEASES_URL || "https://github.com/francemazzi/strata/releases";
    let target = fallback;
    try {
      target = await resolveAsset(event.platform);
    } catch (_error) {
      target = fallback;
    }
    const link = document.querySelector("[data-download-target]");
    if (link) link.setAttribute("href", target);
    window.location.assign(target);
  });
})();
