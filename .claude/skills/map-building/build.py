#!/usr/bin/env python3
"""Build a whole map from a script: blank map -> tiles + collision -> checks -> picture. See SKILL.md.

build.py SCRIPT.js Map/Area/Name.tmx [--png out.png] [--objects] [--overwrite]
"""
import argparse, json, os, re, struct, subprocess, sys, tempfile
import xml.etree.ElementTree as ET
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
RES = ROOT / "Resources"
TOOL = HERE.parent / "tiled-map" / "tiledmap.py"
OBJECT_LAYERS = ("Ground Platform Wall PivotMarker CliffMarker Trigger Portal Chest Player Npcs "
                 "LightSources AnimatedObjects").split()


def die(msg):
    sys.exit(f"error: {msg}")


def blank_map(head, out):
    """A map of the right size with empty layers. Tiled's scripts can't resize a map."""
    w, h = head["size"]
    root = ET.Element("map", dict(version="1.10", tiledversion="1.11.0", orientation="orthogonal",
                                  renderorder="right-down", width=str(w), height=str(h), tilewidth="16",
                                  tileheight="16", infinite="0", nextlayerid="100", nextobjectid="1"))
    gid, cols = 1, {}
    for name, image in head["tilesets"].items():
        path = RES / image
        if not path.is_file():
            die(f"no such tileset image: {path}")
        iw, ih = struct.unpack(">II", path.read_bytes()[16:24])
        cols[name], count = iw // 16, (iw // 16) * (ih // 16)
        ts = ET.SubElement(root, "tileset", dict(firstgid=str(gid), name=name, tilewidth="16", tileheight="16",
                                                 tilecount=str(count), columns=str(cols[name])))
        ET.SubElement(ts, "image", dict(source=os.path.relpath(path, out.parent), width=str(iw), height=str(ih)))
        gid += count
    ids = iter(range(1, 100))
    for name in OBJECT_LAYERS:
        ET.SubElement(root, "objectgroup", dict(id=str(next(ids)), name=name))
    zeros = ",\n".join(",".join("0" * w) for _ in range(h))
    for name in head["layers"]:
        layer = ET.SubElement(root, "layer", dict(id=str(next(ids)), name=name, width=str(w), height=str(h)))
        ET.SubElement(layer, "data", dict(encoding="csv")).text = zeros
    return ET.tostring(root, encoding="unicode", xml_declaration=True), cols


def check(path):
    """Mistakes that only show up as a crash or a dead end in the game."""
    bad = []
    for group in ET.parse(path).getroot().findall("objectgroup"):
        for i, o in enumerate(group.findall("object")):
            p = {q.get("name"): q.get("value") or q.text or "" for q in o.iter("property")}
            where = f"{group.get('name')}[{i}]"
            if group.get("name") == "AnimatedObjects":
                d = RES / p["textureResDir"]
                plist = d / "spritesheet.plist"
                key = f"<key>{d.name}_{p['framesName']}/0.png"
                if not plist.is_file() or key not in plist.read_text():
                    bad.append(f"{where}: no frames '{p['framesName']}' in {p['textureResDir']} (the game would crash)")
            elif group.get("name") == "Portal":
                dest = RES / p["destMap"]
                if not dest.is_file():
                    bad.append(f"{where}: {p['destMap']} doesn't exist yet")
                    continue
                there = ET.parse(dest).getroot().findall("objectgroup[@name='Portal']/object")
                if int(p["destPortalID"]) >= len(there):
                    bad.append(f"{where}: {p['destMap']} has no portal {p['destPortalID']}")
            for f in re.findall(r"Data/[\w/.-]+\.json", " ".join(p.values())):
                if not (RES / f).is_file():
                    bad.append(f"{where}: {f} doesn't exist")
    return bad


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("script", type=Path)
    ap.add_argument("map", help="relative to Resources/")
    ap.add_argument("--png", type=Path)
    ap.add_argument("--objects", action="store_true", help="also draw the objects in the picture")
    ap.add_argument("--overwrite", action="store_true", help="replace an existing map, losing what was edited by hand")
    a = ap.parse_args()

    out = RES / a.map
    if out.exists() and not a.overwrite:
        die(f"{a.map} exists. --overwrite replaces all of it, including changes made by hand in Tiled")
    source = a.script.read_text()
    m = re.match(r"\s*/\*\s*(\{.*?\})\s*\*/", source, re.S)
    if not m:
        die("the script must begin with a /* { JSON header } */, see SKILL.md")
    head = json.loads(m[1])

    out.parent.mkdir(parents=True, exist_ok=True)
    text, cols = blank_map(head, out)
    with tempfile.TemporaryDirectory(prefix="map-building-") as tmp:
        full = Path(tmp, a.script.name)
        full.write_text(f"const COLS = {json.dumps(cols)};\n" + (HERE / "lib.js").read_text() + source +
                        f"\nconst _p = {json.dumps(head['properties'])};\n"
                        "for (const k in _p) map.setProperty(k, _p[k]);\nflush();\n")
        # Build next to the map, so that an existing map survives a broken script.
        draft = out.with_name("." + out.name)
        try:
            draft.write_text(text)
            r = subprocess.run([sys.executable, TOOL, "edit", draft, full, "--force"], capture_output=True, text=True)
            if r.returncode:
                die((r.stdout + r.stderr).strip())
            if out.exists():
                saved = subprocess.run([sys.executable, TOOL, "restore", out, draft], capture_output=True, text=True)
                if saved.returncode:
                    die((saved.stdout + saved.stderr).strip())
                print(saved.stdout.strip())
            else:
                os.replace(draft, out)
        finally:
            draft.unlink(missing_ok=True)
    print(f"built: {out.relative_to(ROOT)}")
    for line in check(out):
        print("PROBLEM:", line)
    if a.png:
        subprocess.run([sys.executable, TOOL, "render", out, a.png] + (["--objects"] if a.objects else []), check=True)


if __name__ == "__main__":
    main()
