#!/usr/bin/env python3
"""Inspect, edit, render and restore .tmx maps with the installed Tiled. See SKILL.md."""
import argparse, base64, collections, datetime, gzip, hashlib, json, os, re, struct
import subprocess, sys, tempfile, zlib
import xml.etree.ElementTree as ET
from pathlib import Path

HERE = Path(__file__).resolve().parent
BACKUPS = HERE / "backups"
TILED = os.environ.get("TILED_BIN", "/Applications/Tiled.app/Contents/MacOS/Tiled")
FLAGS = 0xF0000000

# The game identifies these by their position in the layer (portal links, save data).
ORDERED = ("Portal", "Trigger", "Chest")
# Properties GameMap.cc reads without a fallback.
REQUIRED = {
    "Portal": ("destMap", "destPortalID", "willInteractOnContact", "shouldAdjustOffsetX", "isLocked"),
    "Trigger": ("cmds", "canBeTriggeredOnlyOnce", "canBeTriggeredOnlyByPlayer",
                "shouldBlockWhileInBossFight", "controlHintText", "damage"),
    "Npcs": ("json",),
    "Chest": ("items",),
    "AnimatedObjects": ("textureResDir", "framesName", "frameInterval"),
}
POLYLINES = ("Ground", "Wall", "PivotMarker", "CliffMarker")
RECTS = ("Platform", "Portal", "Trigger")


def die(msg):
    sys.exit(f"error: {msg}")


def props(el):
    return {p.get("name"): (p.get("type", "string"), p.get("value", p.text or ""))
            for p in el.findall("properties/property")}


def cells(layer):
    data = layer.find("data")
    if data.find("chunk") is not None:
        die("infinite maps are not supported")
    enc, comp, text = data.get("encoding"), data.get("compression"), (data.text or "").strip()
    if enc == "csv":
        return [int(v) for v in text.replace("\n", "").split(",")]
    if enc != "base64":
        return [int(t.get("gid", 0)) for t in data.findall("tile")]
    raw = base64.b64decode(text)
    if comp == "zlib":
        raw = zlib.decompress(raw)
    elif comp == "gzip":
        raw = gzip.decompress(raw)
    elif comp:
        die(f"unsupported layer compression: {comp}")
    return list(struct.unpack(f"<{len(raw) // 4}I", raw))


class Map:
    def __init__(self, path):
        self.root = r = ET.parse(path).getroot()
        self.w, self.h = int(r.get("width")), int(r.get("height"))
        self.tw, self.th = int(r.get("tilewidth")), int(r.get("tileheight"))
        self.props = props(r)
        self.tilesets = sorted((int(t.get("firstgid")), t.get("name") or t.get("source"),
                                int(t.get("tilecount") or 0)) for t in r.findall("tileset"))
        self.layers = list(r.iter("layer"))
        self.groups = list(r.iter("objectgroup"))
        self.groups = [g for g in self.groups if g.get("name") is not None]

    def tile(self, gid):
        flip = "".join(c for c, b in zip("HVDR", (31, 30, 29, 28)) if gid >> b & 1)
        gid &= ~FLAGS
        if not gid:
            return "."
        first, name = next((f, n) for f, n, _ in reversed(self.tilesets) if f <= gid)
        return f"{name}:{gid - first}" + (f"/{flip}" if flip else "")


def obj(o):
    line = o.find("polyline")
    return {"id": int(o.get("id")), "name": o.get("name", ""),
            **{k: float(o.get(k, 0)) for k in ("x", "y", "width", "height")},
            **({"points": line.get("points")} if line is not None else {}),
            "props": {k: v for k, (_, v) in props(o).items()}}


def keyed(els):
    """Layers by id; old maps have none, so fall back to name + occurrence."""
    seen, out = collections.Counter(), {}
    for e in els:
        n = e.get("name")
        out[(n, seen[n])] = e
        seen[n] += 1
    return out


