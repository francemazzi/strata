(() => {
  const panel = document.getElementById("reminders");
  const link = "https://getstrata.org/questionario.html";
  const pad = number => String(number).padStart(2, "0");
  const day = date => String(date.getFullYear()) + pad(date.getMonth() + 1) + pad(date.getDate());

  function render() {
    const it = document.documentElement.lang === "it";
    const choices = panel.querySelector(".package-links");
    choices.replaceChildren();
    for (const delay of [1, 7, 30, 90]) {
      const button = document.createElement("button");
      button.type = "button";
      button.className = "btn btn-secondary";
      button.textContent = delay === 1 ? (it ? "Domani" : "Tomorrow")
        : (it ? "Tra " + delay + " giorni" : "In " + delay + " days");
      button.addEventListener("click", () => {
        const date = new Date();
        const timestamp = date.toISOString().replace(/[-:]|\.\d{3}/g, "");
        date.setDate(date.getDate() + delay);
        const start = day(date);
        date.setDate(date.getDate() + 1);
        const title = it ? "Come va con Strata? Questionario facoltativo" : "How is Strata going? Optional survey";
        const calendar = [
          "BEGIN:VCALENDAR", "VERSION:2.0", "PRODID:-//Strata//Survey//EN",
          "BEGIN:VEVENT", "UID:survey-" + start + "@getstrata.org", "DTSTAMP:" + timestamp,
          "DTSTART;VALUE=DATE:" + start, "DTEND;VALUE=DATE:" + day(date),
          "SUMMARY:" + title, "DESCRIPTION:" + link, "URL:" + link, "TRANSP:TRANSPARENT",
          "BEGIN:VALARM", "TRIGGER:PT9H", "ACTION:DISPLAY", "DESCRIPTION:" + title,
          "END:VALARM", "END:VEVENT", "END:VCALENDAR", ""
        ].join("\r\n");
        const download = document.createElement("a");
        download.download = "Strata-" + start + ".ics";
        download.href = URL.createObjectURL(new Blob([calendar], { type: "text/calendar;charset=utf-8" }));
        download.click();
        setTimeout(() => URL.revokeObjectURL(download.href), 5000);
      });
      choices.append(button);
    }
    panel.hidden = false;
  }
  document.addEventListener("DOMContentLoaded", render);
  document.addEventListener("strata:langchange", render);
})();
