const menu = document.querySelector("#menu");
const navigation = document.querySelector("nav");

function setMenu(open) {
  menu.setAttribute("aria-expanded", String(open));
  navigation.classList.toggle("open", open);
}

menu.addEventListener("click", () => setMenu(!navigation.classList.contains("open")));
document.addEventListener("click", event => {
  if (!menu.contains(event.target)) setMenu(false);
});
document.addEventListener("keydown", event => {
  if (event.key === "Escape" && navigation.classList.contains("open")) {
    setMenu(false);
    menu.focus();
  }
});
document.addEventListener("focusin", event => {
  if (!event.target.closest(".bar")) setMenu(false);
});
matchMedia("(max-width: 760px)").addEventListener("change", () => setMenu(false));

const links = [...navigation.querySelectorAll("a")];
const sections = links.map(link => document.querySelector(link.hash));
function trackScroll() {
  const atEnd = window.scrollY + innerHeight >= document.documentElement.scrollHeight - 2;
  const current = atEnd ? links.length - 1 :
    sections.findLastIndex(section => section.getBoundingClientRect().top <= innerHeight * .36);
  links.forEach((link, index) => {
    if (current === index) link.setAttribute("aria-current", "location");
    else link.removeAttribute("aria-current");
  });
}
window.addEventListener("scroll", trackScroll, { passive: true });
window.addEventListener("resize", trackScroll);
trackScroll();

const reducedMotion = matchMedia("(prefers-reduced-motion: reduce)");
const panels = [...document.querySelectorAll(".gallery details")];
const preview = document.querySelector("#preview-image");
const dialog = document.querySelector("dialog");
const full = document.querySelector("#full-image");
let selected = 0;

function selectImage(index) {
  selected = (index + panels.length) % panels.length;
  panels.forEach((panel, i) => { panel.open = i === selected; });
  const panel = panels[selected];
  const title = panel.querySelector("summary").textContent.trim();
  preview.alt = full.alt = "shhh " + title;
  preview.src = full.src = "assets/" + panel.dataset.image + ".png";
  document.querySelector("#view-title").textContent = title;
  if (!reducedMotion.matches) {
    preview.animate([{ opacity: .45 }, { opacity: 1 }], {duration: 320});
  }
}
panels.forEach((panel, index) => {
  panel.querySelector("summary").addEventListener("click", event => {
    event.preventDefault();
    if (!panel.open) selectImage(index);
  });
});
document.querySelector(".shot").addEventListener("click", () => {
  selectImage(selected);
  dialog.showModal();
});
dialog.querySelector(".prev").addEventListener("click", () => selectImage(selected - 1));
dialog.querySelector(".next").addEventListener("click", () => selectImage(selected + 1));
dialog.querySelector(".close").addEventListener("click", () => dialog.close());
dialog.addEventListener("keydown", event => {
  if (event.key === "ArrowLeft") selectImage(selected - 1);
  if (event.key === "ArrowRight") selectImage(selected + 1);
});
dialog.addEventListener("click", event => {
  if (event.target === dialog) dialog.close();
});