def compare(a, b):
    """Return (change descriptions, rule violations) between two maps."""
    out, bad = [], []
    if (a.w, a.h) != (b.w, b.h):
        out.append(f"map size {a.w}x{a.h} -> {b.w}x{b.h}")
    for k in sorted(a.props.keys() | b.props.keys()):
        if a.props.get(k) != b.props.get(k):
            out.append(f"map property {k}: {a.props.get(k)} -> {b.props.get(k)}")
    if [t[1] for t in a.tilesets] != [t[1] for t in b.tilesets]:
        out.append(f"tilesets: {[t[1] for t in a.tilesets]} -> {[t[1] for t in b.tilesets]}")

    la, lb = keyed(a.layers), keyed(b.layers)
    for k in la.keys() | lb.keys():
        if k not in la or k not in lb:
            out.append(f"tile layer {k[0]}: {'added' if k in lb else 'REMOVED'}")
            continue
        old, new = cells(la[k]), cells(lb[k])
        wa, wb = int(la[k].get("width")), int(lb[k].get("width"))
        old = {(i % wa, i // wa): a.tile(g) for i, g in enumerate(old) if g}
        new = {(i % wb, i // wb): b.tile(g) for i, g in enumerate(new) if g}
        diff = [p for p in old.keys() | new.keys() if old.get(p) != new.get(p)]
        if diff:
            xs, ys = [p[0] for p in diff], [p[1] for p in diff]
            out.append(f"tile layer {k[0]}: {len(diff)} cells changed, within "
                       f"x {min(xs)}..{max(xs)}, y {min(ys)}..{max(ys)}")
    for what, x, y in (("tile layer", la, lb), ("object layer", keyed(a.groups), keyed(b.groups))):
        if x.keys() == y.keys() and list(x) != list(y):
            out.append(f"{what} order changed")
        for k in x.keys() & y.keys():
            ax, ay = ({n: v for n, v in e.attrib.items() if n not in ("id", "width", "height")} for e in (x[k], y[k]))
            if ax != ay or props(x[k]) != props(y[k]):
                out.append(f"{what} {k[0]}: attributes or properties changed")

    ga, gb = keyed(a.groups), keyed(b.groups)
    for k in ga.keys() | gb.keys():
        name = k[0]
        if k not in ga or k not in gb:
            out.append(f"object layer {name}: {'added' if k in gb else 'REMOVED'}")
        old = [obj(o) for o in ga[k].findall("object")] if k in ga else []
        new = [obj(o) for o in gb[k].findall("object")] if k in gb else []
        oi, ni = {o["id"]: o for o in old}, {o["id"]: o for o in new}
        for i in oi.keys() - ni.keys():
            out.append(f"object layer {name}: removed {json.dumps(oi[i])}")
        for o in new:
            before = oi.get(o["id"])
            if before == o:
                continue
            out.append(f"object layer {name}: " + (f"changed {json.dumps(before)} -> {json.dumps(o)}"
                                                   if before else f"added {json.dumps(o)}"))
            missing = [p for p in REQUIRED.get(name, ()) if p not in o["props"]]
            if missing:
                bad.append(f"{name} object {o['id']} lacks properties the game reads: {', '.join(missing)}")
            if name in POLYLINES and len(o.get("points", "").split()) < 2:
                bad.append(f"{name} object {o['id']} must be a polyline with at least 2 points")
            if name in RECTS and not (o["width"] > 0 and o["height"] > 0):
                bad.append(f"{name} object {o['id']} must be a rectangle with a size")
        if name in ORDERED and [o["id"] for o in new][:len(old)] != [o["id"] for o in old]:
            bad.append(f"{name} objects were removed or reordered; the game uses their position as ID")
        if name == "Player" and old and not new:
            bad.append("the Player spawn was removed")
    return out, bad


def run_tiled(body, args):
    """Run JS in Tiled. It exits 0 even when the script throws, so look for a marker."""
    with tempfile.TemporaryDirectory(prefix="tiledmap-") as tmp:
        script = Path(tmp, "script.js")
        script.write_text(body + '\ntiled.log("@@done@@");\n')
        try:
            r = subprocess.run([TILED, "--evaluate", script, *map(str, args)],
                               capture_output=True, text=True, timeout=90)
        except FileNotFoundError:
            die(f"Tiled not found at {TILED}; set TILED_BIN")
        except subprocess.TimeoutExpired:
            die("Tiled did not finish within 90 s")
    text = r.stdout + r.stderr
    log = [l for l in text.splitlines() if l.strip() and "@@done@@" not in l
           and not l.startswith("Evaluating ") and "tilesets loaded at exit" not in l and "libpng warning" not in l]
    return "@@done@@" in text, "\n".join(log)


OPEN = ('const map = tiled.mapFormat("tmx").read(tiled.scriptArguments[0]);\n'
        'if (!map) throw new Error("Tiled could not read the map");\n')


def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def backup(path):
    folder = BACKUPS / re.sub(r"[^\w.-]+", "_", os.path.relpath(path, HERE.parents[2]))
    folder.mkdir(parents=True, exist_ok=True)
    dst = folder / (datetime.datetime.now().strftime("%Y%m%d-%H%M%S-%f") + ".tmx")
    subprocess.run(["/bin/cp", "-cp", path, dst], check=True)  # clone: keeps all timestamps
    if sha(dst) != sha(path):
        die("backup does not match the map; nothing was changed")
    return dst


def cmd_inspect(a):
    m = Map(a.map)
    if a.region:
        if not a.layer:
            die("--region needs --layer")
        x, y, w, h = a.region
        hits = [l for l in m.layers if l.get("name") == a.layer]
        if len(hits) != 1:
            die(f"{len(hits)} tile layers named {a.layer}")
        if x < 0 or y < 0 or w < 1 or h < 1 or x + w > m.w or y + h > m.h:
            die(f"region is outside the map ({m.w}x{m.h})")
        c = cells(hits[0])
        for j in range(y, y + h):
            print(f"y={j}:", " ".join(m.tile(c[j * m.w + i]) for i in range(x, x + w)))
        return
    if a.layer:
        found = False
        for l in m.layers:
            if l.get("name") == a.layer:
                found = True
                n = collections.Counter(m.tile(g) for g in cells(l) if g)
                print(f"tile layer {a.layer}: {sum(n.values())} cells used; most used:")
                for t, k in n.most_common(25):
                    print(f"  {t}  x{k}")
        for g in m.groups:
            if g.get("name") == a.layer:
                found = True
                print(f"object layer {a.layer} (index = in-game ID for {', '.join(ORDERED)}):")
                for i, o in enumerate(g.findall("object")):
                    print(f"  [{i}] {json.dumps(obj(o))}")
        if not found:
            die(f"no layer named {a.layer}")
        return
    print(f"{a.map}: {m.w}x{m.h} cells of {m.tw}x{m.th} px")
    print("properties:", json.dumps({k: v for k, (_, v) in m.props.items()}))
    print("tilesets:")
    for _, n, c in m.tilesets:
        print(f"  {n} ({c} tiles)")
    print("layers, bottom to top:")
    for l in m.root.iter():
        if l.tag == "layer":
            print(f"  tile    {l.get('name')}: {sum(1 for g in cells(l) if g)} cells"
                  + (" (hidden)" if l.get("visible") == "0" else ""))
        elif l.tag == "objectgroup" and l.get("name") is not None:
            print(f"  object  {l.get('name')}: {len(l.findall('object'))} objects")


def cmd_edit(a):
    user, prelude = Path(a.script).read_text(), OPEN + (HERE / "prelude.js").read_text()
    before, old = sha(a.map), Map(a.map)
    # Same folder as the map, so Tiled keeps the relative image paths.
    fd, tmp = tempfile.mkstemp(prefix=".tiledmap-", suffix=".tmx", dir=a.map.parent)
    os.close(fd)
    tmp = Path(tmp)
    try:
        body = (prelude + "(function () {\n" + user + "\n})();\n"
                'const _err = tiled.mapFormat("tmx").write(map, tiled.scriptArguments[1]);\n'
                'if (_err) throw new Error(_err);\n')
        ok, log = run_tiled(body, [a.map, tmp])
        offset = prelude.count("\n") + 1
        # Point stack traces at the user's script instead of the temporary one.
        log = re.sub(r"file://\S*?/script\.js:(\d+)",
                     lambda m: f"{Path(a.script).name}:{int(m[1]) - offset}" if int(m[1]) > offset else "helper", log)
        log = log.replace("\\n", "\n")
        if log:
            print(log)
        if not ok:
            die("the script failed; the map was not changed")
        changes, bad = compare(old, Map(tmp))
        print("\n".join(changes) or "no changes")
        if bad:
            print("\n".join("RULE: " + b for b in bad))
            if not a.force:
                die("refused, the map was not changed (--force overrides; ask the user first)")
        if a.dry_run or not changes:
            print("map not written")
            return
        saved = backup(a.map)
        if sha(a.map) != before:
            die("the map changed on disk meanwhile; not overwriting it, run again")
        os.chmod(tmp, a.map.stat().st_mode & 0o777)
        os.replace(tmp, a.map)
        print(f"written: {a.map}\nbackup: {saved}")
    finally:
        tmp.unlink(missing_ok=True)


def cmd_render(a):
    m = Map(a.map)
    x, y, w, h = a.region or (0, 0, m.w, m.h)
    if x < 0 or y < 0 or w < 1 or h < 1 or x + w > m.w or y + h > m.h:
        die(f"region is outside the map ({m.w}x{m.h})")
    out = Path(a.out).resolve()
    if out.suffix != ".png":
        die("the output must be a .png file")
    out.unlink(missing_ok=True)
    body = OPEN + f"""
const only = {json.dumps(a.only)};
for (const l of map.layers) {{
  if (only) l.visible = only.includes(l.name);
  if (l.isObjectLayer && !{json.dumps(a.objects)}) l.visible = false;
}}
let img = map.toImage(Qt.size({m.w * m.tw}, {m.h * m.th}));
img = img.copy({x * m.tw}, {y * m.th}, {w * m.tw}, {h * m.th});
if ({a.scale} !== 1) img = img.scaled({w * m.tw * a.scale}, {h * m.th * a.scale});
img.save(tiled.scriptArguments[1]);
"""
    ok, log = run_tiled(body, [a.map, out])
    if not ok or not out.exists():
        die("render failed\n" + log)
    print(f"{out} ({w * m.tw * a.scale}x{h * m.th * a.scale} px)")


def cmd_restore(a):
    src = Path(a.backup).resolve()
    ET.parse(src)
    print("current version saved as:", backup(a.map))
    tmp = a.map.with_name(f".tiledmap-restore-{os.getpid()}.tmx")
    subprocess.run(["/bin/cp", "-cp", src, tmp], check=True)
    os.replace(tmp, a.map)
    print("restored:", a.map)


def region(s):
    try:
        x, y, w, h = map(int, s.split(","))
    except ValueError:
        raise argparse.ArgumentTypeError("use x,y,width,height in cells")
    return x, y, w, h


def tmx(s):
    p = Path(s).resolve()
    if p.suffix != ".tmx" or not p.is_file():
        raise argparse.ArgumentTypeError(f"not a .tmx file: {s}")
    return p


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    sub = ap.add_subparsers(required=True)

    def add(name, fn):
        p = sub.add_parser(name)
        p.add_argument("map", type=tmx)
        p.set_defaults(fn=fn)
        return p
    p = add("inspect", cmd_inspect)
    p.add_argument("--layer")
    p.add_argument("--region", type=region, metavar="X,Y,W,H")
    p = add("edit", cmd_edit)
    p.add_argument("script")
    p.add_argument("--dry-run", action="store_true")
    p.add_argument("--force", action="store_true")
    p = add("render", cmd_render)
    p.add_argument("out")
    p.add_argument("--region", type=region, metavar="X,Y,W,H")
    p.add_argument("--scale", type=int, default=1)
    p.add_argument("--only", action="append", metavar="LAYER")
    p.add_argument("--objects", action="store_true", help="draw object layers too")
    p = add("restore", cmd_restore)
    p.add_argument("backup")
    a = ap.parse_args()
    a.fn(a)


if __name__ == "__main__":
    main()
