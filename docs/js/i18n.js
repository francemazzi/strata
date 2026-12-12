(function () {
  const STORAGE_KEY = "strata_lang";
  const REPOSITORY_URL = "https://github.com/francemazzi/strata";
  const RELEASES_URL = `${REPOSITORY_URL}/releases`;
  const RELEASES_API_URL = "https://api.github.com/repos/francemazzi/strata/releases?per_page=20";
  const REQUIRED_RELEASE_ASSETS = {
    macos: /\.dmg$/i,
    windows: /-win64\.exe$/i,
    linux: /\.AppImage$/i,
  };

  const translations = {
    it: {
      "meta.title": "Strata | GIS open source basato su QGIS",
      "meta.description":
        "Strata è un GIS desktop open source basato su QGIS, con un assistente AI integrato. Scaricalo per macOS, Windows o Linux e prova le guide con dati di esempio.",

      "nav.download": "Download",
      "nav.guide": "Guida",
      "nav.blog": "Blog",
      "nav.gallery": "Skill gallery",
      "nav.login": "Accedi",
      "nav.scrivici": "Scrivici",
      "nav.theme.light": "Passa al tema chiaro",
      "nav.theme.dark": "Passa al tema scuro",

      "hero.title": "Il GIS con AI, basato su QGIS.",
      "hero.subtitle":
        "Apri un progetto QGIS e chiedi all’assistente di analizzare i layer o creare una mappa. Usa un modello locale, una tua chiave API o Strata Cloud.",
      "hero.ctaPrimary.macos": "Scarica per macOS",
      "hero.ctaPrimary.windows": "Scarica per Windows",
      "hero.ctaPrimary.linux": "Scarica per Linux",
      "hero.ctaPrimary.fallback": "Scarica Strata",
      "hero.ctaStar": "Metti una stella su GitHub",
      "hero.ctaTrial": "Fai la prima prova",
      "hero.linkEnterprise": "Enterprise",
      "hero.linkDemo": "Vedi demo",
      "hero.linkCloud": "Strata Cloud",
      "hero.demo.alt": "Demo Strata: agente AI per analisi GIS",

      "download.title": "Scarica Strata",
      "download.subtitle": "macOS, Windows e Linux. Binari da GitHub Releases.",
      "download.action": "Scarica",
      "download.allReleases": "Tutte le release su GitHub →",
      "download.status.fallback": "Releases GitHub",
      "download.status.complete": "Ultima release: {version}",
      "download.macos.title": "macOS",
      "download.macos.file": "File .dmg",
      "download.windows.title": "Windows",
      "download.windows.file": "File -win64.exe",
      "download.linux.title": "Linux",
      "download.linux.file": "File .AppImage",

      "demo.label": "Demo",
      "demo.title": "Vedilo in azione",
      "demo.desc":
        "Chiedi in linguaggio naturale, ispeziona layer, esegue e mostra il risultato accanto alla mappa.",
      "demo.plan.alt": "Strata in Plan mode con piano approvabile prima delle modifiche",

      "why.label": "Perché Strata",
      "why.title": "Chiedi, approva, fatto",
      "why.1.title": "Fa il lavoro al posto tuo",
      "why.1.desc":
        "Buffer, export, analisi: chiedi in naturale, Strata esegue con la tua approvazione.",
      "why.2.title": "Conosce il tuo progetto",
      "why.2.desc":
        "Layer, script e documenti del workspace come contesto — non snippet generici.",
      "why.3.title": "Tre modalità, una sola app",
      "why.3.desc":
        "Pianifica, esegui o chiedi. Scegli il livello di autonomia senza uscire da Strata.",
      "why.4.title": "Da ore a minuti",
      "why.4.desc":
        "Ispeziona layer, buffer, export GeoJSON: una richiesta al posto di script manuali.",

      "theater.title": "Lavora con più agenti insieme",
      "theater.subtitle":
        "Crea un agente, dagli un compito, aggiungine un altro quando il lavoro cresce. Restano nel progetto e continuano 24/7.",
      "theater.1.title": "L’agente lavora dove lavori tu",
      "theater.1.body":
        "Apri il progetto in Strata. L’agente usa layer, strumenti e cloud come faresti tu, anche sulle parti più noiose.",
      "theater.2.title": "Mostragli come si fa",
      "theater.2.body":
        "Fagli seguire un flusso una volta. Lo salva come routine e lo ripete al giro successivo.",
      "theater.3.title": "Impara dal contesto",
      "theater.3.body":
        "Rules, skills e documenti del workspace restano nel perimetro. Il prossimo task parte già informato.",
      "theater.4.title": "Collega gli agenti",
      "theater.4.body":
        "Uno sul rilievo, uno sull’export, uno sulla gallery. Lavorano in parallelo; tu guardi il risultato.",
      "theater.chip": "layer · comuni",
      "theater.identify": "Identifica",
      "theater.buffer": "Buffer",
      "theater.popup": "Ferrara · 12,4 ha",
      "theater.window": "Buffer 200 m sui vincoli, poi export GeoJSON.",
      "theater.run": "Esegui",
      "theater.wait": "In attesa",
      "theater.working": "In corso…",
      "theater.done": "Fatto",
      "theater.ask": "Quali vincoli per Acme?",
      "theater.bubble.2": "Piano Q3 già in knowledge. Firmano solo annuale.",
      "theater.pin.rule": "rule · vincoli",
      "theater.pin.skill": "skill · acme",
      "theater.pill.1": "Rilievo",
      "theater.pill.2": "Export",
      "theater.pill.3": "Gallery",
      "theater.launch": "Avvia",
      "theater.running": "in corso",
      "theater.sync": "3 agenti in parallelo",
      "theater.cursor.analisi": "Analisi",
      "theater.cursor.routine": "Routine",
      "theater.cursor.contesto": "Contesto",
      "theater.cursor.team": "Team",

      "privacy.label": "Sicurezza e privacy",
      "privacy.title": "I tuoi dati, le tue regole",
      "privacy.1.title": "Il modello è tuo",
      "privacy.1.desc": "Open source: un modello locale oppure una chiave che hai già. Il cloud resta un'alternativa.",
      "privacy.2.title": "Isolamento dei dati",
      "privacy.2.desc": "Layer e documenti indicizzati su database cifrati interni.",
      "privacy.3.title": "Enterprise on-premise",
      "privacy.3.desc": "Zero egress, audit completo, pieno controllo per dati sensibili.",
      "privacy.enterprise": "Contatta le vendite Enterprise →",

      "plans.label": "Piani",
      "plans.title": "Scegli come adottare Strata",
      "plans.open.badge": "OS",
      "plans.open.title": "Open source, il tuo modello",
      "plans.open.desc": "Scarichi Strata e usi un modello locale o una chiave tua. L'account cloud non serve per la prima prova.",
      "plans.credits.title": "Crediti Strata Cloud",
      "plans.credits.desc": "Strata Desktop è gratuito. Prova l’AI Cloud con 1.000 crediti alla registrazione. Ricarica 20.000 crediti per 20 €, con pagamento una tantum e senza rinnovo automatico.",
      "plans.credits.cta": "Ricarica crediti →",
      "plans.team.badge": "Team",
      "plans.team.title": "Cloud Team",
      "plans.team.desc": "Contesto condiviso del team, indicizzato in Strata Cloud.",
      "plans.team.cta": "Accedi alla Strata Cloud →",
      "plans.enterprise.badge": "Ent.",
      "plans.enterprise.title": "Enterprise",
      "plans.enterprise.desc": "On-premise con LLM locali. Zero egress, pieno controllo.",

      "team.label": "Team",
      "team.title": "Chi c'è dietro Strata",
      "team.francesco.role": "Co-founder, informatico",
      "team.valerio.role": "Co-founder, esperto GeoAI",
      "team.massimo.role": "Co-founder, esperto GIS",
      "team.demo": "Prenota una demo",

      "examples.title": "Prova Strata con dati di esempio",
      "examples.subtitle": "Scarica i dati, segui la procedura e confronta il tuo risultato con quello della guida.",
      "examples.buffer.title": "Crea un buffer di 100 metri",
      "examples.buffer.body": "Parti da due punti e misura l’area coperta, contando una sola volta la sovrapposizione.",
      "examples.ndvi.title": "Confronta l’NDVI di due date",
      "examples.ndvi.body": "Usa due ritagli Landsat su Brescia e riproduci la mappa della differenza.",
      "examples.ollama.title": "Prova l’AI locale con Ollama",
      "examples.ollama.body": "Classifica 12 record di uso del suolo e verifica il risultato con la rete disattivata.",

      "guide.cta.title": "Installa Strata e fai la prima prova",
      "guide.cta.body": "Installazione, scelta del modello e la prima mappa NDVI su Brescia.",
      "guide.cta.action": "Apri la guida",
      "trial.feedback.title": "Prima prova",
      "trial.feedback.placeholder": "Com'è andata la prima mappa?",

      "closing.title": "Prova Strata oggi.",
      "closing.demo": "Prenota una demo",

      "footer.disclaimer":
        "Strata is an independent commercial service based on QGIS. It is not endorsed by or affiliated with QGIS.ORG or the QGIS project.",
      "footer.github": "GitHub",
      "footer.contact": "Contatto",
      "scrivici.lead": "Segnala un problema o un'idea. Ti ricontattiamo all'email che lasci.",
      "scrivici.email": "Email",
      "scrivici.title": "Titolo",
      "scrivici.message": "Messaggio",
      "scrivici.cancel": "Annulla",
      "scrivici.send": "Invia",
      "scrivici.sending": "Invio…",
      "scrivici.success": "Messaggio inviato. Grazie.",
      "scrivici.close": "Chiudi",
      "scrivici.error": "Impossibile salvare il messaggio. Riprova tra poco.",
      "scrivici.website": "Sito web",
    },
    en: {
      "meta.title": "Strata | Open-source GIS based on QGIS",
      "meta.description":
        "Strata is an open-source desktop GIS based on QGIS with a built-in AI assistant. Download for macOS, Windows, or Linux and follow the guides with sample data.",

      "nav.download": "Download",
      "nav.guide": "Guide",
      "nav.blog": "Blog",
      "nav.gallery": "Skill gallery",
      "nav.login": "Sign in",
      "nav.scrivici": "Write to us",
      "nav.theme.light": "Switch to light mode",
      "nav.theme.dark": "Switch to dark mode",

      "hero.title": "A GIS based on QGIS, with built-in AI.",
      "hero.subtitle":
        "Open a QGIS project and ask the assistant to analyze layers or create a map. Use a local model, your own API key, or Strata Cloud.",
      "hero.ctaPrimary.macos": "Download for macOS",
      "hero.ctaPrimary.windows": "Download for Windows",
      "hero.ctaPrimary.linux": "Download for Linux",
      "hero.ctaPrimary.fallback": "Download Strata",
      "hero.ctaStar": "Star on GitHub",
      "hero.ctaTrial": "Run the first trial",
      "hero.linkEnterprise": "Enterprise",
      "hero.linkDemo": "See demo",
      "hero.linkCloud": "Strata Cloud",
      "hero.demo.alt": "Strata demo: AI agent for GIS analysis",

      "download.title": "Download Strata",
      "download.subtitle": "macOS, Windows, and Linux. Binaries from GitHub Releases.",
      "download.action": "Download",
      "download.allReleases": "All releases on GitHub →",
      "download.status.fallback": "GitHub Releases",
      "download.status.complete": "Latest release: {version}",
      "download.macos.title": "macOS",
      "download.macos.file": ".dmg file",
      "download.windows.title": "Windows",
      "download.windows.file": "-win64.exe file",
      "download.linux.title": "Linux",
      "download.linux.file": ".AppImage file",

      "demo.label": "Demo",
      "demo.title": "See it in action",
      "demo.desc":
        "Ask in plain language, inspect layers, run, and show results beside the map.",
      "demo.plan.alt": "Strata in Plan mode with an approvable plan before changes",

      "why.label": "Why Strata",
      "why.title": "Ask, approve, done",
      "why.1.title": "Does the work for you",
      "why.1.desc":
        "Buffer, export, analysis: ask in plain language, Strata runs it with your approval.",
      "why.2.title": "Knows your project",
      "why.2.desc":
        "Layers, scripts, and workspace documents as context — not generic snippets.",
      "why.3.title": "Three modes, one app",
      "why.3.desc":
        "Plan, run, or ask. Choose your level of autonomy without leaving Strata.",
      "why.4.title": "From hours to minutes",
      "why.4.desc":
        "Inspect layers, buffer, export GeoJSON: one request instead of manual scripts.",

      "theater.title": "Work with many agents at once",
      "theater.subtitle":
        "Create an agent, give it a task, add another when the work grows. They stay in the project and keep going 24/7.",
      "theater.1.title": "The agent works where you work",
      "theater.1.body":
        "Open the project in Strata. The agent uses layers, tools and cloud the way you would — including the boring parts.",
      "theater.2.title": "Show it how it’s done",
      "theater.2.body":
        "Walk it through a flow once. It saves the routine and repeats it next time.",
      "theater.3.title": "Learn from context",
      "theater.3.body":
        "Workspace rules, skills and documents stay in the perimeter. The next task already starts informed.",
      "theater.4.title": "Connect the agents",
      "theater.4.body":
        "One on survey, one on export, one on the gallery. They work in parallel; you watch the result.",
      "theater.chip": "layer · comuni",
      "theater.identify": "Identify",
      "theater.buffer": "Buffer",
      "theater.popup": "Ferrara · 12.4 ha",
      "theater.window": "200 m buffer on constraints, then GeoJSON export.",
      "theater.run": "Run",
      "theater.wait": "Idle",
      "theater.working": "Working…",
      "theater.done": "Done",
      "theater.ask": "Which constraints for Acme?",
      "theater.bubble.2": "Q3 plan is already in knowledge. They only sign yearly.",
      "theater.pin.rule": "rule · constraints",
      "theater.pin.skill": "skill · acme",
      "theater.pill.1": "Survey",
      "theater.pill.2": "Export",
      "theater.pill.3": "Gallery",
      "theater.launch": "Start",
      "theater.running": "running",
      "theater.sync": "3 agents in parallel",
      "theater.cursor.analisi": "Analysis",
      "theater.cursor.routine": "Routine",
      "theater.cursor.contesto": "Context",
      "theater.cursor.team": "Team",

      "privacy.label": "Security & privacy",
      "privacy.title": "Your data, your rules",
      "privacy.1.title": "The model is yours",
      "privacy.1.desc": "Open source: a local model, or a key you already have. Cloud stays an alternative.",
      "privacy.2.title": "Data isolation",
      "privacy.2.desc": "Layers and documents indexed on encrypted internal databases.",
      "privacy.3.title": "Enterprise on-premise",
      "privacy.3.desc": "Zero egress, full audit, total control for sensitive data.",
      "privacy.enterprise": "Contact Enterprise sales →",

      "plans.label": "Plans",
      "plans.title": "Choose how to adopt Strata",
      "plans.open.badge": "OS",
      "plans.open.title": "Open source, your model",
      "plans.open.desc": "Download Strata and use a local model or your own key. A cloud account is not required for the first trial.",
      "plans.credits.title": "Strata Cloud credits",
      "plans.credits.desc": "Strata Desktop is free. Try Cloud AI with 1,000 credits when you sign up. Top up 20,000 credits for €20 as a one-time payment with no automatic renewal.",
      "plans.credits.cta": "Top up credits →",
      "plans.team.badge": "Team",
      "plans.team.title": "Cloud Team",
      "plans.team.desc": "Shared team context, indexed in Strata Cloud.",
      "plans.team.cta": "Log in to Strata Cloud →",
      "plans.enterprise.badge": "Ent.",
      "plans.enterprise.title": "Enterprise",
      "plans.enterprise.desc": "On-premise with local LLMs. Zero egress, full control.",

      "team.label": "Team",
      "team.title": "The people behind Strata",
      "team.francesco.role": "Co-founder, software engineer",
      "team.valerio.role": "Co-founder, GeoAI specialist",
      "team.massimo.role": "Co-founder, GIS expert",
      "team.demo": "Book a demo",

      "examples.title": "Try Strata with sample data",
      "examples.subtitle": "Download the data, follow the steps, and compare your result with the guide.",
      "examples.buffer.title": "Create a 100-meter buffer",
      "examples.buffer.body": "Start with two points and measure coverage, counting the overlap once. Guide in Italian.",
      "examples.ndvi.title": "Compare NDVI on two dates",
      "examples.ndvi.body": "Reproduce an NDVI change map from two Landsat image subsets over Brescia.",
      "examples.ollama.title": "Try local AI with Ollama",
      "examples.ollama.body": "Classify 12 land-use records and check the result with your network turned off. Guide in Italian.",

      "guide.cta.title": "Install Strata and run the first trial",
      "guide.cta.body": "Installation, choosing a model, and the first NDVI map over Brescia.",
      "guide.cta.action": "Open the guide",
      "trial.feedback.title": "First trial",
      "trial.feedback.placeholder": "How did the first map go?",

      "closing.title": "Try Strata today.",
      "closing.demo": "Book a demo",

      "footer.disclaimer":
        "Strata is an independent commercial service based on QGIS. It is not endorsed by or affiliated with QGIS.ORG or the QGIS project.",
      "footer.github": "GitHub",
      "footer.contact": "Contact",
      "scrivici.lead": "Report a problem or an idea. We'll get back to you at the email you leave.",
      "scrivici.email": "Email",
      "scrivici.title": "Title",
      "scrivici.message": "Message",
      "scrivici.cancel": "Cancel",
      "scrivici.send": "Send",
      "scrivici.sending": "Sending…",
      "scrivici.success": "Message sent. Thank you.",
      "scrivici.close": "Close",
      "scrivici.error": "Couldn't save the message. Try again in a moment.",
      "scrivici.website": "Website",
    },
  };

  function detectLanguage() {
    const stored = localStorage.getItem(STORAGE_KEY);
    if (stored && translations[stored]) return stored;
    const browser = (navigator.language || "it").slice(0, 2).toLowerCase();
    return translations[browser] ? browser : "it";
  }

  function detectPlatform() {
    const ua = navigator.userAgent.toLowerCase();
    const platform = (navigator.platform || "").toLowerCase();

    if (/mac|darwin|iphone|ipad/.test(`${platform} ${ua}`)) return "macos";
    if (/win/.test(`${platform} ${ua}`)) return "windows";
    if (/linux/.test(`${platform} ${ua}`) && !/android/.test(ua)) return "linux";
    return null;
  }

  let currentLang = detectLanguage();
  let currentPlatform = detectPlatform();
  let latestCompleteRelease = null;

  function translate(key, replacements = {}) {
    let text = translations[currentLang]?.[key] || translations.it[key] || "";
    Object.entries(replacements).forEach(([name, value]) => {
      text = text.replaceAll(`{${name}}`, value);
    });
    return text;
  }

  function heroDownloadLabel(platform) {
    const key = platform ? `hero.ctaPrimary.${platform}` : "hero.ctaPrimary.fallback";
    return translate(key);
  }

  function strataVersionFromTag(tagName) {
    const match = String(tagName || "").match(/^strata-v(\d+)\.(\d+)\.(\d+)$/);
    if (!match) return null;

    return {
      label: `${match[1]}.${match[2]}.${match[3]}`,
      parts: match.slice(1).map((value) => Number(value)),
    };
  }

  function normalizeCompleteRelease(release) {
    const version = strataVersionFromTag(release?.tag_name);
    if (!version || release.draft || release.prerelease) return null;

    const assets = Array.isArray(release.assets) ? release.assets : [];
    const requiredAssets = {};

    for (const [platform, matcher] of Object.entries(REQUIRED_RELEASE_ASSETS)) {
      const asset = assets.find((candidate) => {
        return matcher.test(candidate?.name || "") && candidate?.browser_download_url;
      });

      if (!asset) return null;
      requiredAssets[platform] = asset;
    }

    return {
      html_url: release.html_url || `${RELEASES_URL}/tag/${release.tag_name}`,
      published_at: release.published_at || "",
      tag_name: release.tag_name,
      version: version.label,
      versionParts: version.parts,
      requiredAssets,
    };
  }

  function compareCompleteReleases(a, b) {
    for (let index = 0; index < a.versionParts.length; index += 1) {
      if (a.versionParts[index] !== b.versionParts[index]) {
        return b.versionParts[index] - a.versionParts[index];
      }
    }

    return String(b.published_at).localeCompare(String(a.published_at));
  }

  function findLatestCompleteRelease(releases) {
    if (!Array.isArray(releases)) return null;

    return releases
      .map(normalizeCompleteRelease)
      .filter(Boolean)
      .sort(compareCompleteReleases)[0] || null;
  }

  function updateHeroDownloadButtons() {
    const platform = currentPlatform;
    const label = heroDownloadLabel(platform);

    document.querySelectorAll("[data-hero-download]").forEach((link) => {
      link.textContent = label;
      if (platform) link.setAttribute("data-download-asset", platform);
      else link.removeAttribute("data-download-asset");
    });

    document.querySelectorAll("[data-download-follow-platform]").forEach((link) => {
      if (platform) link.setAttribute("data-download-asset", platform);
      else link.removeAttribute("data-download-asset");
    });
  }

  function pointDownloadLinksAtGate() {
    document.querySelectorAll("a[data-download-asset]").forEach((link) => {
      const platform = link.getAttribute("data-download-asset");
      const from = link.getAttribute("data-download-from") || "home";
      const url = new URL(link.getAttribute("href") || "./scarica.html", window.location.href);
      url.searchParams.set("from", from);
      if (platform) url.searchParams.set("os", platform);
      else url.searchParams.delete("os");
      link.href = url.href;
    });
  }

  function updateDownloadReleaseUi() {
    const releaseUrl = latestCompleteRelease?.html_url || RELEASES_URL;

    document.querySelectorAll("[data-release-link]").forEach((link) => {
      link.setAttribute("href", releaseUrl);
    });

    document.querySelectorAll("[data-download-file]").forEach((el) => {
      const platform = el.getAttribute("data-download-file");
      const asset = latestCompleteRelease?.requiredAssets?.[platform];
      if (asset?.name) {
        el.textContent = asset.name;
      }
    });

    document.querySelectorAll("[data-release-status]").forEach((status) => {
      status.textContent = latestCompleteRelease
        ? translate("download.status.complete", { version: latestCompleteRelease.version })
        : translate("download.status.fallback");
    });

    updateHeroDownloadButtons();
    pointDownloadLinksAtGate();
  }

  async function initDownloadReleaseLinks() {
    try {
      const response = await fetch(RELEASES_API_URL, {
        headers: { Accept: "application/vnd.github+json" },
      });

      if (!response.ok) {
        throw new Error(`GitHub releases request failed: ${response.status}`);
      }

      latestCompleteRelease = findLatestCompleteRelease(await response.json());
    } catch (_error) {
      latestCompleteRelease = null;
    }

    updateDownloadReleaseUi();
    if (window.STRATA_THEME) window.STRATA_THEME.syncButtons();
  }

  function applyTranslations(lang) {
    const dict = translations[lang];
    if (!dict) return;

    document.documentElement.lang = lang;

    document.querySelectorAll("[data-i18n]").forEach((el) => {
      const key = el.getAttribute("data-i18n");
      if (key === "hero.ctaPrimary") return;
      if (dict[key] !== undefined) {
        el.textContent = dict[key];
      }
    });

    document.querySelectorAll("[data-i18n-alt]").forEach((el) => {
      const key = el.getAttribute("data-i18n-alt");
      if (dict[key] !== undefined) {
        el.setAttribute("alt", dict[key]);
      }
    });

    document.querySelectorAll("[data-i18n-aria-label]").forEach((el) => {
      const key = el.getAttribute("data-i18n-aria-label");
      if (dict[key] !== undefined) {
        el.setAttribute("aria-label", dict[key]);
      }
    });

    document.querySelectorAll("[data-i18n-placeholder]").forEach((el) => {
      const key = el.getAttribute("data-i18n-placeholder");
      if (dict[key] !== undefined) {
        el.setAttribute("placeholder", dict[key]);
      }
    });

    document.querySelectorAll("[data-i18n-value]").forEach((el) => {
      const key = el.getAttribute("data-i18n-value");
      if (dict[key] === undefined || el.dataset.edited === "true") return;
      if ("value" in el) el.value = dict[key];
    });

    const titleEl = document.querySelector("title[data-i18n]");
    if (titleEl && dict["meta.title"]) {
      titleEl.textContent = dict["meta.title"];
    }

    const metaDesc = document.querySelector('meta[name="description"][data-i18n-content="meta.description"]');
    if (metaDesc && dict["meta.description"]) {
      metaDesc.setAttribute("content", dict["meta.description"]);
    }

    document.querySelectorAll("[data-lang]").forEach((btn) => {
      btn.classList.toggle("active", btn.getAttribute("data-lang") === lang);
      btn.setAttribute("aria-pressed", btn.getAttribute("data-lang") === lang ? "true" : "false");
    });

    updateDownloadReleaseUi();
    if (window.STRATA_THEME) window.STRATA_THEME.syncButtons();
  }

  function setLanguage(lang) {
    if (!translations[lang]) return;
    currentLang = lang;
    localStorage.setItem(STORAGE_KEY, lang);
    applyTranslations(lang);
    document.dispatchEvent(new CustomEvent("strata:langchange", { detail: { lang } }));
  }

  document.addEventListener("DOMContentLoaded", () => {
    applyTranslations(currentLang);
    initDownloadReleaseLinks();

    document.querySelectorAll("[data-lang]").forEach((btn) => {
      btn.addEventListener("click", () => setLanguage(btn.getAttribute("data-lang")));
    });

    document.querySelectorAll("[data-i18n-value]").forEach((el) => {
      el.addEventListener("input", () => {
        el.dataset.edited = "true";
      });
    });

    document.querySelectorAll('a[href^="#"]').forEach((anchor) => {
      anchor.addEventListener("click", (e) => {
        const id = anchor.getAttribute("href");
        if (id === "#") return;
        const target = document.querySelector(id);
        if (target) {
          e.preventDefault();
          target.scrollIntoView({ behavior: "smooth", block: "start" });
        }
      });
    });
  });

  window.STRATA_I18N = { setLanguage, RELEASES_URL, RELEASES_API_URL, findLatestCompleteRelease, detectPlatform };
  window.STRATA_TRANSLATIONS = translations;
})();
