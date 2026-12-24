// The fault simulator: four channels pass a record head while one kind of trouble
// repeats. What it shows follows docs/ARCHITECTURE.md in the source code.
(() => {
  const SAYS = {
    signal: "Opticmos holds the last picture and fills the sound with silence, so everything is still in sync when the signal returns.",
    stream: "Opticmos reconnects by itself, waiting a little longer after each failed try. The outage becomes a frozen picture of the same length.",
    slow: "Opticmos first buffers what it can. If that isn’t enough, it drops frames on that channel and counts them. The other channels carry on.",
    power: "MOV and MP4 files are written in one-second pieces, so they still play up to the last second before the power went. Start Opticmos with --record and every channel starts recording by itself.",
    full: "When 1 GB is left, Opticmos finishes the file and closes it properly. It warns you long before that, at 20 GB.",
    format: "Opticmos closes the file and starts a new one in the new format.",
  };
  const TAGS = { signal: "Last picture held", stream: "Picture frozen, sound silent", slow: "Dropped frames, counted", power: "Lost: one second at most", full: "Closed with 1 GB left", format: "New file" };
  const ROWS = ["Studio A", "Studio B", "Remote 1", "Stage"], COLORS = [0, 2, 3, 4], HIT = 1;
  const LOOP = 9, FROM = 3, SPEED = 0.105;  // seconds, seconds, widths per second

  const canvas = document.getElementById("tape"), says = document.getElementById("fault-says");
  const radios = [...document.querySelectorAll("#fault-list input")];
  const g = canvas.getContext("2d");
  let fault = "signal", began = performance.now(), drawn = "";

  const hash = (n) => { const v = Math.sin(n * 127.1) * 43758.5453; return v - Math.floor(v); };
  function noise(x) { const i = Math.floor(x), f = x - i, k = f * f * (3 - 2 * f); return hash(i) + (hash(i + 1) - hash(i)) * k; }
  const level = (row, t) => 0.12 + 0.86 * noise(t * 9 + row * 37) * (0.35 + 0.65 * noise(t * 1.3 + row * 11));

  const LEN = { signal: 1.7, stream: 2.9, slow: 2.4, power: 1.8, full: 6, format: 0.09 };
  // What a channel is doing at tape time t: live, held, gap (nothing written), or lost.
  function state(row, t) {
    if (t < 0) return "live";
    const p = t % LOOP - FROM, len = LEN[fault];
    if (fault === "power") return p >= -0.55 && p < 0 ? "lost" : p >= 0 && p < len ? "gap" : "live";
    if (row !== HIT || p < 0 || p >= len) return "live";
    if (fault === "signal" || fault === "stream") return "held";
    if (fault === "slow") return noise(t * 13) > 0.56 ? "held" : "live";
    return "gap";
  }
  const incoming = (row, t) => {
    if (t < 0) return true;
    const p = t % LOOP - FROM, hit = p >= 0 && p < LEN[fault];
    return !(hit && (fault === "power" || (row === HIT && (fault === "signal" || fault === "stream"))));
  };
  // After a format change the second channel arrives with a taller picture.
  const scale = (row, t) => fault === "format" && row === HIT && t >= 0 && (Math.floor(t / LOOP) * LOOP + FROM > t) === (Math.floor(t / LOOP) % 2 === 1) ? 0.55 : 1;

  function render(now) {
    const r = Site.fitCanvas(canvas, 2), quiet = Site.still.matches;
    const stamp = `${canvas.width}x${canvas.height}${fault}`;
    if (quiet && stamp === drawn) return;
    drawn = quiet ? stamp : "";
    const W = canvas.clientWidth, H = canvas.clientHeight, small = W < 560;
    const t = quiet ? 6.4 : (now - began) / 1000 + 1.6;
    const head = Math.round(W * (small ? 0.3 : 0.26)), speed = small ? SPEED * 1.5 : SPEED;
    const top = 26, lane = (H - top - 14) / ROWS.length, half = lane * 0.34;
    g.setTransform(r, 0, 0, r, 0, 0);
    g.clearRect(0, 0, W, H);
    g.font = "500 13px Archivo, sans-serif";
    g.textBaseline = "middle";
    const dark = state(0, t) === "gap" && fault === "power";

    ROWS.forEach((name, row) => {
      const y = top + lane * (row + 0.5), color = Site.BARS[COLORS[row]];
      // Incoming: a live trace travelling towards the head.
      g.strokeStyle = color; g.lineWidth = 1.6; g.globalAlpha = 0.95;
      g.shadowColor = color; g.shadowBlur = 10;
      g.beginPath();
      let pen = false;
      for (let x = 0; x <= head; x += 2) {
        const s = t + (head - x) / W / speed;
        if (!incoming(row, s)) { pen = false; continue; }
        const loose = Math.min(1, (head - x) / (head * 0.7));
        const v = Math.sin(s * 11 + row * 2) * 0.5 + Math.sin(s * 23 + row * 5) * 0.32 + Math.sin(s * 47) * 0.18;
        const yy = y + v * half * 1.15 * loose * scale(row, s);
        if (pen) g.lineTo(x, yy); else { g.moveTo(x, yy); pen = true; }
      }
      g.stroke();
      g.shadowBlur = 0;

      // Failed reconnect attempts, further apart each time.
      if (fault === "stream" && row === HIT) for (const at of [0.35, 0.95, 1.9]) {
        const s = Math.floor(t / LOOP) * LOOP + FROM + at;
        for (const e of [s, s + LOOP]) {
          const x = head - (e - t) * W * speed;
          if (x > 6 && x < head - 4) { g.globalAlpha = 0.9; g.fillStyle = Site.BARS[5]; g.fillRect(x - 1, y - 9, 2, 18); }
        }
      }

      // Recorded: solid tape leaving the head.
      for (let x = head + 3; x < W; x += 3) {
        const s = t - (x - head) / W / speed, st = state(row, s);
        if (st === "gap") continue;
        const h = half * scale(row, s), fresh = 1 + 0.8 * Math.exp(-(x - head) / 60);
        g.fillStyle = st === "lost" ? Site.BARS[5] : color;
        g.globalAlpha = Math.min(1, (st === "live" ? 0.17 : 0.1) * fresh);
        g.fillRect(x, y - h, 3, h * 2);
        if (st === "live") {
          const a = level(row, Math.round(s * 34) / 34) * h;
          g.globalAlpha = Math.min(1, 0.8 * fresh);
          g.fillRect(x, y - a, 2, a * 2);
        } else {
          g.globalAlpha = 0.75;
          if (Math.floor(s * 40) % 3 === 0) g.fillRect(x, y - h, 1.5, h * 2);
        }
      }
      g.globalAlpha = 1;
      if (!small) { g.fillStyle = "#c3c9d3"; g.textAlign = "left"; g.fillText(name, 0, y - half - 9); }
    });

    // A tag that travels with the damage.
    const cycle = Math.floor(t / LOOP) * LOOP + FROM, mid = fault === "power" ? -0.27 : fault === "full" || fault === "format" ? 0 : LEN[fault] / 2;
    for (const e of [cycle, cycle - LOOP]) {
      const x = head + (t - e - mid) * W * speed;
      if (t < e + Math.max(mid, 0) || e < 0) continue;
      const y = top + lane * (HIT + 0.5) - half - 9, text = TAGS[fault], w = g.measureText(text).width + 14;
      const left = Math.min(Math.max(x - w / 2, head + 8), W - w);
      if (x - w / 2 > W) continue;
      g.globalAlpha = Math.min(1, (t - e - Math.max(mid, 0)) * 3);
      g.fillStyle = fault === "power" ? "#ff4052" : "#f2f4f7";
      g.beginPath(); g.roundRect(left, y - 10, w, 20, 4); g.fill();
      g.fillStyle = fault === "power" ? "#fff" : "#15171b"; g.textAlign = "left";
      g.fillText(text, left + 7, y + 0.5);
      g.globalAlpha = 1;
    }

    g.fillStyle = dark ? "#4b505a" : "#fff";
    g.shadowColor = "#fff"; g.shadowBlur = dark ? 0 : 14;
    g.fillRect(head, top - 10, 2, H - top - 2);
    g.shadowBlur = 0;
    g.textAlign = "center"; g.fillStyle = dark ? "#8b92a0" : "#f2f4f7";
    g.fillText(dark ? "No power" : "Record head", head, 7);
  }

  radios.forEach((radio) => radio.addEventListener("change", () => {
    fault = radio.value;
    says.textContent = SAYS[fault];
    began = performance.now();
  }));
  Site.loop(canvas, render);
})();
