// Terrain library for build.py: paints tiles and builds the matching collision lines. See SKILL.md.
// build.py defines COLS (tileset name -> columns) before this file.
let STYLE;
const W = () => map.width, H = () => map.height;
let _buf = {};                       // layer -> {"x,y": [tileset, id, flags]}
function put(layer, x, y, ts, id, fl) {
  if (x < 0 || y < 0 || x >= map.width || y >= map.height) return;
  (_buf[layer] = _buf[layer] || {})[x + "," + y] = id === null ? null : [ts, id, fl || 0];
}
function ts(name) { const t = map.tilesets.find(t => t.name === name); if (!t) throw new Error("tileset " + name + " missing: " + map.tilesets.map(t=>t.name)); return t; }
const _empty = {};
function blank(name, id) {           // is this tile fully transparent?
  const key = name; let img = _empty[key];
  if (!img) { const t = ts(name); img = _empty[key] = { im: new Image(t.image), m: {} }; }
  if (id in img.m) return img.m[id];
  const c = COLS[name], x0 = (id % c) * 16, y0 = Math.floor(id / c) * 16; let b = true;
  for (let y = 0; y < 16 && b; y += 1) for (let x = 0; x < 16; x += 1)
    if ((img.im.pixel(x0 + x, y0 + y) >>> 24) > 8) { b = false; break; }
  return img.m[id] = b;
}
function stamp(layer, set, tx, ty, w, h, dx, dy, o) {
  o = o || {}; const c = COLS[set];
  for (let j = 0; j < h; j++) for (let i = 0; i < w; i++) {
    const id = (ty + j) * c + tx + i;
    const X = o.flip ? dx + w - 1 - i : dx + i;
    if (o.erase) { put(layer, X, dy + j, set, blank(set, id) ? null : id, o.flip ? Tile.FlippedHorizontally : 0); continue; }
    if (!blank(set, id)) put(layer, X, dy + j, set, id, o.flip ? Tile.FlippedHorizontally : 0);
  }
}
function flush() {
  for (const n in _buf) {
    if (!map.layers.some(l => l.isTileLayer && l.name === n)) throw new Error("add layer '" + n + "' to the header");
    const sets = new Set(Object.values(_buf[n]).filter(v => v).map(v => v[0]));
    if (sets.size > 1) throw new Error("layer " + n + " mixes tilesets: " + [...sets]);   // the game can't draw those
    const e = tileLayer(n).edit();
    for (const k in _buf[n]) { const v = _buf[n][k]; const [x, y] = k.split(",").map(Number); e.setTile(x, y, v ? ts(v[0]).tile(v[1]) : null, v ? v[2] : 0); }
    e.apply();
  }
  for (const l of [...map.layers]) if (l.isTileLayer && !_buf[l.name]) map.removeLayer(l);
}
// ---- solid cells
let S, SL;
function initSolid() { S = []; SL = {}; for (let y = 0; y < H(); y++) S.push(new Array(W()).fill(false)); }
function solid(x, y, w, h) { for (let j = y; j < Math.min(y + h, H()); j++) for (let i = x; i < Math.min(x + w, W()); i++) S[j][i] = true; }
function carve(x, y, w, h) { for (let j = y; j < y + h; j++) for (let i = x; i < x + w; i++) S[j][i] = false; }
// ground from a list of [x, width, surface row]
function ground(list) { let x = 0; for (const [w, r] of list) { solid(x, r, w, H() - r); x += w; } if (x !== W()) throw new Error("ground ends at " + x); }
const sol = (x, y) => y >= H() ? true : x < 0 || x >= W() ? (y < 0 ? false : S[y][Math.max(0, Math.min(W() - 1, x))]) : y < 0 ? S[0][x] : S[y][x];
const rnd = (x, y, n) => { let h = (x * 73856093) ^ (y * 19349663); h = (h ^ (h >>> 13)) * 1274126177; return ((h ^ (h >>> 16)) >>> 0) % n; };
// x: first column, low: the lower surface row, dir "up" (to the right) or "down"
function slope(x, low, dir, kind) { const k = STYLE.slopes[kind || "s"]; const d = k[dir];
  const hi = low - k.rise;
  for (let i = 0; i < k.w; i++) { for (let y = low; y < H(); y++) S[y][x + i] = true; for (let y = hi; y < low; y++) S[y][x + i] = false; }
  const c = dir === "up" ? x + k.w - 1 : x; for (let y = hi; y < low; y++) S[y][c] = true;
  (SL.list = SL.list || []).push({ x, low, hi, dir, k, d });
  for (let i = 0; i < k.w; i++) for (let y = hi - 1; y <= low; y++) SL[(x + i) + "," + y] = 1;
}
const GREEN = { set: "MainLevBuild", cols: 64, L: 0, R: 7, M: [1, 6], F: [2, 4], FR: [5, 5], top: 2, bot: 11,
  foot: { wr: [13, 16], wl: [10, 16] }, footside: true, cr: [9, 1], cl: [14, 1], under: [10, 4, 1],
  slopes: { s: { w: 4, rise: 2, up: [20, 1, 4], down: [16, 1, 4], ux: [6, 44], dx: [20, 58] }, b: { w: 6, rise: 4, up: [18, 7, 6], down: [12, 7, 6], ux: [12, 75], dx: [21, 84] } } };
