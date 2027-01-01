// Dithered blood, ported from the drawing code in Trauma (app/dither.blood) and
// VeinExplorer (theme.blood). A field contains the blood density of each cell: 0 is
// nothing,
// 1 dried, 2 wet, 3 fresh. An 8x8 Bayer matrix changes it into four flat inks.
(() => {
  const BAYER = new Uint8Array(64);
  for (let y = 0; y < 8; y++) for (let x = 0; x < 8; x++) {
    let v = 0;
    for (let b = 0; b < 3; b++) {
      const i = (x >> b) & 1, j = (y >> b) & 1;
      v = v * 4 + (i ^ j) * 2 + j;
    }
    BAYER[y * 8 + x] = v;
  }

  class Field {
    constructor(w, h) { this.w = w; this.h = h; this.d = new Float32Array(w * h); }
    put(x, y, v) {
      if (x < 0 || y < 0 || x >= this.w || y >= this.h) return;
      const at = y * this.w + x;
      if (v > this.d[at]) this.d[at] = v;
    }
    ball(cx, cy, r, peak) {
      if (r <= 0) return;
      const reach = Math.trunc(r) + 1, ox = Math.trunc(cx), oy = Math.trunc(cy);
      for (let y = oy - reach; y <= oy + reach; y++) for (let x = ox - reach; x <= ox + reach; x++) {
        const dx = (x - cx) / r, dy = (y - cy) / r;
        if (dx * dx + dy * dy > 1) continue;
        this.put(x, y, Math.max(peak - Math.hypot(dx + 0.35, dy + 0.4) * 1.25, 1.05));
      }
    }
  }

  const ink = (d, x, y) => {
    if (d >= 3) return 3;
    if (d <= 0) return 0;
    const whole = Math.trunc(d);
    return whole + (d - whole > (BAYER[(y & 7) * 8 + (x & 7)] + 0.5) / 64 ? 1 : 0);
  };

  const M = (1n << 64n) - 1n, known = new Map();
  const chance = (seed, n) => {
    const key = seed + ":" + n;
    if (known.has(key)) return known.get(key);
    let h = ((BigInt(seed) ^ ((BigInt(n) * 0x9e3779b97f4a7c15n) & M)) * 0xbf58476d1ce4e5b9n) & M;
    h = ((h ^ (h >> 29n)) * 0x94d049bb133111ebn) & M;
    const v = Number((h >> 40n) & 0xffffn) / 65536;
    known.set(key, v);
    return v;
  };

  const rgb = hex => [1, 3, 5].map(i => parseInt(hex.slice(i, i + 2), 16));
  let inks = null;
  const readInks = () => {
    const css = getComputedStyle(document.documentElement);
    inks = ["--dried", "--blood", "--fresh"].map(n => rgb(css.getPropertyValue(n).trim()));
  };

  const paint = (canvas, f) => {
    if (!inks) readInks();
    if (canvas.width !== f.w || canvas.height !== f.h) { canvas.width = f.w; canvas.height = f.h; }
    const ctx = canvas.getContext("2d"), img = ctx.createImageData(f.w, f.h), p = img.data;
    for (let y = 0, i = 0; y < f.h; y++) for (let x = 0; x < f.w; x++, i++) {
      const k = ink(f.d[i], x, y);
      if (!k) continue;
      const c = inks[k - 1], o = i * 4;
      p[o] = c[0]; p[o + 1] = c[1]; p[o + 2] = c[2]; p[o + 3] = 255;
    }
    ctx.putImageData(img, 0, 0);
  };

  const drips = (f, x, top, rest, r, frame, i, room) => {
    const span = 48 + Math.trunc(chance(13, i) * 90);
    const at = ((frame + Math.trunc(chance(17, i) * 137)) % span) / span;
    const long = at < 0.75 ? rest * (0.55 + at) : rest * (1.3 - (at - 0.75) * 3);
    for (let y = 0; y <= Math.trunc(long); y++) {
      const t = y / Math.max(long, 1), half = r * (0.42 + (1 - t) * (1 - t) * 1.6);
      const reach = Math.trunc(half) + 1;
      for (let dx = -reach; dx <= reach; dx++) {
        const off = Math.abs(dx) / half;
        if (off <= 1) f.put(Math.trunc(x) + dx, top + y, 2.15 - off * 0.8);
      }
    }
    f.ball(x, top + long, r * 1.25, 3.1);
    if (at >= 0.75) {
      const fall = (at - 0.75) * 4;
      f.ball(x, top + rest * 1.3 + fall * fall * room, r * 1.05, 3);
    }
  };

  /* * Blood that flows down from the top edge. */
  const dripField = (w, h, frame) => {
    const f = new Field(w, h);
    for (let x = 0; x < w; x++) {
      const deep = 3.6 + (Math.sin(x * 0.11) + Math.sin(x * 0.037 + frame * 0.05)) * 0.8;
      for (let y = 0; y < 7; y++) { const b = y - deep; f.put(x, y, b < 0 ? 2 : 2 - b * 1.1); }
    }
    for (let x = 5, i = 0; x < w; x += 8 + chance(19, i) * 11, i++)
      drips(f, x, 0, 7 + chance(11, i) * h * 0.45, 1.3 + chance(7, i) * 1.4, frame, i, h);
    return f;
  };

  /* * A word in Kinky letters. Blood drips from all the points where they touch the baseline. */
  const wordField = (word, w, h) => {
    const c = document.createElement("canvas");
    c.width = w; c.height = h;
    const ctx = c.getContext("2d", { willReadFrequently: true });
    let size = h;
    ctx.font = `700 ${size}px Kinky`;
    size = Math.min(size * (w * 0.96) / ctx.measureText(word).width, h * 0.92);
    ctx.font = `700 ${size}px Kinky`;
    ctx.textAlign = "center"; ctx.fillStyle = "#fff";
    const cap = size * 0.735, base = Math.round(cap + 2);
    ctx.fillText(word, w / 2, base);
    const a = ctx.getImageData(0, 0, w, h).data, on = new Uint8Array(w * h);
    for (let i = 0; i < on.length; i++) on[i] = a[i * 4 + 3] > 120 ? 1 : 0;
    const roots = [];
    for (let x = 2, i = 0; x < w - 2; x += 5 + Math.trunc(chance(23, i) * 9), i++) {
      let y = h - 1;
      while (y > base - cap * 0.25 && !on[y * w + x]) y--;
      if (y > base - cap * 0.25) roots.push([x, y]);
    }
    return frame => {
      const f = new Field(w, h);
      for (let y = 0; y < h; y++) for (let x = 0; x < w; x++)
        if (on[y * w + x]) f.d[y * w + x] = 3.05 - (y / base) * 1.25;
      roots.forEach(([x, y], i) =>
        drips(f, x, y, (h - y) * (0.2 + chance(11, i) * 0.42), 1 + chance(7, i) * 0.9, frame, i, h - y));
      return f;
    };
  };

  const still = matchMedia("(prefers-reduced-motion: reduce)");
  const loops = [];
  /* * Calls draw(frame) a few times each second while the element is on screen. */
  const loop = (el, draw, fps = 8) => {
    const l = { el, draw, gap: 1000 / fps, last: 0, frame: 20, seen: false };
    loops.push(l);
    draw(l.frame);
    new IntersectionObserver(e => { l.seen = e[e.length - 1].isIntersecting; }, { rootMargin: "80px" }).observe(el);
    return l;
  };
  const tick = now => {
    for (const l of loops) if (l.seen && !still.matches && now - l.last >= l.gap) { l.last = now; l.draw(++l.frame); }
    requestAnimationFrame(tick);
  };
  requestAnimationFrame(tick);
  const redraw = () => { readInks(); for (const l of loops) l.draw(l.frame); };

  /* * Shows each part when the user scrolls to it. Never hides a part that is already on screen. */
  const reveal = selector => {
    if (still.matches) return;
    const seen = new IntersectionObserver(list => {
      for (const e of list) if (e.isIntersecting) { e.target.classList.remove("wait"); seen.unobserve(e.target); }
    }, { rootMargin: "0px 0px -8% 0px" });
    for (const el of document.querySelectorAll(selector))
      if (el.getBoundingClientRect().top > innerHeight) { el.classList.add("wait"); seen.observe(el); }
  };

  const copyButtons = () => {
    for (const b of document.querySelectorAll("[data-copy]")) b.addEventListener("click", async () => {
      const text = document.getElementById(b.dataset.copy).textContent;
      const was = b.textContent;
      try { await navigator.clipboard.writeText(text); b.textContent = "Copied"; }
      catch { b.textContent = "Select and copy it"; }
      setTimeout(() => { b.textContent = was; }, 1800);
    });
  };

  window.Blood = { Field, BAYER, ink, chance, paint, dripField, wordField, loop, redraw, reveal, copyButtons, still };
})();
