// The multiview demo on the front page: canvas test signals, a grid that refits
// itself like the app does, and the three VTR keys.
(() => {
  const FPS = 25, W = 480, H = 270, MAX = 9;
  const wall = document.getElementById("wall");
  const add = document.getElementById("add");
  const recAll = document.getElementById("recall");
  const stopAll = document.getElementById("stopall");
  const lamp = recAll.querySelector(".lamp");
  const state = document.getElementById("state");
  const { still, loop } = Site;
  const stage = document.getElementById("console").parentElement;
  const channels = [];

  const BARS = ["#bfbfbf", "#bfbf00", "#00bfbf", "#00bf00", "#bf00bf", "#bf0000", "#0000bf"];
  const SEGMENTS = [0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f];

  const two = (n) => String(Math.floor(n)).padStart(2, "0");
  const timecode = (f) => `${two(f / FPS / 3600)}:${two((f / FPS / 60) % 60)}:${two((f / FPS) % 60)}:${two(f % FPS)}`;
  const clock = (s) => `${two(s / 3600)}:${two((s / 60) % 60)}:${two(s % 60)}`;

  function digits(g, text, x, y, h) {
    const w = h * 0.55, t = Math.max(2, h / 9);
    g.fillStyle = "#fff";
    for (const ch of text) {
      if (ch === ":") {
        g.fillRect(x, y + h / 4, t, t);
        g.fillRect(x, y + (h * 3) / 4 - t, t, t);
        x += t + h / 5;
        continue;
      }
      const s = SEGMENTS[+ch];
      if (s & 1) g.fillRect(x, y, w, t);
      if (s & 2) g.fillRect(x + w - t, y, t, h / 2);
      if (s & 4) g.fillRect(x + w - t, y + h / 2, t, h / 2);
      if (s & 8) g.fillRect(x, y + h - t, w, t);
      if (s & 16) g.fillRect(x, y + h / 2, t, h / 2);
      if (s & 32) g.fillRect(x, y, t, h / 2);
      if (s & 64) g.fillRect(x, y + h / 2 - t / 2, w, t);
      x += w + h / 5;
    }
  }

  // Each pattern fills the area above the timecode strip.
  const PATTERNS = [
    (g, h) => BARS.forEach((c, i) => { g.fillStyle = c; g.fillRect(Math.floor((i * W) / 7), 0, Math.ceil(W / 7), h); }),
    (g, h) => {  // crosshatch and circle, for checking geometry
      g.fillStyle = "#3b3e43"; g.fillRect(0, 0, W, h);
      g.strokeStyle = "#d9dad8"; g.lineWidth = 1; g.beginPath();
      for (let x = 0.5; x <= W; x += 30) { g.moveTo(x, 0); g.lineTo(x, h); }
      for (let y = 0.5; y <= h; y += 30) { g.moveTo(0, y); g.lineTo(W, y); }
      g.stroke();
      g.lineWidth = 3; g.beginPath(); g.arc(W / 2, h / 2, h / 2 - 8, 0, 7); g.stroke();
    },
    (g, h) => {  // grey steps over a ramp
      for (let i = 0; i < 11; i++) { const v = Math.round(i * 25.5); g.fillStyle = `rgb(${v},${v},${v})`; g.fillRect(Math.floor((i * W) / 11), 0, Math.ceil(W / 11), h / 2); }
      const r = g.createLinearGradient(W, 0, 0, 0); r.addColorStop(0, "#000"); r.addColorStop(1, "#fff");
      g.fillStyle = r; g.fillRect(0, h / 2, W, h / 2);
    },
    (g, h) => {  // frequency bursts
      const bands = [24, 16, 12, 8, 6, 4];
      bands.forEach((step, b) => {
        const x0 = (b * W) / 6;
        for (let x = 0; x < W / 6; x += step) { g.fillStyle = "#e6e6e6"; g.fillRect(x0 + x, 0, step / 2, h); g.fillStyle = "#1a1a1a"; g.fillRect(x0 + x + step / 2, 0, step / 2, h); }
      });
    },
  ];

  function draw(ch, frame) {
    const g = ch.ctx, h = Math.round((H * 2) / 3), n = frame + ch.offset;
    PATTERNS[ch.pattern](g, h);
    g.fillStyle = "#1b1b1b"; g.fillRect(0, h, W, H - h);
    g.fillStyle = "#000"; g.fillRect(0, h, W, 11);
    g.fillStyle = "#fff";
    if (!still.matches) g.fillRect(((n % (FPS * 2)) * W) / (FPS * 2), h, 5, 11);
    digits(g, timecode(n), 24, h + 34, 34);
  }

  // Runs a change to the wall, then lets every tile glide from its old place to its new one.
  function glide(change) {
    const spot = (el) => [el.offsetLeft, el.offsetTop, el.offsetWidth, el.offsetHeight];
    const before = new Map(channels.map((c) => [c.el, spot(c.el)]));
    change();
    if (still.matches) return;
    for (const { el } of channels) {
      const a = before.get(el), b = spot(el);
      if (!a) {  // a new screen switches on like a tube
        el.animate([
          { transform: "scale(.7, .004)", filter: "brightness(6)", opacity: 0.9 },
          { transform: "scale(1, .012)", filter: "brightness(5)", opacity: 1, offset: 0.35 },
          { transform: "none", filter: "brightness(1)", opacity: 1 }], { duration: 480, easing: "cubic-bezier(.2,.8,.2,1)" });
      } else if (a.some((v, i) => v !== b[i])) {
        el.animate([
          { transformOrigin: "0 0", transform: `translate(${a[0] - b[0]}px, ${a[1] - b[1]}px) scale(${a[2] / b[2]}, ${a[3] / b[3]})` },
          { transformOrigin: "0 0", transform: "none" }], { duration: 420, easing: "cubic-bezier(.2,.8,.2,1)" });
      }
    }
  }

  // Pick the column count that gives the largest 16:9 pictures.
  function fit() {
    const w = wall.clientWidth, h = wall.clientHeight, n = channels.length;
    let best = 1, bestW = 0;
    for (let c = 1; c <= n; c++) {
      const rows = Math.ceil(n / c);
      const cw = (w - 12 * (c - 1)) / c - 18, chh = (h - 12 * (rows - 1)) / rows - 56;
      const pic = Math.min(cw, (chh * 16) / 9);
      if (pic > bestW) { bestW = pic; best = c; }
    }
    wall.style.gridTemplateColumns = `repeat(${best}, minmax(0, 1fr))`;
    wall.style.gridTemplateRows = `repeat(${Math.ceil(n / best)}, minmax(0, 1fr))`;
  }

  function setRecording(ch, on) {
    if (on === (ch.since !== null)) return;
    ch.since = on ? performance.now() : null;
    ch.el.classList.toggle("rec", on);
    ch.cap.textContent = on ? "Stop" : "Rec";
    ch.key.setAttribute("aria-label", `${on ? "Stop" : "Record"} ${ch.name}`);
    if (on) ch.time.textContent = "00:00:00";
    summary();
  }

  function summary() {
    const n = channels.length, r = channels.filter((c) => c.since !== null).length;
    lamp.classList.toggle("on", r > 0);
    stage.classList.toggle("rolling", r > 0);
    recAll.disabled = r === n;
    stopAll.disabled = r === 0;
    add.disabled = n === MAX;
    state.textContent = `${n} channels, ${r === 0 ? "none" : r === n ? "all" : r} recording`;
  }

  function addChannel() {
    const i = channels.length, name = `Camera ${i + 1}`;
    const el = document.createElement("div");
    el.className = "tile";
    el.innerHTML = `<div class="tile-pic"><canvas width="${W}" height="${H}" role="img" aria-label="Test signal"></canvas><span class="meter" aria-hidden="true"><i></i><i></i></span></div>
      <div class="tile-row"><span class="tile-time">00:00:00</span><span class="tile-name">${name}</span><button class="mini" type="button" aria-label="Record ${name}"><span>Rec</span></button></div>`;
    const ch = { el, name, pattern: i % PATTERNS.length, offset: i * 1733, since: null,
      ctx: el.querySelector("canvas").getContext("2d"), time: el.querySelector(".tile-time"),
      key: el.querySelector(".mini"), cap: el.querySelector(".mini span"), meter: [...el.querySelectorAll(".meter i")] };
    ch.key.addEventListener("click", () => setRecording(ch, ch.since === null));
    draw(ch, frameNow());
    glide(() => { channels.push(ch); wall.append(el); fit(); });
    summary();
  }

  // Levels that move like programme sound; purely for show.
  function levels(ch, now) {
    const s = now / 1000 + ch.offset;
    ch.meter.forEach((bar, i) => {
      const v = 0.5 + 0.16 * Math.sin(s * 2.1 + i) + 0.13 * Math.sin(s * 5.7 + i * 2.2) + 0.12 * Math.sin(s * 13.3 + i * 0.7);
      bar.style.clipPath = `inset(${Math.round((1 - Math.min(0.95, Math.max(0.08, v))) * 100)}% 0 0 0)`;
    });
  }

  const frameNow = () => Math.floor((performance.now() / 1000) * (still.matches ? 1 : FPS)) * (still.matches ? FPS : 1);
  let last = -1;
  loop(wall, (now) => {
    const f = frameNow();
    if (f === last) return;
    last = f;
    for (const ch of channels) {
      draw(ch, f);
      if (!still.matches) levels(ch, now);
      if (ch.since !== null) ch.time.textContent = clock((now - ch.since) / 1000);
    }
  });

  add.addEventListener("click", addChannel);
  recAll.addEventListener("click", () => channels.forEach((c) => setRecording(c, true)));
  stopAll.addEventListener("click", () => channels.forEach((c) => setRecording(c, false)));
  new ResizeObserver(fit).observe(wall);
  for (let i = 0; i < 4; i++) addChannel();
})();
