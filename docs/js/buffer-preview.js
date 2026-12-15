(() => {
  const preview = document.querySelector(".buffer-preview");
  const buttons = preview.querySelectorAll("[data-map-mode]");
  const values = preview.querySelectorAll("output span");
  buttons.forEach((button, index) => {
    button.addEventListener("click", () => {
      preview.dataset.mode = button.dataset.mapMode;
      buttons.forEach((option) => option.setAttribute("aria-pressed", String(option === button)));
      values.forEach((value, i) => { value.hidden = i !== index; });
    });
  });
})();
