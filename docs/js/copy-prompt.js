(function () {
  function bind() {
    document.querySelectorAll("[data-copy-prompt]").forEach((button) => {
      button.addEventListener("click", async () => {
        const id = button.getAttribute("data-copy-prompt");
        const node = id ? document.getElementById(id) : null;
        const text = node?.textContent?.trim() || "";
        if (!text) return;
        const idle = button.textContent;
        try {
          await navigator.clipboard.writeText(text);
          document.dispatchEvent(new Event("strata:prompt-copied"));
          button.textContent = button.getAttribute("data-copied-label") || idle;
        } catch (_error) {
          button.textContent = button.getAttribute("data-copy-failed") || idle;
        }
        window.setTimeout(() => {
          button.textContent = idle;
        }, 1600);
      });
    });
  }

  if (document.readyState === "loading") {
    document.addEventListener("DOMContentLoaded", bind);
  } else {
    bind();
  }
})();
