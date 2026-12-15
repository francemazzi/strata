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

  const pageLocation = location.origin + location.pathname;
  function measure(name, parameters = {}) {
    if (preference !== "accepted") return;
    gtag("event", name, { send_to: measurementId, page_location: pageLocation, ...parameters });
  }

  const materials = {
    "/assets/esempi/buffer-punti.gpkg": "strata_buffer_example",
    "/assets/esempi/ndvi-brescia-landsat.zip": "strata_ndvi_example",
    "/assets/esempi/ollama-uso-suolo.gpkg": "strata_ollama_example"
  };

  function trackClick(event) {
    if (preference !== "accepted" || event.defaultPrevented) return;
    if (event.button !== (event.type === "auxclick" ? 1 : 0)) return;
    const link = event.target.closest("a[href]");
    if (!link) return;
    if (link.matches("[data-download-target]")) {
      measure("strata_download_retry");
      return;
    }
    if (link.origin !== location.origin) return;
    if (materials[link.pathname]) {
      measure(materials[link.pathname]);
      return;
    }
    if (!link.hasAttribute("data-download-from") || link.pathname !== "/scarica.html") return;
    const { source, platform } = window.STRATA_DOWNLOADS.choice(link.href);
    // Opening the platform selector isn't a choice of installer.
    if (!platform) return;
    const parameters = {
      download_os: platform,
      download_placement: link.dataset.placement || (link.closest("nav") ? "navigation" : "article")
    };
    void fetch("https://api.getstrata.org/v1/site-events", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ source, platform }),
      credentials: "omit",
      referrerPolicy: "no-referrer",
      keepalive: true
    }).catch(() => { /* Measurement must not block downloads. */ });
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

    measure("strata_download_click", parameters);
  }

  document.addEventListener("click", trackClick);
  document.addEventListener("auxclick", trackClick);
  document.addEventListener("strata:prompt-copied", () => measure("strata_prompt_copy"));
  document.addEventListener("strata:trial-sent", () => measure("strata_trial_feedback"));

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
      ? "Allow Google Analytics cookies and anonymous counts for visits, download clicks and guide activity?"
      : "Accetti i cookie di Google Analytics e i conteggi anonimi per visite, clic sui download e uso della guida?";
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
