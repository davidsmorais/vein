(() => {
  const { Field, chance, paint, wordField, loop, redraw, reveal, copyButtons, still } = Blood;
  const root = document.documentElement, $ = s => document.querySelector(s);

  // The dithered logo, directly from the README. A wave moves down it, and drops fall from its drips.
  const hero = $("[data-logo]"), LW = 128, LH = 150;
  const TIPS = [[30, 114], [55, 105], [82, 118], [107, 106]];
  const logo = new Image();
  logo.onload = () => {
    const art = document.createElement("canvas");
    art.width = LW; art.height = LW;
    const a = art.getContext("2d", { willReadFrequently: true });
    a.drawImage(logo, 0, 0, LW, LW);
    const px = a.getImageData(0, 0, LW, LW).data;
    loop(hero, frame => {
      const f = new Field(LW, LH);
      TIPS.forEach(([x, y], i) => {
        const span = 44 + i * 13, at = ((frame + i * 17) % span) / span;
        if (at > 0.55) { const fall = (at - 0.55) / 0.45; f.ball(x, y + fall * fall * (LH - y + 6), 3, 3.1); }
      });
      for (let y = 0; y < LW; y++) for (let x = 0; x < LW; x++) {
        const i = (y * LW + x) * 4;
        if (px[i + 3] < 128) continue;
        const red = px[i] / 255, shine = px[i + 1] / 255;
        const turn = (y + 5 * Math.sin(x / 14)) / 44 - (frame % 36) / 36;
        f.put(x, y, Math.max(0.7, 0.15 + red * 2.25 * (1 + 0.16 * Math.sin(turn * 6.2831855)) + shine * 1.7));
      }
      paint(hero, f);
    }, 12);
  };
  logo.src = hero.dataset.logo;

  // The folder tree as a vein. The scroll position moves the blood down the vein, and each heading gets a branch.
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
      for (let k = 0; k < 7; k++) { // capillaries from the trunk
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

  // The Kinky font must load before the code can change its letters into blood.
  document.fonts.load("700 100px Kinky", "VEIN").then(() => {
    const c = $("[data-word]"), draw = wordField(c.dataset.word, 220, 124);
    loop(c, frame => paint(c, draw(frame)));
  });

  // Themes and accents, with the values that the app uses.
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
    p.on = 1.05 / (light(p.accent) + 0.05) < 4.5 ? "#140a0c" : "#ffffff"; // white only where the user can read it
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
