// Helpers available to edit scripts. `map` is the open TileMap.
// Tile coordinates are cells, object coordinates are pixels; y grows downwards in both.
function _layers(kind) {
  const out = [];
  (function walk(parent) {
    for (const l of parent.layers) {
      if (l.isGroupLayer) walk(l);
      else if (kind === "tile" ? l.isTileLayer : l.isObjectLayer) out.push(l);
    }
  })(map);
  return out;
}
function _named(kind, name) {
  const all = _layers(kind), hits = all.filter(l => l.name === name);
  if (hits.length !== 1)
    throw new Error(hits.length + " " + kind + " layers named '" + name + "'; have: " + all.map(l => l.name).join(", "));
  return hits[0];
}
function tileLayer(name) { return _named("tile", name); }
function objectLayer(name) { return _named("object", name); }
function tile(tileset, id) {
  const hits = map.tilesets.filter(t => t.name === tileset);
  if (hits.length !== 1) throw new Error(hits.length + " tilesets named '" + tileset + "'");
  const t = hits[0].tile(id);
  if (!t) throw new Error("no tile " + id + " in tileset '" + tileset + "'");
  return t;
}
function _inside(x, y, w, h) {
  if (x < 0 || y < 0 || w < 1 || h < 1 || x + w > map.width || y + h > map.height)
    throw new Error("area " + [x, y, w, h] + " is outside the map (" + map.width + "x" + map.height + ")");
}
// t: a tile, or null to erase. flags: e.g. Tile.FlippedHorizontally
function fill(layerName, x, y, w, h, t, flags) {
  _inside(x, y, w, h);
  const e = tileLayer(layerName).edit();
  for (let j = 0; j < h; j++) for (let i = 0; i < w; i++) e.setTile(x + i, y + j, t, flags || 0);
  e.apply();
}
function setTile(layerName, x, y, t, flags) { fill(layerName, x, y, 1, 1, t, flags); }
// Copies cells, including flips and empty cells, within one layer or to another one.
function copyRect(srcLayer, x, y, w, h, dstLayer, dx, dy) {
  _inside(x, y, w, h); _inside(dx, dy, w, h);
  const src = tileLayer(srcLayer), cells = [];
  for (let j = 0; j < h; j++) for (let i = 0; i < w; i++)
    cells.push([dx + i, dy + j, src.tileAt(x + i, y + j), src.flagsAt(x + i, y + j)]);
  const e = tileLayer(dstLayer).edit();
  for (const c of cells) e.setTile(c[0], c[1], c[2], c[3]);
  e.apply();
}
function object(layerName, id) {
  const o = objectLayer(layerName).objects.find(o => o.id === id);
  if (!o) throw new Error("no object " + id + " in '" + layerName + "'");
  return o;
}
// spec: {x, y, width, height, name, points: [[dx,dy],...], props: {...}}
function addObject(layerName, spec) {
  const o = new MapObject(spec.name || "");
  if (spec.points) {
    o.shape = MapObject.Polyline;
    o.polygon = spec.points.map(p => ({ x: p[0], y: p[1] }));
  }
  o.x = spec.x; o.y = spec.y;
  o.width = spec.width || 0; o.height = spec.height || 0;
  for (const k in spec.props || {}) o.setProperty(k, spec.props[k]);
  objectLayer(layerName).addObject(o);
  return o;
}
