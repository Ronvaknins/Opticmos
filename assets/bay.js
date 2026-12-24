// The patch bay: cables from every input to the chosen video format, and on to
// the file types that can hold it (same table as FormatCatalog.cpp in the app).
(() => {
  const FORMATS = {
    h264: { files: ["mov", "mxf", "mp4", "mkv", "ts"], says: "H.264 runs on NVIDIA, Intel and AMD GPUs, or on the CPU with x264. It fits in MOV, MXF, MP4, MKV and TS files." },
    hevc: { files: ["mov", "mp4", "mkv", "ts"], says: "HEVC runs on NVIDIA, Intel and AMD GPUs, or on the CPU with x265. It fits in MOV, MP4, MKV and TS files." },
    av1: { files: ["mov", "mp4", "mkv"], says: "AV1 runs on newer NVIDIA, Intel and AMD GPUs. It fits in MOV, MP4 and MKV files." },
    prores: { files: ["mov", "mxf", "mkv"], says: "Apple ProRes runs on the CPU, from 422 Proxy up to 4444 XQ. It fits in MOV, MXF and MKV files." },
    dnxhr: { files: ["mov", "mxf"], says: "Avid DNxHR runs on the CPU, from LB up to 444. It fits in MOV and MXF files." },
    xdcam: { files: ["mov", "mxf", "mkv", "ts"], says: "XDCAM HD422 runs on the CPU at 50 Mb/s. It fits in MOV, MXF, MKV and TS files." },
  };
  const bay = document.getElementById("bay"), svg = document.getElementById("cables"), says = document.getElementById("says");
  const ins = [...document.querySelectorAll("#ins li")], outs = [...document.querySelectorAll("#outs li")];
  const radios = [...document.querySelectorAll("#codecs input")];
  const NS = "http://www.w3.org/2000/svg";

  ins.forEach((el, i) => el.style.setProperty("--c", Site.BARS[i]));
  const cables = [...ins, ...outs].map((el, i) => {
    const g = document.createElementNS(NS, "g"), wire = document.createElementNS(NS, "path"), flow = document.createElementNS(NS, "path");
    wire.setAttribute("class", "wire"); flow.setAttribute("class", "flow");
    g.style.setProperty("--c", i < ins.length ? Site.BARS[i] : "#f2f4f7");
    flow.style.animationDelay = `${-(i * 0.37)}s`;
    g.append(wire, flow); svg.append(g);
    return { el, g, wire, flow, input: i < ins.length, slot: i < ins.length ? i - 3 : i - ins.length - 2, now: null };
  });

  const chosen = () => radios.find((r) => r.checked);
  function box(el) {
    const a = el.getBoundingClientRect(), b = bay.getBoundingClientRect();
    return { l: a.left - b.left, r: a.right - b.left, y: a.top - b.top + a.height / 2, h: a.height };
  }
  function goal(cable, hub) {
    const e = box(cable.el), y = hub.y + cable.slot * Math.min(5, hub.h / 9);
    return cable.input ? [e.r, e.y, hub.l, y] : [hub.r, y, e.l, e.y];
  }
  function lay(cable, [x1, y1, x2, y2]) {
    const bend = (x2 - x1) * 0.52;
    const d = `M${x1} ${y1}C${x1 + bend} ${y1} ${x2 - bend} ${y2} ${x2} ${y2}`;
    cable.wire.setAttribute("d", d); cable.flow.setAttribute("d", d);
    cable.now = [x1, y1, x2, y2];
  }

  let tween = 0;
  function patch(animate) {
    const key = chosen().value, { files, says: text } = FORMATS[key];
    const hub = box(chosen().nextElementSibling);
    says.textContent = text;
    outs.forEach((el) => el.classList.toggle("on", files.includes(el.dataset.f)));
    cables.forEach((c) => c.g.classList.toggle("off", !c.input && !files.includes(c.el.dataset.f)));
    svg.setAttribute("viewBox", `0 0 ${bay.clientWidth} ${bay.clientHeight}`);
    cancelAnimationFrame(tween);
    const from = cables.map((c) => c.now), to = cables.map((c) => goal(c, hub));
    if (!animate || Site.still.matches || !from[0]) { cables.forEach((c, i) => lay(c, to[i])); return; }
    const began = performance.now();
    (function step(now) {  // the plugs overshoot a little, like a cable being swung across
      const p = Math.min(1, Math.max(0, (now - began) / 520)), q = p - 1, e = 1 + 2.1 * q * q * q + 1.1 * q * q;
      cables.forEach((c, i) => lay(c, from[i].map((v, k) => v + (to[i][k] - v) * e)));
      if (p < 1) tween = requestAnimationFrame(step);
    })(began);
  }

  radios.forEach((r) => r.addEventListener("change", () => patch(true)));
  new ResizeObserver(() => patch(false)).observe(bay);
  document.fonts?.ready.then(() => patch(false));
  new IntersectionObserver(([e]) => bay.classList.toggle("live", e.isIntersecting)).observe(bay);
})();