const ROCK = { dark: [14, 8], set: "MainLevBuild", cols: 38, L: 0, R: 9, M: [1, 8], F: [2, 6], FR: [4, 6], top: 2, bot: 11,
  foot: { wr: [11, 4], wl: [14, 4] }, cr: [11, 1], cl: [14, 1], under: [12, 2, 1],
  slopes: { s: { w: 4, rise: 2, up: [20, 1, 4], down: [16, 1, 4], ux: [2, 64], dx: [0, 62] }, g: { w: 4, rise: 2, up: [20, 19, 4], down: [16, 19, 4], ux: [2, 64], dx: [0, 62] } } };
function nearAir(x, y, n) { for (let j = -n; j <= n; j++) for (let i = -n; i <= n; i++) if (!sol(x + i, y + j)) return true; return false; }
// dark back wall with a ragged left and right edge
function backwall(layer, x, y, w, h, set, c0, r0) { const c = COLS[set]; for (let j = 0; j < h; j++) for (let i = 0; i < w; i++) { const k = i < 2 ? i : i >= w - 2 ? 10 - (w - i) : 2 + i % 6; const id = (r0 + (y + j) % 6) * c + c0 + k; if (!blank(set, id)) put(layer, x + i, y + j, set, id); } }
const dg = (x, y) => sol(x, y) || !!SL[x + ',' + y];
function paint(layer, blades, grassAt) {
  const st = STYLE, c = st.cols, P = (l, x, y, tx, ty) => put(l, x, y, st.set, ty * c + tx);
  for (let y = 0; y < H(); y++) for (let x = 0; x < W(); x++) {
    if (!sol(x, y)) continue;
    const u = sol(x, y - 1) , d = sol(x, y + 1), l = sol(x - 1, y), r = sol(x + 1, y);
    const mid = st.M[0] + x % st.M[1]; const g = grassAt && grassAt(x, y);
    const depth = !u ? 0 : !sol(x, y - 2) ? 1 : 2;
    let t;
    if (!u) {
      t = [!l ? st.L : !r ? st.R : mid, g ? 20 : st.top];
      P(blades, x, y - 1, t[0], g ? 19 : st.top - 1);
    } else if (!l) t = [st.L, !d ? st.bot : depth === 1 ? st.top + 1 : st.top + 2 + y % 6];
    else if (!r) t = [st.R, !d ? st.bot : depth === 1 ? st.top + 1 : st.top + 2 + y % 6];
    else if (!d) t = [st.under[0] + x % st.under[1], st.under[2]];
    else if (!dg(x + 1, y - 1)) t = st.foot.wr;
    else if (!dg(x - 1, y - 1)) t = st.foot.wl;
    else if (!sol(x + 1, y + 1)) t = st.cr;
    else if (!sol(x - 1, y + 1)) t = st.cl;
    else if (depth === 1) t = [mid, g ? 21 : st.top + 1];
    else if (st.dark && !(nearAir(x, y, 3) && rnd(x, y, 3) === 0) && rnd(x, y, 9) !== 0) t = [st.dark[0] + x % 2, st.dark[1] + y % 2];
    else t = [st.F[0] + rnd(x, y, st.F[1]), st.FR[0] + rnd(y, x, st.FR[1]) % (st.bot - st.FR[0] - 1)];
    P(layer, x, y, t[0], t[1]);
    // rubble at the foot of a wall
    if (st.footside && u && d !== undefined) {
      if (!r && sol(x + 1, y + 1)) { P(layer, x, y, 13, 15); if (!SL[(x + 1) + "," + y]) { P(blades, x + 1, y, 14, 15); } }
      if (!l && sol(x - 1, y + 1)) { P(layer, x, y, 10, 15); if (!SL[(x - 1) + "," + y]) { P(blades, x - 1, y, 9, 15); } }
    }
  }
  const inner = (x, y) => { for (let j = -1; j < 2; j++) for (let i = -1; i < 2; i++) if (!sol(x + i, y + j)) return false; return true; };
  for (let y = 1; y < H(); y++) for (let x = 0; x < W(); x++) if (sol(x, y) && sol(x, y - 1) && sol(x - 1, y) && sol(x + 1, y)) {
    if (!dg(x + 1, y - 1) && inner(x - 1, y)) P(layer, x - 1, y, st.foot.wr[0] - 1, st.foot.wr[1]);
    if (!dg(x - 1, y - 1) && inner(x + 1, y)) P(layer, x + 1, y, st.foot.wl[0] + 1, st.foot.wl[1]); }
  for (const s of SL.list || []) { const [tx, ty, h] = s.d;
    for (let j = 0; j < s.k.rise + 2; j++) for (let i = 0; i < s.k.w; i++) { const id = (ty + j) * c + tx + i, X = s.x + i, Y = s.hi - 1 + j;
      if (blank(st.set, id)) { put(layer, X, Y, st.set, null); } else put(layer, X, Y, st.set, id); put(blades, X, Y, st.set, null); } }
}
function collide() {
  const gy = r => r * 16 + 1, line = (lay, x0, y0, x1, y1) => addObject(lay, { x: x0, y: y0, points: [[0, 0], [x1 - x0, y1 - y0]] });
  const top = (x, y) => S[y][x] && !(y > 0 && S[y - 1][x]) && !SL[x + "," + y];
  for (let y = 1; y < H(); y++) for (let x = 0; x < W(); x++) if (top(x, y)) { let e = x; while (e < W() && top(e, y)) e++; line("Ground", e * 16, gy(y), x * 16, gy(y)); x = e; }
  for (const s of SL.list || []) { const a = s.x * 16, e = a + s.k.w * 16, [p, q] = s.dir === "up" ? s.k.ux : s.k.dx, lo = gy(s.low), hi = gy(s.hi), y0 = s.dir === "up" ? lo : hi, y1 = s.dir === "up" ? hi : lo;
    if (p > 1) line("Ground", a + p, y0, a, y0); line("Ground", a + p, y0, a + q, y1); if (a + q < e - 1) line("Ground", e, y1, a + q, y1); }
  const exp = (x, y, dx) => S[y][x] && x + dx >= 0 && x + dx < W() && !S[y][x + dx] && !SL[x + "," + y];
  for (const dx of [-1, 1]) for (let x = 0; x < W(); x++) for (let y = 0; y < H(); y++) if (exp(x, y, dx)) { let e = y; while (e < H() && exp(x, e, dx)) e++; const X = (dx < 0 ? x : x + 1) * 16; line("Wall", X, e * 16 + 1, X, y * 16 + 2); y = e; }
  const bot = (x, y) => S[y][x] && y + 1 < H() && !S[y + 1][x];
  for (let y = 0; y < H() - 1; y++) for (let x = 0; x < W(); x++) if (bot(x, y)) { let e = x; while (e < W() && bot(e, y)) e++; line("Wall", x * 16, y * 16 + 14, e * 16, y * 16 + 14); x = e; }
  line("Wall", 0, H() * 16, 0, 0); line("Wall", W() * 16, H() * 16, W() * 16, 0);
}
// one-way ledge: w cells wide at surface row r; [tx, ty, w, h] = left..right piece in the tileset, ty is the blade row
function ledge(layer, x, r, w, p) { const c = STYLE.cols;
  for (let i = 0; i < w; i++) { const k = i < p.e ? i : i >= w - p.e ? p.w - (w - i) : p.e + (i - p.e) % (p.w - 2 * p.e);
    for (let j = 0; j < p.h; j++) { const id = (p.y + j) * c + p.x + k; if (!blank(STYLE.set, id)) put(layer, x + i, r - 1 + j, STYLE.set, id); } }
  plat(x * 16 + 2, r, w * 16 - 4); }
