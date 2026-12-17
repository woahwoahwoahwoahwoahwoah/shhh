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
if (!reducedMotion.matches && "IntersectionObserver" in window) {
  const entrance = new IntersectionObserver(entries => {
    for (const {target, isIntersecting} of entries) {
      if (isIntersecting) {
        target.classList.add("entered");
        entrance.unobserve(target);
      }
    }
  }, {rootMargin: "0px 0px 40px"});
  document.querySelectorAll(".reveal").forEach(block => {
    if (block.getBoundingClientRect().top > innerHeight) {
      entrance.observe(block);
    }
  });
}

const panels = [...document.querySelectorAll("details")];
const preview = document.querySelector("#preview-image");
const dialog = document.querySelector("dialog");
const full = document.querySelector("#full-image");
let selected = 0;

function selectImage(index) {
  selected = (index + panels.length) % panels.length;
  panels.forEach((panel, i) => { panel.open = i === selected; });
  const panel = panels[selected];
  const title = panel.querySelector("summary").textContent;
  preview.alt = full.alt = "SHHH " + title;
  preview.src = full.src = "assets/" + panel.dataset.image + ".png";
  document.querySelector("#view-title").textContent = title;
  if (!reducedMotion.matches) {
    preview.animate([{ opacity: .45 }, { opacity: 1 }], {duration: 320});
  }
}
panels.forEach((panel, index) => {
  panel.querySelector("summary").addEventListener("click", event => {
    if (panel.open) return;
    event.preventDefault();
    selectImage(index);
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

const sky = document.querySelector("#sky");
function drawSky() {
  const ctx = sky.getContext("2d");
  if (!ctx) return;
  const w = sky.clientWidth;
  const h = sky.clientHeight;
  const ratio = Math.min(devicePixelRatio || 1, 2);
  sky.width = Math.round(w * ratio);
  sky.height = Math.round(h * ratio);
  ctx.scale(ratio, ratio);

  for (let side = 0; side < 2; side++) {
    ctx.save();
    if (side) {
      ctx.translate(w, 0);
      ctx.scale(-1, 1);
    }
    const band = ctx.createLinearGradient(0, 0, w * .64, 0);
    band.addColorStop(0, "#bbd2ff");
    band.addColorStop(.55, "#98b5ea96");
    band.addColorStop(1, "transparent");
    ctx.strokeStyle = band;
    ctx.lineWidth = .75;
    for (let i = 0; i < 64; i++) {
      const t = i / 63;
      ctx.globalAlpha = .03 + .09 * (1 - t) ** 2;
      ctx.beginPath();
      ctx.moveTo(-1, h * (.51 + .34 * t + .07 * side));
      ctx.bezierCurveTo(
        w * .15, h * (.59 + .06 * side - .17 * t),
        w * .25, h * (1.19 - .32 * t),
        w * .65, h * (.77 + .22 * t)
      );
      ctx.stroke();
    }
    ctx.restore();
  }

  let seed = 2341;
  const random = () => {
    seed = (Math.imul(1664525, seed) + 1013904223) >>> 0;
    return seed / 4294967296;
  };
  ctx.fillStyle = "#deebff";
  for (let i = 0; i < w * .8; i++) {
    const x = random() * w;
    const y = (1 - random() ** 1.3) * h;
    ctx.globalAlpha = random() ** 3 * (.25 + .36 * y / h);
    ctx.beginPath();
    ctx.arc(x, y, .23 + random() ** 2 * .93, 0, Math.PI * 2);
    ctx.fill();
  }
}
new ResizeObserver(drawSky).observe(sky);

// The Download button: the latest release's Windows zip, straight from GitHub. Until GitHub
// answers (or if it can't), the button opens the latest release's page instead.
const downloadLink = document.querySelector("#download-link");
const downloadNote = document.querySelector("#download-note");
fetch("https://api.github.com/repos/woahwoahwoahwoahwoahwoah/shhh/releases/latest", {
  headers: {Accept: "application/vnd.github+json"}
})
  .then(response => response.ok ? response.json() : null)
  .then(release => {
    const zip = release?.assets?.find(asset => /windows-x64\.zip$/i.test(asset.name));
    if (!zip) return;
    downloadLink.href = zip.browser_download_url;
    downloadLink.setAttribute("download", "");
    const version = release.tag_name.replace(/^v/i, "");
    downloadNote.textContent = `Version ${version} · ${Math.round(zip.size / 1e6)} MB`;
  })
  .catch(() => {});
