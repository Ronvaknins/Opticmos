// Shared by the page's scripts: the test-bar colours, a frame loop that only runs
// for things on screen, and the top bar.
const Site = (() => {
  // Motion follows the system setting (see the script in index.html) until the visitor
  // uses the button in the top bar.
  const root = document.documentElement;
  const still = { get matches() { return root.classList.contains("still"); } };
  // The seven colours of a test-bar signal, bright enough to read as light.
  const BARS = ["#f2f4f7", "#ffdf4a", "#2fe3ee", "#3dec88", "#ef5cf0", "#ff4052", "#5b76ff"];

  const jobs = new Set();
  let raf = 0;
  function frame(now) {
    raf = 0;
    let busy = false;
    for (const job of jobs) if (job.on) { job.fn(now); busy = true; }
    if (busy) raf = requestAnimationFrame(frame);
  }
  function loop(el, fn) {
    const job = { fn, on: false };
    jobs.add(job);
    new IntersectionObserver(([e]) => {
      job.on = e.isIntersecting;
      if (job.on && !raf) raf = requestAnimationFrame(frame);
    }, { rootMargin: "60px" }).observe(el);
  }

  // Sizes a canvas to its box; returns the device pixel ratio in use.
  function fitCanvas(canvas, maxRatio) {
    const r = Math.min(devicePixelRatio || 1, maxRatio);
    const w = Math.max(1, Math.round(canvas.clientWidth * r)), h = Math.max(1, Math.round(canvas.clientHeight * r));
    if (canvas.width !== w || canvas.height !== h) { canvas.width = w; canvas.height = h; }
    return r;
  }

  return { still, BARS, loop, fitCanvas };
})();

(() => {
  const root = document.documentElement, button = document.getElementById("motion"), play = document.getElementById("play");
  const label = () => button.setAttribute("aria-label", root.classList.contains("still") ? "Play animations" : "Pause animations");
  function flip() {
    const off = !root.classList.contains("still");
    root.classList.toggle("still", off);
    root.classList.toggle("moving", !off);
    try { localStorage.setItem("motion", off ? "off" : "on"); } catch {}
    label();
  }
  button.addEventListener("click", flip);
  play.addEventListener("click", () => { flip(); button.focus({ preventScroll: true }); });
  label();
})();

(() => {
  const bar = document.getElementById("bar"), links = document.getElementById("links");
  const mark = links.querySelector(".links-mark"), menu = document.getElementById("menu");
  const scrub = document.getElementById("scrub"), time = document.getElementById("bar-time");
  const items = [...links.querySelectorAll('a[href^="#"]')];
  const sections = items.map((a) => document.querySelector(a.hash));
  const two = (n) => String(Math.floor(n)).padStart(2, "0");
  let active = -1, queued = false;

  function place(i) {
    if (i < 0) { mark.style.opacity = 0; return; }
    mark.style.opacity = 1;
    mark.style.width = `${items[i].offsetWidth}px`;
    mark.style.transform = `translateX(${items[i].offsetLeft}px)`;
  }

  // The page is a one-minute tape: scrolling moves the scrubber and its timecode.
  function update() {
    queued = false;
    const room = document.documentElement.scrollHeight - innerHeight;
    const p = room > 0 ? Math.min(1, Math.max(0, scrollY / room)) : 0;
    scrub.style.transform = `scaleX(${p})`;
    const f = Math.round(p * 60 * 25);
    time.textContent = `00:${two(f / 1500)}:${two((f / 25) % 60)}:${two(f % 25)}`;
    bar.classList.toggle("moved", scrollY > 40);
    let now = -1;
    sections.forEach((s, i) => { if (s.getBoundingClientRect().top < innerHeight * 0.45) now = i; });
    if (now !== active) {
      active = now;
      items.forEach((a, i) => i === now ? a.setAttribute("aria-current", "true") : a.removeAttribute("aria-current"));
      place(now);
    }
  }
  const queue = () => { if (!queued) { queued = true; requestAnimationFrame(update); } };
  addEventListener("scroll", queue, { passive: true });
  addEventListener("resize", () => { place(active); queue(); });
  document.fonts?.ready.then(() => place(active));
  update();

  function open(on) {
    bar.classList.toggle("open", on);
    menu.setAttribute("aria-expanded", String(on));
  }
  menu.addEventListener("click", () => open(!bar.classList.contains("open")));
  links.addEventListener("click", () => open(false));
  addEventListener("keydown", (e) => {
    if (e.key === "Escape" && bar.classList.contains("open")) { open(false); menu.focus(); }
  });
})();

// The star count, straight from GitHub. Kept for ten minutes because GitHub allows each
// visitor only 60 of these requests an hour; without an answer the button shows no number.
(async () => {
  const link = document.getElementById("star"), out = document.getElementById("stars"), KEY = "stars", FRESH = 10 * 60 * 1000;
  function show(n) {
    out.textContent = n < 1000 ? String(n) : `${(n / 1000).toFixed(n < 10000 ? 1 : 0)}k`;
    out.hidden = false;
    link.setAttribute("aria-label", `Star Opticmos on GitHub, ${n} ${n === 1 ? "star" : "stars"} so far`);
  }
  try {
    const kept = JSON.parse(sessionStorage.getItem(KEY));
    if (kept && Date.now() - kept.at < FRESH) return show(kept.n);
  } catch {}
  try {
    const reply = await fetch("https://api.github.com/repos/Ronvaknins/Opticmos");
    const n = reply.ok ? (await reply.json()).stargazers_count : null;
    if (!Number.isInteger(n)) return;
    show(n);
    try { sessionStorage.setItem(KEY, JSON.stringify({ n, at: Date.now() })); } catch {}
  } catch {}
})();