function plat(x, r, w) { addObject("Platform", { x, y: r * 16 + 1, width: w, height: 1.1667 }); }
function portal(x, r, map_, id, o) { addObject("Portal", { x, y: r * 16 - 40, width: 28, height: 40.6667, props: { destMap: map_, destPortalID: id, isLocked: false, shouldAdjustOffsetX: false, willInteractOnContact: false } }); }
function anim(x, y, dir, name, iv, fl, z) { const p = { textureResDir: dir, framesName: name, frameInterval: iv, flipped: !!fl }; if (z) p.zOrder = z; addObject("AnimatedObjects", { x, y, width: 8.66667, height: 9.33337, props: p }); }
function npc(x, r, name, extra) { addObject("Npcs", { x, y: r * 16 - 24, props: Object.assign({ json: "Data/character/" + name + ".json" }, extra || {}) }); }
function chest(x, r, items) { addObject("Chest", { x, y: r * 16 - 31, width: 20.5, height: 19, props: { items: items.join("\n") } }); }
function trigger(x, y, w, h, p) { addObject("Trigger", { x, y, width: w, height: h, props: Object.assign({ cmds: "", canBeTriggeredOnlyOnce: false, canBeTriggeredOnlyByPlayer: false, shouldBlockWhileInBossFight: false, controlHintText: "", damage: 0 }, p) }); }
