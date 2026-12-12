(() => {
  if (location.origin !== "https://getstrata.org") return;

  const measurementId = "G-2WRTQCYWCJ";
  const preferenceKey = "strata-analytics-consent";
  const preferenceMaxAge = 180 * 24 * 60 * 60 * 1000;
  const disableKey = "ga-disable-" + measurementId;
  let preference;
  try {
    const saved = JSON.parse(localStorage.getItem(preferenceKey));
    if (saved && Date.now() - saved.timestamp < preferenceMaxAge) {
      preference = saved.choice;
    }
  } catch {
    // When storage is unavailable, ask again on the next visit.
  }

  window[disableKey] = preference !== "accepted";
  let loaded = false;
  function gtag() {
    window.dataLayer.push(arguments);
  }

  function enableAnalytics() {
    window[disableKey] = false;
    if (loaded) return;
    loaded = true;
    window.dataLayer = window.dataLayer || [];
    gtag("js", new Date());
    gtag("config", measurementId, {
      allow_google_signals: false,
      allow_ad_personalization_signals: false
    });

    const script = document.createElement("script");
    script.async = true;
    script.src = "https://www.googletagmanager.com/gtag/js?id=" + measurementId;
    document.head.append(script);
  }

  const pagePath = location.pathname;
  const isDownloadGuide = pagePath === "/prima-prova.html" ||
    (/^\/blog\/[a-z0-9-]+\.html$/.test(pagePath) && pagePath !== "/blog/index.html");

  function trackGuideDownload(event) {
    if (preference !== "accepted" || event.defaultPrevented || event.button > 1) return;

    const link = event.target.closest("a[data-download-from]");
    if (!link || link.origin !== location.origin || link.pathname !== "/scarica.html") return;

    const parameters = {
      send_to: measurementId,
      page_location: location.origin + pagePath
    };
    const sameTab = event.button === 0 && !event.metaKey && !event.ctrlKey &&
      !event.shiftKey && !event.altKey && (!link.target || link.target === "_self");

    if (sameTab) {
      event.preventDefault();
      const target = link.href;
      const waitMs = 200;
      let timer = window.setTimeout(continueDownload, waitMs);
      function continueDownload() {
        if (timer === null) return;
        window.clearTimeout(timer);
        timer = null;
        location.assign(target);
      }
      parameters.event_callback = continueDownload;
      parameters.event_timeout = waitMs;
    }

    gtag("event", "strata_download_click", parameters);
  }

  if (isDownloadGuide) {
    document.addEventListener("click", trackGuideDownload);
    document.addEventListener("auxclick", trackGuideDownload);
  }

  const footer = document.querySelector(".footer-links") || document.body;
  const settings = document.createElement("button");
  settings.type = "button";
  settings.className = "analytics-settings";
  footer.append(settings);

  const panel = document.createElement("section");
  panel.className = "analytics-consent";
  panel.setAttribute("aria-label", "Google Analytics");
  const description = document.createElement("p");
  const details = document.createElement("a");
  details.href = "https://policies.google.com/technologies/partner-sites";
  const actions = document.createElement("div");
  const reject = document.createElement("button");
  const accept = document.createElement("button");
  reject.type = accept.type = "button";
  actions.append(reject, accept);
  panel.append(description, details, actions);
  document.body.append(panel);

  function translate() {
    const english = document.documentElement.lang === "en";
    settings.textContent = english ? "Cookie settings" : "Preferenze cookie";
    description.textContent = english
      ? "With your permission, we use Google Analytics cookies to measure site visits and clicks to download Strata."
      : "Con il tuo consenso usiamo i cookie di Google Analytics per misurare le visite al sito e i clic per scaricare Strata.";
    details.textContent = english ? "How Google uses data" : "Come Google usa i dati";
    reject.textContent = english ? "Reject analytics" : "Rifiuta statistiche";
    accept.textContent = english ? "Accept analytics" : "Accetta statistiche";
  }

  function savePreference(choice) {
    preference = choice;
    try {
      localStorage.setItem(preferenceKey, JSON.stringify({ choice, timestamp: Date.now() }));
    } catch {
      // The choice still applies on this page.
    }
    panel.hidden = true;
    settings.setAttribute("aria-expanded", "false");
    settings.focus({ preventScroll: true });

    if (choice === "accepted") {
      enableAnalytics();
    } else {
      window[disableKey] = true;
      for (const name of ["_ga", "_ga_" + measurementId.slice(2)]) {
        document.cookie = name + "=; Max-Age=0; Path=/; Secure";
        document.cookie = name + "=; Max-Age=0; Path=/; Secure; Domain=getstrata.org";
      }
    }
  }

  panel.id = "analytics-consent";
  panel.hidden = Boolean(preference);
  settings.setAttribute("aria-controls", panel.id);
  settings.setAttribute("aria-expanded", String(!panel.hidden));
  settings.addEventListener("click", () => {
    panel.hidden = !panel.hidden;
    settings.setAttribute("aria-expanded", String(!panel.hidden));
    if (!panel.hidden) reject.focus();
  });
  accept.addEventListener("click", () => savePreference("accepted"));
  reject.addEventListener("click", () => savePreference("rejected"));
  translate();
  document.addEventListener("strata:langchange", translate);
  document.addEventListener("DOMContentLoaded", translate, { once: true });
  if (preference === "accepted") enableAnalytics();
})();
