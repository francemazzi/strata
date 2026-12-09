(function () {
  function apply() {
    const lang = document.documentElement.lang === "en" ? "en" : "it";
    document.querySelectorAll("[data-lang-block]").forEach((el) => {
      el.hidden = el.getAttribute("data-lang-block") !== lang;
    });
    const heading = document.querySelector(`[data-lang-block="${lang}"] h1`);
    if (heading?.textContent) document.title = heading.textContent.trim();
  }

  document.addEventListener("strata:langchange", apply);
  if (document.readyState === "loading") {
    document.addEventListener("DOMContentLoaded", apply);
  } else {
    apply();
  }
})();
