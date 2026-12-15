(() => {
  const form = document.querySelector("form");
  const byId = id => document.getElementById(id);
  const fields = byId("questions");
  const review = byId("review");
  const language = () => document.documentElement.lang === "en" ? "en" : "it";
  const label = (it, en) => language() === "it" ? it : en;
  const messages = {
    loading: ["Caricamento…", "Loading…"],
    unavailable: ["Impossibile caricare le domande. Ricarica la pagina.", "Couldn’t load the questions. Reload the page."],
    sending: ["Invio in corso…", "Sending…"],
    error: ["Invio non confermato. Puoi riprovare manualmente.", "Delivery unconfirmed. You can try again manually."],
    done: ["Grazie! Le risposte sono state conteggiate.", "Thank you! Your answers have been counted."]
  };
  let questions = [];
  let pending = null;
  let status = "loading";

  function showStatus(next) {
    status = next;
    byId("status").textContent = next ? label(...messages[next]) : "";
    if (next === "error" || next === "done" || next === "sending") byId("status").focus();
  }

  function syncUsage() {
    const inactive = ["downloaded", "installed"].includes(byId("stage").value);
    const usage = byId("usage");
    if (inactive) usage.value = "none";
    else if (usage.disabled) usage.value = "";
    usage.disabled = inactive;
  }

  function render() {
    const lang = language();
    const previous = Object.fromEntries([...fields.querySelectorAll("select")].map(s => [s.id, s.value]));
    fields.replaceChildren();
    const summary = review.querySelector("dl");
    summary.replaceChildren();
    for (const question of questions) {
      const { key, options } = question;
      const title = document.createElement("label");
      title.htmlFor = key;
      title.textContent = question[lang];
      const select = document.createElement("select");
      select.id = key;
      select.required = key !== "barrier";
      if (select.required) select.add(new Option(label("Scegli una risposta", "Choose an answer"), ""));
      for (const option of options) select.add(new Option(option[lang], option.id));
      select.value = previous[key] ?? (select.required ? "" : "skip");
      if (key === "stage") select.addEventListener("change", syncUsage);
      fields.append(title, select);
      if (pending) {
        const dt = document.createElement("dt");
        const dd = document.createElement("dd");
        dt.textContent = question[lang];
        dd.textContent = options.find(o => o.id === pending[key])[lang];
        summary.append(dt, dd);
      }
    }
    if (questions.length) syncUsage();
    byId("preview").textContent = label("Rileggi le risposte →", "Review answers →");
    byId("edit").textContent = label("Modifica", "Edit");
    byId("send").textContent = label("Invia risposte", "Send answers");
    fields.hidden = byId("preview").hidden = !!pending;
    review.hidden = byId("edit").hidden = byId("send").hidden = !pending;
    showStatus(status);
  }

  form.addEventListener("submit", event => {
    event.preventDefault();
    if (pending || questions.length !== 4 || !form.reportValidity()) return;
    pending = { channel: "web", period: byId("period").value, stage: byId("stage").value,
      usage: byId("usage").value, barrier: byId("barrier").value };
    render();
    review.focus();
  });
  byId("edit").addEventListener("click", () => {
    pending = null;
    showStatus("");
    render();
    byId("period").focus();
  });
  byId("send").addEventListener("click", async () => {
    if (!pending || status === "sending" || form.hidden) return;
    byId("edit").disabled = byId("send").disabled = true;
    showStatus("sending");
    const controller = new AbortController();
    const timeout = setTimeout(() => controller.abort(), 15000);
    try {
      const response = await fetch("https://api.getstrata.org/v1/survey", {
        method: "POST", credentials: "omit", redirect: "error", referrerPolicy: "no-referrer",
        headers: { "Content-Type": "application/json" }, body: JSON.stringify(pending), signal: controller.signal
      });
      if (!response.ok || (await response.json()).ok !== true) throw new Error();
      form.hidden = true;
      pending = null;
      form.reset();
      showStatus("done");
      render();
    } catch {
      showStatus("error");
      byId("edit").disabled = byId("send").disabled = false;
    } finally {
      clearTimeout(timeout);
    }
  });

  document.addEventListener("strata:langchange", render);
  document.addEventListener("DOMContentLoaded", async () => {
    showStatus("loading");
    try {
      const response = await fetch("./assets/strata-survey.json?v=1", { credentials: "omit" });
      if (!response.ok) throw new Error();
      questions = await response.json();
      render();
      form.hidden = false;
      showStatus("");
    } catch {
      showStatus("unavailable");
    }
  });
})();
