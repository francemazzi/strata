(() => {
  const { platform, source } = window.STRATA_DOWNLOADS.choice(location.href);
  const names = { macos: "macOS", windows: "Windows", linux: "Linux" };
  const status = document.querySelector("[data-download-status]");
  const retry = document.querySelector("[data-download-target]");
  let state = platform ? "loading" : "select";

  function render() {
    const english = document.documentElement.lang === "en";
    const name = names[platform];
    const messages = english ? {
      select: "Choose the computer you’ll use for Strata.",
      loading: "Finding the installer for " + name + "…",
      ready: "Check your browser’s downloads for " + name + ". If nothing happens, use the file link below.",
      failed: "We couldn’t find the installer automatically. Choose the file for " + name + " on GitHub Releases."
    } : {
      select: "Scegli il sistema del computer su cui userai Strata.",
      loading: "Cerco il pacchetto per " + name + "…",
      ready: "Controlla i download del browser per " + name + ". Se il download non parte, usa il link al file qui sotto.",
      failed: "Non ho trovato automaticamente il pacchetto. Scegli il file per " + name + " su GitHub Releases."
    };
    status.textContent = messages[state];
  }

  document.addEventListener("strata:langchange", render);
  document.addEventListener("DOMContentLoaded", async () => {
    document.querySelectorAll("[data-download-asset]").forEach((link) => {
      link.dataset.downloadFrom = source;
      const url = new URL(link.href);
      url.searchParams.set("from", source);
      link.href = url.href;
    });
    render();
    if (!platform) return;
    const release = await window.STRATA_I18N.fetchRelease();
    const asset = release?.requiredAssets[platform];
    if (!asset) {
      state = "failed";
      render();
      return;
    }
    retry.href = asset.browser_download_url;
    retry.textContent = asset.name;
    retry.hidden = false;
    state = "ready";
    render();
    // Returning to this page or refreshing it should not start a second transfer.
    const navigation = performance.getEntriesByType("navigation")[0];
    if (!navigation || navigation.type === "navigate") location.assign(retry.href);
  });
})();
