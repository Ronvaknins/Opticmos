// The opening picture: seven signals arrive as loose waves of light, pass a record
// head and leave it as straight, separate tracks. Drawn in one fragment shader.
(() => {
  const canvas = document.getElementById("signal"), band = document.getElementById("band");
  const gl = canvas.getContext("webgl2", { alpha: true, antialias: false, powerPreference: "low-power" });
  if (!gl) { document.documentElement.classList.add("no-gl"); return; }

  const VERT = `#version 300 es
  void main() { vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2); gl_Position = vec4(p * 2.0 - 1.0, 0, 1); }`;

  const FRAG = `#version 300 es
  precision highp float;
  uniform vec2 uRes;
  uniform float uTime, uHead, uMid, uGap, uAmp, uDpr, uWrite;
  uniform vec3 uHand;
  uniform vec3 uBars[7];
  out vec4 o;

  float hash(float n) { return fract(sin(n * 127.1) * 43758.5453); }
  float noise(float x) { float i = floor(x), f = fract(x); f = f * f * (3.0 - 2.0 * f); return mix(hash(i), hash(i + 1.0), f); }

  void main() {
    vec2 p = vec2(gl_FragCoord.x, uRes.y - gl_FragCoord.y);
    float off = abs(p.y - uMid);
    if (off > uAmp * 1.05 + uGap * 4.4 + uHand.z * abs(uHand.y - uMid) * 0.55) { o = vec4(0); return; }
    float u = (uHead - p.x) / (900.0 * uDpr);   // distance from the head: left is positive
    float t = uTime;
    vec3 c = vec3(0);

    if (u > 0.0) {
      float loose = smoothstep(0.0, 0.72, u);
      float hand = uHand.z * smoothstep(0.02, 0.16, u) * exp(-pow((p.x - uHand.x) / (170.0 * uDpr), 2.0));
      float edge = smoothstep(0.0, 0.14, p.x / uRes.x);
      for (int k = 0; k < 7; k++) {
        float i = float(k), base = uMid + (i - 3.0) * uGap;
        float lit = 0.5 + 0.75 * noise(u * 9.0 + t * 2.4 + i * 13.0);
        for (int s = 0; s < 3; s++) {
          float j = float(s);
          float w = 0.52 * sin(u * 5.2 + t * 0.85 + i * 1.7 + j * 0.26)
                  + 0.31 * sin(u * 11.7 + t * 1.45 + i * 2.9 + j * 0.42)
                  + 0.11 * sin(u * 29.0 + t * 3.2 + i * 4.3);
          float y = base + loose * uAmp * w + hand * (uHand.y - base) * 0.55;
          float f = p.y - y;
          float d = abs(f) / max(length(vec2(dFdx(f), dFdy(f))), 1.0) / uDpr;
          float weight = s == 0 ? 1.0 : s == 1 ? 0.42 : 0.2;
          c += uBars[k] * weight * edge * lit * (0.95 * exp(-d * d * 0.8) + 0.13 * exp(-d * 0.14));
        }
      }
    } else {
      float q = -u, fresh = 1.0 + 1.5 * exp(-q * 12.0);
      if (q < uWrite) for (int k = 0; k < 7; k++) {
        float i = float(k), dy = abs(p.y - (uMid + (i - 3.0) * uGap));
        float half_ = uGap * 0.37;
        if (dy > uGap) continue;
        float tape = q - t * 0.14;                 // what is recorded moves away from the head
        float cut = fract(tape / (0.9 + 0.8 * hash(i + 2.0)) + hash(i * 3.0));
        float clip = smoothstep(0.0, 0.004, cut) * smoothstep(1.0, 0.99, cut);
        float level = 0.1 + 0.85 * noise(tape * 85.0 + i * 9.0) * (0.35 + 0.65 * noise(tape * 7.0 + i * 5.0));
        float body = smoothstep(half_ + 0.7 * uDpr, half_ - 0.7 * uDpr, dy);
        float wave = smoothstep(level * half_ + 0.8 * uDpr, level * half_ - 0.8 * uDpr, dy);
        c += uBars[k] * clip * fresh * (body * (0.13 + 0.5 * wave) + 0.05 * exp(-max(dy - half_, 0.0) / (5.0 * uDpr)));
      }
    }
    float hx = abs(p.x - uHead) / uDpr;
    c += vec3(0.95, 0.97, 1.0) * smoothstep(uGap * 4.3, uGap * 4.1, off) * (exp(-hx * hx * 0.7) + 0.13 * exp(-hx * 0.1));

    c = 1.0 - exp(-c * 1.3);
    o = vec4(c, max(c.r, max(c.g, c.b)));
  }`;

  function shader(type, src) {
    const s = gl.createShader(type);
    gl.shaderSource(s, src);
    gl.compileShader(s);
    if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s));
    return s;
  }
  const prog = gl.createProgram();
  gl.attachShader(prog, shader(gl.VERTEX_SHADER, VERT));
  gl.attachShader(prog, shader(gl.FRAGMENT_SHADER, FRAG));
  gl.linkProgram(prog);
  gl.useProgram(prog);
  gl.bindVertexArray(gl.createVertexArray());
  const at = (n) => gl.getUniformLocation(prog, n);
  const U = Object.fromEntries(["uRes", "uTime", "uHead", "uMid", "uGap", "uAmp", "uDpr", "uWrite", "uHand", "uBars"].map((n) => [n, at(n)]));
  gl.uniform3fv(U.uBars, Site.BARS.flatMap((h) => [1, 3, 5].map((i) => (parseInt(h.slice(i, i + 2), 16) / 255) ** 1.4)));

  // The pointer bends the incoming waves, like a magnet held to an old tube.
  const hand = { x: 0, y: 0, z: 0, tx: 0, ty: 0, tz: 0 };
  const hero = canvas.parentElement;
  hero.addEventListener("pointermove", (e) => {
    if (e.pointerType === "touch") return;
    const b = canvas.getBoundingClientRect();
    hand.tx = e.clientX - b.left; hand.ty = e.clientY - b.top; hand.tz = 1;
  });
  hero.addEventListener("pointerleave", () => { hand.tz = 0; });

  // Slow graphics get a coarser picture instead of a jerky one.
  let quality = Math.min(devicePixelRatio || 1, 1.5), slow = 0, last = 0;
  function pace(now) {
    const step = now - last;
    last = now;
    if (step > 200) return;  // came back from another tab or section
    slow = Math.max(0, slow + (step > 24 ? 1 : -0.5));
    if (slow > 30 && quality > 0.6) { quality *= 0.7; slow = 0; }
  }

  let began = 0, drawn = "";
  Site.loop(canvas, (now) => {
    pace(now);
    const r = Site.fitCanvas(canvas, quality), quiet = Site.still.matches;
    if (quiet && drawn === `${canvas.width}x${canvas.height}`) return;
    drawn = quiet ? `${canvas.width}x${canvas.height}` : "";
    if (!began) began = now;
    const s = (now - began) / 1000, gap = band.clientHeight / 7;
    hand.x += (hand.tx - hand.x) * 0.12; hand.y += (hand.ty - hand.y) * 0.12; hand.z += (hand.tz - hand.z) * 0.06;
    gl.viewport(0, 0, canvas.width, canvas.height);
    gl.uniform2f(U.uRes, canvas.width, canvas.height);
    gl.uniform1f(U.uTime, quiet ? 14 : s + 14);
    gl.uniform1f(U.uHead, canvas.width * (canvas.clientWidth < 720 ? 0.5 : 0.56));
    gl.uniform1f(U.uMid, (band.offsetTop + band.clientHeight / 2) * r);
    gl.uniform1f(U.uGap, gap * r);
    gl.uniform1f(U.uAmp, band.clientHeight * 0.43 * r);
    gl.uniform1f(U.uDpr, r);
    gl.uniform1f(U.uWrite, quiet ? 9 : 2.2 * (1 - (1 - Math.min(1, Math.max(0, s - 0.35) / 1.9)) ** 3));
    gl.uniform3f(U.uHand, hand.x * r, hand.y * r, quiet ? 0 : hand.z);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
  });
})();
