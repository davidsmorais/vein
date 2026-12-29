(() => {
  const { Field, BAYER, chance, paint, wordField, loop, redraw, reveal, copyButtons, still } = Blood;
  const root = document.documentElement, $ = s => document.querySelector(s);

  // The app's drop: one shaded shape, 104 by 136 dots, with a wave running down it.
  const dropCanvas = $("[data-drop]");
  const art = document.createElement("canvas");
  art.width = 104; art.height = 136;
  const a = art.getContext("2d", { willReadFrequently: true });
  const g = a.createLinearGradient(7, 30, 97, 133);
  g.addColorStop(0, "#c8c8c8"); g.addColorStop(0.5, "#8a8a8a"); g.addColorStop(1, "#303030");
  a.fillStyle = g;
  a.fill(new Path2D("M52 4 C52 4 97 62 97 88 A45 45 0 0 1 7 88 C7 62 52 4 52 4 Z"));
  a.fillStyle = "#fff";
  a.fill(new Path2D("M24 74 C17 88 19 104 32 114 C26 100 25 88 30 76 Z"));
  const tones = a.getImageData(0, 0, 104, 136).data;
  loop(dropCanvas, frame => {
    const f = new Field(104, 136);
    for (let y = 0; y < 136; y++) for (let x = 0; x < 104; x++) {
      const i = (y * 104 + x) * 4, tone = tones[i] * tones[i + 3] / 65025;
      if (!tone) continue;
      if (tone > 0.98) { f.put(x, y, 3); continue; }
      const turn = (y + 5 * Math.sin(x / 14)) / 44 - (frame % 36) / 36;
      f.put(x, y, 0.25 + tone * 2.7 * (1 + 0.3 * Math.sin(turn * 6.2831855)));
    }
    paint(dropCanvas, f);
  }, 12);

  // The folder tree as a vein. Scrolling pushes the blood down it, and each heading gets a branch.
  const tree = $(".tree"), vessel = $(".vessel");
  let cells = [], W = 0, H = 0, front = 0;
  const grow = () => {
    const small = innerWidth <= 1000, px = small ? 3 : 4;
    W = small ? 16 : 52;
    H = Math.ceil(tree.offsetHeight / px);
    vessel.style.width = W * px + "px"; vessel.style.height = H * px + "px";
    const best = new Map();
    const stamp = (cx, cy, r, along) => {
      for (let y = Math.floor(cy - r); y <= cy + r; y++) for (let x = Math.floor(cx - r); x <= cx + r; x++) {
        if (x < 0 || y < 0 || x >= W || y >= H) continue;
        const off = Math.hypot(x - cx, y - cy) / r;
        if (off > 1) continue;
        const key = y * W + x, had = best.get(key);
        if (!had || had[0] > off) best.set(key, [off, along]);
      }
    };
    const mid = y => small ? 5 + Math.sin(y * 0.05) * 1.8 : 17 + Math.sin(y * 0.021) * 7 + Math.sin(y * 0.057) * 3;
    const top = tree.getBoundingClientRect().top;
    const joints = [...tree.querySelectorAll("h2")].map(h => {
      const b = h.getBoundingClientRect(), line = parseFloat(getComputedStyle(h).lineHeight);
      return Math.round((b.top - top + line * 0.55) / px);
    });
    const end = joints[joints.length - 1], wide = small ? 2.6 : 5.6;
    for (let y = 0; y <= end; y++) stamp(mid(y), y, wide * (1 - 0.45 * y / end), y);
    joints.forEach((to, n) => {
      const from = to - (small ? 14 : 34), x0 = mid(from), x1 = W - 1;
      for (let i = 0; i <= 90; i++) {
        const t = i / 90, x = x0 + (x1 - x0) * t, y = from + (to - from) * (1 - (1 - t) * (1 - t));
        stamp(x, y, (small ? 1.5 : 3.2) * (1 - t * 0.55), from + t * 40);
      }
      if (small) return;
      for (let k = 0; k < 7; k++) { // capillaries off the trunk
        let y = to + 26 + k * 34 + chance(n + 3, k) * 20, x = mid(y), side = k % 2 ? 1 : -1;
        if (y > end - 10) break;
        for (let i = 0, y0 = y; i < 22 + chance(n + 5, k) * 16; i++) {
          x += side * (0.35 + chance(n + 7, k * 50 + i) * 0.5); y += 0.75;
          stamp(x, y, Math.max(1.5 - i * 0.03, 0.75), y0 + i);
        }
      }
    });
    cells = [...best].map(([key, [off, along]]) => [key % W, Math.trunc(key / W), 1 - off, along]);
  };
  const flow = frame => {
    const f = new Field(W, H), box = tree.getBoundingClientRect();
    const goal = still.matches ? H * 2 : (innerHeight * 0.72 - box.top) / box.height * H;
    front = still.matches ? goal : Math.max(front, front + (goal - front) * 0.35);
    for (const [x, y, s, along] of cells) {
      const past = front - along;
      let d = 0.18 + s * 0.55;
      if (past > 0) d = Math.max(d, Math.min(1, past / 14) * (1.1 + s * 1.7) + Math.sin(along * 0.13 - frame * 0.5) * 0.3);
      if (past > 0 && past < 9) d = 3;
      f.put(x, y, d);
    }
    paint(vessel, f);
  };
  grow();
  loop(vessel, flow, 12);
  new ResizeObserver(() => { grow(); flow(0); }).observe(tree);

  // Kinky has to be there before its letters can be turned into blood.
  document.fonts.load("700 100px Kinky", "VEIN").then(() => {
    const c = $("[data-word]"), draw = wordField(c.dataset.word, 220, 124);
    loop(c, frame => paint(c, draw(frame)));
  });

  // Themes and accents, with the values the app uses.
  const THEMES = {
    dark: { bg: "#140a0c", surface: "#1d0f12", raised: "#2a1418", text: "#f3e3e1", muted: "#a98a88", accent: "#d4213d", hover: "#ec3a55", link: "#ff6b7e", dried: "#7a1022", fresh: "#ff4258" },
    darker: { bg: "#040102", surface: "#090304", raised: "#140709", text: "#eadad8", muted: "#967b7b", accent: "#c01a35", hover: "#dc3049", link: "#ff6b7e", dried: "#5f0c1a", fresh: "#f03a50" },
    light: { bg: "#fffaf9", surface: "#f8e9e7", raised: "#f5d9d8", text: "#2a0d12", muted: "#7a5658", accent: "#c2152f", hover: "#a50f26", link: "#b01129", dried: "#e79aa3", fresh: "#8f0a1f" },
  };
  const ACCENTS = { Blood: "#d4213d", Amber: "#d97a0b", Moss: "#3f8f3a", Teal: "#0f8f8a", Azure: "#2a6fdb", Violet: "#8250df" };
  const hsl = hex => {
    const [r, g, b] = [1, 3, 5].map(i => parseInt(hex.slice(i, i + 2), 16) / 255);
    const hi = Math.max(r, g, b), lo = Math.min(r, g, b), l = (hi + lo) / 2, d = hi - lo;
    if (!d) return [0, 0, l];
    const h = hi === r ? ((g - b) / d + 6) % 6 : hi === g ? (b - r) / d + 2 : (r - g) / d + 4;
    return [h * 60, d / (1 - Math.abs(2 * l - 1)), l];
  };
  const hex = (h, s, l) => "#" + [0, 8, 4].map(n => {
    const k = (n + h / 30) % 12;
    return Math.round(255 * (l - s * Math.min(l, 1 - l) * Math.max(-1, Math.min(k - 3, 9 - k, 1)))).toString(16).padStart(2, "0");
  }).join("");
  const light = c => [1, 3, 5].map(i => parseInt(c.slice(i, i + 2), 16) / 255)
    .map(v => v <= 0.04045 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4).reduce((n, v, i) => n + v * [0.2126, 0.7152, 0.0722][i], 0);
  const dress = () => {
    const theme = $("[name=theme]:checked").value, accent = $("[name=accent]:checked").value;
    const p = { ...THEMES[theme] };
    if (accent !== "Blood") {
      const [h, s] = hsl(ACCENTS[accent]);
      for (const k in p) { const [, ps, pl] = hsl(p[k]); p[k] = hex(h, Math.min(ps, Math.max(s, 0.5)), pl); }
      p.accent = ACCENTS[accent];
    }
    p.blood = p.accent;
    p.on = 1.05 / (light(p.accent) + 0.05) < 4.5 ? "#140a0c" : "#ffffff"; // white only where it reads
    for (const k in p) root.style.setProperty("--" + k, p[k]);
    root.style.colorScheme = theme === "light" ? "light" : "dark";
    $("#accent-name").textContent = accent;
    const shot = $("#theme-shot"), name = theme === "dark" ? "main" : theme;
    shot.src = `docs/${name}.png`;
    shot.alt = `VeinExplorer in the ${theme[0].toUpperCase() + theme.slice(1)} theme`;
    redraw();
  };
  for (const i of document.querySelectorAll(".colours input")) i.addEventListener("change", dress);
  if ($(".colours input:checked[value=dark]") === null || $("[name=accent]:checked").value !== "Blood") dress();

  copyButtons();
  reveal(".branch > *, .specimens img, .colours figure, .columns > div, .ways > div, .keys dl, #theme-shot");
})();
