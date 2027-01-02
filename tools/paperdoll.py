#!/usr/bin/env python3
"""Paperdoll art tool: cuts a character's baked spritesheet into a body and equipment pieces, and draws item pieces.

Needs python3 and Pillow. All the art, masks and recipes live in Resources/, this file is only code.

  paperdoll.py segment <c> [--anims a,b]      region masks for every frame (heuristics, then the overrides)
  paperdoll.py anchors <c>                    print the weapon and head anchors of every frame (after overrides)
  paperdoll.py build [<c>] [--items a,b]      base.png, the default pieces and every item's layers
  paperdoll.py verify <c>                     base + default pieces == spritesheet.png; masks, body and items are up to
                                              date; every item has a recipe for this character and every layer and
                                              item file an item; notes: colours that a recipe does not recolour
  paperdoll.py sheet <c> -o out.png [--items a,b] [--anims a,b] [--zoom 4] [--pairs]
  paperdoll.py sheet <c> -o folder --all-items [...]              one picture per item
  paperdoll.py masks <c> -o out.png [--anims a,b] [--zoom 4]      colour-coded regions next to the frames
  paperdoll.py dump <c> <anim>/<n> [--labels]                     a frame as text, with coordinates
  paperdoll.py new <c> <item> --slot armor | --like other_item    a first recipe for an item (ramp of its icon)
  paperdoll.py init <c>                                           a first config.json for a new character
  paperdoll.py repack <c>                     a new spritesheet.png and .plist from the frame folders, as a grid of whole
                                              frames: needed where a trimmed sheet would cut off hats, capes and weapons

Files of a character, in Texture/character/<c>/paperdoll/src/ (<anim> is without the "<c>_" prefix):
  config.json              palette: "#rrggbb": [letter, class], and the list of hand-checked "trusted" animations,
                           weaponLength (of the baked weapon from the side); optional: shin (height of the boots),
                           skull (rows from the top of the hair to the face), face (skin pixels of a whole face),
                           outline, underclothes (colours of the naked body),
                           dark (20): pixels below this brightness are outline or black cloth; 0 = there is no outline,
                           ops: overrides for every frame, smooth: false, flash (0.45), weaponMin (6), learnWeapon: see
                           segment, templates: see find_templates, torsoHalf (5), headHeight (14)
  items/<item>.json        what is different on this character: laid over the recipe of the item, see load_recipe. If there
                           is a folder items/, it needs a file for every item, see lacks_own
  overrides/<anim>.json    {"<n>": [op, ...]}, applied in order after the heuristics, so segment never loses them;
                           "*" holds ops for all frames of the animation, applied first
  anchors/<anim>.json      {"<n>": {"weapon": {...}, "head": {...}, "torso": {...}, "cape": {...}}}, replaces the detected values key by key
                           "glow" in it makes the frame a glowing copy of another one, see Glow
  masks/<anim>/<n>.png     output of segment and input of build (indexed, index = position in LABELS)

An op is {"to": label, <area>, <filters>} or {"copy": "<anim>/<n>", "dx": 0, "dy": 0}.
  area:    "poly": [[x,y],...] | "rect": [x0,y0,x1,y1] | "px": [[x,y],...] | "rows": {"y": [x0,x1, x0,x1...]}
           | "flood": [x,y] (the connected pixels with the same label) | nothing (the whole frame). Inclusive.
           | "bottom": [a, b] the rows that are a to b px above the lowest pixel of the figure (without fx, weapon)
           | "head": [x0,y0,x1,y1] a rect measured from the top of the head (see templates), x towards the face
  filters: "from": [labels], "colors": "letters of the palette"
  "paint": "#rrggbb[aa]" | "" | "fx" (the nearest effect pixel, for a weapon that lies on a glow) instead of "to" alone: says what is BEHIND the weapon there (with "to" as its region;
           "" = nothing), for places where the automatic filling is wrong.
"""
import argparse
import json
import math
import os
import plistlib
import re
import sys
from collections import Counter, deque

from PIL import Image, ImageDraw

ROOT = os.environ.get('PAPERDOLL_TEXTURES') or \
    os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'Resources', 'Texture')
ITEMS = os.path.join(ROOT, 'item', 'equipment')

LABELS = ['none', 'body', 'cape', 'armor', 'gauntlets', 'boots', 'weapon', 'fx', 'headgear']
NONE, BODY, CAPE, ARMOR, GAUNTLETS, BOOTS, WEAPON, FX, HEADGEAR = range(len(LABELS))
LABEL_RGB = [(0, 0, 0), (235, 200, 160), (70, 160, 70), (210, 60, 60), (250, 210, 40), (60, 110, 240),
             (230, 230, 240), (255, 0, 255), (0, 220, 220)]
LABEL_CHR = ' .CAGBWFH'

BACK_ORDER = ['cape', 'armor', 'boots', 'gauntlets', 'headgear', 'weapon']
FRONT_ORDER = ['boots', 'armor', 'gauntlets', 'cape', 'headgear', 'weapon']

N4 = ((1, 0), (-1, 0), (0, 1), (0, -1))
N8 = N4 + ((1, 1), (1, -1), (-1, 1), (-1, -1))


def rgb(s):
    return tuple(int(s[i:i + 2], 16) for i in (1, 3, 5))


def rgba(s):
    return rgb(s) + (int(s[7:9], 16) if len(s) == 9 else 255,)


def load_json(path, default=None):
    if not os.path.exists(path):
        return default
    with open(path) as f:
        try:
            return json.load(f)
        except json.JSONDecodeError as e:
            sys.exit(f'{path}: not valid JSON: {e}')


def numbers(s):
    return [int(float(v)) for v in re.findall(r'-?\d+(?:\.\d+)?', s)]


class Cut:
    """Where a frame lies in the sheet. Frame coordinates are those of the whole (untrimmed, upright) frame."""

    def __init__(self, v):
        self.x, self.y, self.w, self.h = numbers(v['textureRect'] if 'textureRect' in v else v['frame'])
        self.rotated = bool(v.get('textureRotated', v.get('rotated', False)))
        size = v.get('spriteSourceSize', v.get('sourceSize'))
        offset = v.get('spriteOffset', v.get('offset', '{0,0}'))
        self.size = tuple(numbers(size)) if size else (self.w, self.h)
        ox, oy = [float(n) for n in re.findall(r'-?\d+(?:\.\d+)?', offset)]
        # The offset is between the centres, y upwards.
        self.left = round((self.size[0] - self.w) / 2 + ox)
        self.top = round((self.size[1] - self.h) / 2 - oy)

    def spot(self, x, y):
        """The sheet pixel of a frame pixel, or None where the sheet has no room for it (trimmed away)."""
        x, y = x - self.left, y - self.top
        if not (0 <= x < self.w and 0 <= y < self.h):
            return None
        return (self.x + self.h - 1 - y, self.y + x) if self.rotated else (self.x + x, self.y + y)

    def take(self, sheet):
        """The whole frame as an upright image."""
        w, h = (self.h, self.w) if self.rotated else (self.w, self.h)
        img = sheet.crop((self.x, self.y, self.x + w, self.y + h))
        if self.rotated:
            img = img.transpose(Image.ROTATE_90)
        if (self.left, self.top) == (0, 0) and img.size == self.size:
            return img
        out = Image.new(sheet.mode, self.size)
        out.paste(img, (self.left, self.top))
        return out


class Character:
    def __init__(self, name):
        self.name = name
        self.dir = os.path.join(ROOT, 'character', name)
        self.out = os.path.join(self.dir, 'paperdoll')
        self.src = os.path.join(self.out, 'src')
        if not os.path.exists(os.path.join(self.dir, 'spritesheet.plist')):
            sys.exit(f'no such character: {self.dir}/spritesheet.plist is missing')
        self.sheet = Image.open(os.path.join(self.dir, 'spritesheet.png')).convert('RGBA')
        with open(os.path.join(self.dir, 'spritesheet.plist'), 'rb') as f:
            plist = plistlib.load(f)
        self.cuts = {}
        for key, v in plist['frames'].items():
            m = re.fullmatch(r'(.+)/(\d+)\.png', key)
            if not m:
                sys.exit(f'{self.dir}/spritesheet.plist: frame "{key}" is not called <animation>/<number>.png')
            anim, n = m.groups()
            anim = anim[len(name) + 1:] if anim.startswith(name + '_') else anim
            self.cuts[(anim, int(n))] = Cut(v)
        self.frames = sorted(self.cuts)
        cfg = load_json(os.path.join(self.src, 'config.json'))
        if cfg is None:
            sys.exit(f'{self.src}/config.json is missing: {name} has no paperdoll yet. Start with "init {name}"')
        self.letter, self.cls, self.color = {}, {}, {}
        for k, (ch, cls) in cfg['palette'].items():
            self.letter[rgb(k)], self.cls[rgb(k)], self.color[ch] = ch, cls, rgb(k)
        self.trusted = set(cfg.get('trusted', []))
        self.config = cfg

    def select(self, anims):
        if not anims:
            return self.frames
        want = anims.split(',')
        out = []
        for a in want:
            hit = [f for f in self.frames if f[0] == a or f'{f[0]}/{f[1]}' == a]
            if not hit:
                sys.exit(f'no such animation: {a}')
            out += hit
        return out

    def overrides(self, frame, kind='overrides'):
        cache = self.__dict__.setdefault('_' + kind, {})
        if frame[0] not in cache:
            cache[frame[0]] = load_json(os.path.join(self.src, kind, frame[0] + '.json'), {})
        data = cache[frame[0]]
        if kind == 'overrides':
            return data.get('*', []) + data.get(str(frame[1]), [])
        return {**data.get('*', {}), **data.get(str(frame[1]), {})}

    def mask_path(self, frame):
        return os.path.join(self.src, 'masks', frame[0], f'{frame[1]}.png')


class Frame:
    """Pixels of one frame as {(x, y): rgba}, without the transparent ones."""

    def __init__(self, char, key):
        self.char, self.key = char, key
        img = char.cuts[key].take(char.sheet)
        self.w, self.h = img.size
        p = img.load()
        self.px = {(x, y): p[x, y] for y in range(self.h) for x in range(self.w) if p[x, y][3]}

    def cls(self, q):
        c = self.px.get(q)
        if c is None:
            return None
        return self.char.cls.get(c[:3], 'other') if c[3] == 255 else 'fx'

    def letter(self, q):
        c = self.px.get(q)
        return ' ' if c is None else '?' if c[3] < 255 else self.char.letter.get(c[:3], '?')


def components(points, nb=N8):
    points, out = set(points), []
    while points:
        todo, comp = [points.pop()], []
        while todo:
            x, y = todo.pop()
            comp.append((x, y))
            for dx, dy in nb:
                q = (x + dx, y + dy)
                if q in points:
                    points.remove(q)
                    todo.append(q)
        out.append(comp)
    return out


# ---------------------------------------------------------------- segmentation

def patch(fr, x, y, r):
    px = fr.px
    return tuple(px.get((x + i, y + j)) for j in range(-r, r + 1) for i in range(-r, r + 1))


def heuristic(fr, exemplars):
    """First guess. Classes of the palette: outline black cape cloth trim edge hair skin blade light fx. The name of a
    region (body armor gauntlets boots weapon) is a class too: such a colour always belongs to that region."""
    conf = fr.char.config
    px, lab = fr.px, {}
    cls = {q: fr.cls(q) for q in px}
    opaque = [q for q in px if cls[q] != 'fx']
    # A frame that is mostly unknown colours is a flash or a silhouette.
    if not opaque or sum(cls[q] in ('other', 'light') for q in opaque) > conf.get('flash', 0.45) * len(opaque) \
            or ({'trim', 'cape'} & set(fr.char.cls.values())
                and not any(c in ('trim', 'cape') for c in cls.values())):
        return {q: FX for q in px}
    for q, c in cls.items():
        if c == 'fx':
            lab[q] = FX
        elif c == 'blade':
            lab[q] = WEAPON
        elif c in ('hair', 'skin'):
            lab[q] = BODY
        elif c == 'cape':
            lab[q] = CAPE
        elif c == 'trim':
            lab[q] = ARMOR
        elif c in LABELS:
            lab[q] = LABELS.index(c)
    # Lone blade-coloured pixels are not a weapon.
    for comp in components([q for q in lab if lab[q] == WEAPON]):
        if len(comp) < conf.get('weaponMin', 6):
            for q in comp:
                del lab[q]
    weapon = {q for q in lab if lab[q] == WEAPON}
    if weapon:
        for _ in range(2):
            for (x, y) in list(px):
                if (x, y) in weapon or cls[(x, y)] not in ('other', 'light', 'hair'):
                    continue
                if sum((x + dx, y + dy) in weapon for dx, dy in N8) >= 5:
                    weapon.add((x, y))
                    lab[(x, y)] = WEAPON

    solid = [q for q in opaque if q not in weapon]
    bottom = max(y for _, y in solid)
    top = min(y for _, y in solid)
    trims = sorted(y for (x, y) in lab if lab[(x, y)] == ARMOR)
    hem = trims[int(len(trims) * 0.97)] if trims else (top + bottom) // 2
    shin = bottom - fr.char.config.get('shin', 18)

    def leg(q):
        return BOOTS if q[1] >= shin else BODY

    # Cloth (coat sleeves, trousers): coat above the hem, legs below it.
    for q in solid:
        if cls[q] == 'cloth':
            lab[q] = ARMOR if q[1] < hem - 3 else leg(q)
    # Edge colour: border of the cape, or knee and foot armour.
    for comp in components([q for q in solid if cls[q] == 'edge']):
        votes = Counter()
        for x, y in comp:
            for j in range(-2, 3):
                for i in range(-2, 3):
                    c = cls.get((x + i, y + j))
                    if c in ('cape', 'cloth'):
                        votes[c] += 1
        for q in comp:
            if votes['cape'] >= votes['cloth'] and votes:
                lab[q] = CAPE
            else:
                lab[q] = leg(q) if q[1] >= hem - 3 else ARMOR

    # What a hand-checked frame says about the same little patch of pixels beats all guesses.
    if exemplars:
        for q in solid:
            best = None
            for r, need in ((3, 1), (2, 1), (1, 3)):
                v = exemplars[r].get(patch(fr, q[0], q[1], r))
                if v and len(set(patch(fr, q[0], q[1], r))) >= (3 if r > 1 else 4):
                    (l, n), total = v.most_common(1)[0], sum(v.values())
                    if n >= need and n >= 0.8 * total:
                        best = l
                        break
            if best not in (None, WEAPON, FX) or best == WEAPON and conf.get('learnWeapon'):
                lab[q] = best
        weapon |= {q for q in solid if lab.get(q) == WEAPON}

    # Everything else (the blacks) goes to the nearest known region, walking over black pixels.
    dist, todo = {}, deque()
    order = {BODY: 0, GAUNTLETS: 1, BOOTS: 2, ARMOR: 3, CAPE: 4}
    for q in sorted((q for q in solid if q in lab and q not in weapon), key=lambda q: (order.get(lab[q], 9), q[1], q[0])):
        dist[q] = 0
        todo.append(q)
    for comp_pass in (0, 1):
        while todo:
            x, y = todo.popleft()
            for dx, dy in N8 if comp_pass else N4:
                q = (x + dx, y + dy)
                if q in px and q not in lab and q not in weapon:
                    lab[q] = lab[(x, y)]
                    todo.append(q)
        todo.extend(q for q in solid if q in lab and q not in weapon)
    for q in px:
        lab.setdefault(q, FX)
    return lab


def smooth(fr, lab):
    """Gives small bits inside the cape to the cape, and removes single stray pixels of a region."""
    if not fr.char.config.get('smooth', True):
        return
    for l in (ARMOR, BOOTS, BODY):
        for comp in components([q for q in lab if lab[q] == l], N4):
            if len(comp) > 45 or any(fr.cls(q) in ('trim', 'hair', 'skin') for q in comp):
                continue
            near = Counter(lab.get((x + dx, y + dy), l) for x, y in comp for dx, dy in N4)
            del near[l]
            if near and near[CAPE] > 0.7 * sum(near.values()):
                for q in comp:
                    lab[q] = CAPE
    for _ in range(2):
        for (x, y), l in list(lab.items()):
            if l in (WEAPON, FX):
                continue
            near = [lab[(x + dx, y + dy)] for dx, dy in N8 if (x + dx, y + dy) in lab]
            if l not in near and near:
                new = Counter(n for n in near if n not in (WEAPON, FX)).most_common(1)
                if new:
                    lab[(x, y)] = new[0][0]


def in_poly(poly, x, y):
    inside = False
    for i, (x1, y1) in enumerate(poly):
        x0, y0 = poly[i - 1]
        # On the border counts as inside.
        if (min(x0, x1) <= x <= max(x0, x1) and min(y0, y1) <= y <= max(y0, y1)
                and (x1 - x0) * (y - y0) == (y1 - y0) * (x - x0)):
            return True
        if (y0 > y) != (y1 > y) and x < (x1 - x0) * (y - y0) / (y1 - y0) + x0:
            inside = not inside
    return inside


def op_area(op, fr, lab):
    if 'px' in op:
        return [tuple(q) for q in op['px']]
    if 'rows' in op:
        return [(x, int(y)) for y, s in op['rows'].items()
                for i in range(0, len(s), 2) for x in range(s[i], s[i + 1] + 1)]
    if 'rect' in op:
        x0, y0, x1, y1 = op['rect']
        return [(x, y) for y in range(y0, y1 + 1) for x in range(x0, x1 + 1)]
    if 'poly' in op:
        xs, ys = [p[0] for p in op['poly']], [p[1] for p in op['poly']]
        return [(x, y) for y in range(min(ys), max(ys) + 1) for x in range(min(xs), max(xs) + 1)
                if in_poly(op['poly'], x, y)]
    if 'bottom' in op:
        solid = [y for (_, y), l in lab.items() if l not in (WEAPON, FX)]
        return [(x, y) for x, y in lab if solid and op['bottom'][0] <= max(solid) - y <= op['bottom'][1]]
    if 'head' in op:
        head = anchors(fr, lab).get('head')
        if not head:
            return []
        x0, y0, x1, y1 = op['head']
        return [(head['top'][0] + x * head['face'], head['top'][1] + y)
                for y in range(y0, y1 + 1) for x in range(x0, x1 + 1)]
    if 'flood' in op:
        start = tuple(op['flood'])
        return next((c for c in components([q for q in lab if lab[q] == lab.get(start)], N4) if start in c), [])
    return list(fr.px)


def apply_overrides(fr, lab, resolve):
    for op in fr.char.config.get('ops', []) + fr.char.overrides(fr.key):
        if 'paint' in op:
            continue
        if 'copy' in op:
            a, n = op['copy'].rsplit('/', 1)
            other, olab = resolve((a, int(n)))
            dx, dy = op.get('dx', 0), op.get('dy', 0)
            for (x, y), l in olab.items():
                q = (x + dx, y + dy)
                if fr.px.get(q) == other.px[(x, y)]:
                    lab[q] = l
            continue
        to = LABELS.index(op['to'])
        src = [LABELS.index(l) for l in op['from']] if 'from' in op else None
        for q in op_area(op, fr, lab):
            if q in lab and (src is None or lab[q] in src) and ('colors' not in op or fr.letter(q) in op['colors']):
                lab[q] = to


def find_regions(char, frames):
    """{frame: (Frame, labels)} from the heuristics and the overrides"""
    done, exemplars = {}, None

    def resolve(key):
        if key not in done:
            fr = Frame(char, key)
            lab = heuristic(fr, None if key[0] in char.trusted else exemplars)
            smooth(fr, lab)
            apply_overrides(fr, lab, resolve)
            done[key] = (fr, lab)
        return done[key]

    for key in char.frames:
        if key[0] in char.trusted:
            resolve(key)
    table = {1: {}, 2: {}, 3: {}}
    for fr, lab in list(done.values()):
        for (x, y), l in lab.items():
            for r in table:
                table[r].setdefault(patch(fr, x, y, r), Counter())[l] += 1
    exemplars = table if done else None
    return {key: resolve(key) for key in frames}


def mask_image(fr, lab):
    img = Image.new('P', (fr.w, fr.h), 0)
    img.putpalette([v for c in LABEL_RGB for v in c])
    p = img.load()
    for q, l in lab.items():
        p[q] = l
    return img


def segment(char, frames):
    for key, (fr, lab) in find_regions(char, frames).items():
        img = mask_image(fr, lab)
        path = char.mask_path(key)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        img.save(path, transparency=0)
    print(f'{char.name}: {len(frames)} masks')


def load_mask(fr):
    p = Image.open(fr.char.mask_path(fr.key)).load()
    return {q: p[q] for q in fr.px}


# ---------------------------------------------------------------- anchors

def find_anchors(fr, lab):
    """weapon: hilt (where the hand ends and the guard sits), tip, over: regions that hide the weapon
    (a list of labels, or "all" when it is behind the whole body: then it is drawn on the _back layer).
    Only by hand: "from": n hides the first n pixels from the hilt, "scale": length factor, "edge": -1 turns an axe
    (1 keeps it; without the key the tool turns an axe whose edge the body would hide).
    head: top (the pixel above the middle of the skull, along the axis of the head), face (1 looks right, -1 left),
    view (front; away = turned from us, only the edge of the face is seen).
    Only by hand: "view": "back" (no face), "tilt": degrees, positive = nods forward, -90 = lies on the back,
    "over": regions in front of the hat (default ["gauntlets"]), "floor": no pixels below this row, "hidden": true.
    torso: only by hand, for armor with "plates": neck (top middle of the visible chest), waist (middle of the belt),
    near, far (top middle of the shoulder on the back side and on the front side of the body; only where it is seen),
    half (half of the width of the chest, 5). Or "like": "<anim>/<n>", "dx", "dy" for the same pose elsewhere.
    "plain": true gives the armor one dark tone there (an elbow behind the head, for example).
    Without neck and waist all of the coat is calm cloth: right for small visible bits.
    cape: for capes that are drawings, see draw_cape.
    tint: "#rrggbb": every item has only this colour in the frame, for a white flash or a silhouette.
    null instead of any of these takes the detected one away: no weapon or no hat in this frame."""
    out = {}
    wp = [q for q in lab if lab[q] == WEAPON]
    if wp:
        cx, cy = sum(x for x, _ in wp) / len(wp), sum(y for _, y in wp) / len(wp)
        sxx = sum((x - cx) ** 2 for x, _ in wp)
        syy = sum((y - cy) ** 2 for _, y in wp)
        sxy = sum((x - cx) * (y - cy) for x, y in wp)
        a = 0.5 * math.atan2(2 * sxy, sxx - syy)
        ux, uy = math.cos(a), math.sin(a)
        ts = [(x - cx) * ux + (y - cy) * uy for x, y in wp]
        ends = [(cx + ux * t, cy + uy * t) for t in (min(ts), max(ts))]
        arm = [q for q in lab if lab[q] not in (WEAPON, FX)] or wp
        mid = (sum(x for x, _ in arm) / len(arm), sum(y for _, y in arm) / len(arm))
        ends.sort(key=lambda e: math.dist(e, mid))
        # The guard is the widest place: pull the hilt there if it is near that end.
        out['weapon'] = {'hilt': [round(v) for v in ends[0]], 'tip': [round(v) for v in ends[1]],
                         'over': ['gauntlets']}
    hair = [q for q in lab if lab[q] == BODY and fr.cls(q) in ('hair', 'skin')]
    skin = [q for q in hair if fr.cls(q) == 'skin']
    if hair:
        big = max(components(hair), key=len)
        light = [q for q in big if fr.cls(q) == 'hair'] or big
        if skin:
            sx, sy = sum(x for x, _ in skin) / len(skin), sum(y for _, y in skin) / len(skin)
            light = [q for q in light if abs(q[0] - sx) < 9 and sy - 12 < q[1] < sy + 2] or light
        else:
            sx = None
        ty = min(y for _, y in light)
        row = [x for x, y in light if y <= ty + 1]
        head = {'top': [round(sum(row) / len(row)), ty - 1],
                'face': -1 if sx is not None and sx < sum(x for x, _ in light) / len(light) else 1}
        out['head'] = head
        skull, full = fr.char.config.get('skull', 7), fr.char.config.get('face', 13)
        gap = min((y for _, y in skin), default=0) - head['top'][1]
        if len(skin) >= full and gap >= skull:
            # A whole upright face: measure from it, because locks that blow about would move a hat.
            back = 0.9 if len(skin) > full + 2 else 1.9 if len(skin) > full else 2.5
            head['top'] = [round(sx - back * head['face']), head['top'][1] + gap - skull]
        elif 2 <= len(skin) < full / 2 and gap <= skull:
            head['view'] = 'away'
    return out


POINTS = ('top', 'neck', 'waist', 'near', 'far', 'at', 'hilt', 'tip')


def find_templates(fr):
    """Anchors by looking for a piece of a hand-checked frame, which is exact where a frame shows the same drawing of the
    head or the chest again. In config.json:
      "templates": [{"frame": "idle/0", "rect": [x0, y0, x1, y1], "min": 0.85,
                     "head": {"top": [x, y], "face": 1}, "torso": {...}, "cape": {...}, "weapon": {...}}, ...]
    The rect is searched in every frame; where at least "min" of its pixels are the same, the anchors are taken over and
    moved along. For every kind of anchor the best template wins. "anims": ["running"] limits it to these."""
    if hasattr(fr, 'templates'):
        return fr.templates
    best = {}
    for t in fr.char.config.get('templates', []):
        if 'anims' in t and fr.key[0] not in t['anims']:
            continue
        name = t['frame']
        cache = fr.char.__dict__.setdefault('_templates', {})
        if name not in cache:
            a, n = name.rsplit('/', 1)
            cache[name] = Frame(fr.char, (a, int(n))).px
        x0, y0, x1, y1 = t['rect']
        piece = {q: c for q, c in cache[name].items() if x0 <= q[0] <= x1 and y0 <= q[1] <= y1}
        if not piece:
            sys.exit(f'{fr.char.src}/config.json: the rect of the template {name} is empty')
        count = Counter(piece.values())
        places, where = Counter(), {}
        for q, c in fr.px.items():
            where.setdefault(c, []).append(q)
        # Only the places where some of the rare colours fit are worth a look.
        for q in sorted(piece, key=lambda q: (count[piece[q]], q))[:12]:
            places.update({(x - q[0], y - q[1]) for x, y in where.get(piece[q], [])})
        score, shift = 0, None
        for dx, dy in sorted(places):
            same = sum(fr.px.get((x + dx, y + dy)) == c for (x, y), c in piece.items()) / len(piece)
            if same > score:
                score, shift = same, (dx, dy)
        if shift is None or score < t.get('min', 0.85):
            continue
        for kind in ('weapon', 'head', 'torso', 'cape'):
            if kind in t and score > best.get(kind, (0,))[0]:
                best[kind] = score, {k: [v[0] + shift[0], v[1] + shift[1]] if k in POINTS else v
                                     for k, v in t[kind].items()}
    fr.templates = {k: v for k, (_, v) in best.items()}
    return fr.templates


def same_torso(char, v):
    """The places of another frame's torso, moved by dx, dy; keys next to "like" replace those."""
    a, n = v['like'].rsplit('/', 1)
    other = char.overrides((a, int(n)), 'anchors').get('torso') or {}
    if 'like' in other:
        other = same_torso(char, other)
    dx, dy = v.get('dx', 0), v.get('dy', 0)
    out = {k: [p[0] + dx, p[1] + dy] if isinstance(p, list) else p for k, p in other.items()}
    out.update((k, p) for k, p in v.items() if k not in ('like', 'dx', 'dy'))
    return out


def lay_anchors(char, out, own):
    """Lays the anchors of a frame that are set by hand (own) over out, key by key; null takes one away."""
    for k, v in own.items():
        if k == 'glow':
            continue
        if k == 'torso' and v and 'like' in v:
            v = same_torso(char, v)
        if v is None:
            out.pop(k, None)
        elif k == 'tint':
            out[k] = v
        else:
            out[k] = {**out.get(k, {}), **v}
    return out


def anchors(fr, lab):
    out = find_anchors(fr, lab)
    for k, v in find_templates(fr).items():
        out[k] = {**out.get(k, {}), **v}
    return lay_anchors(fr.char, out, fr.char.overrides(fr.key, 'anchors'))


# ---------------------------------------------------------------- glowing frames

class Glow:
    """A frame that shows another frame (the shape) with a glow around it, faded to white, as a white silhouette or as
    an empty outline. Its gear is drawn as in the shape, in the same tone, and the glow goes around what is really worn.
    Next to "glow" the frame may have weapon, head, torso, cape and tint of its own: they are laid over those of the shape.
    In the anchors of the frame: "glow": {"shape": number of a frame of the same animation, or "<anim>/<n>"; it gives the
      masks and anchors. "own" = the frame itself without its fx pixels, for a frame that has a glow of its own and no
      copy without it: label the glow as fx. Such a frame can be the shape of other frames too,
      "rings": ["#rrggbbaa", ...]     colours of the 1 px rings around the shape, from the inside to the outside
      "weapon": [x0, y0, x1, y1]      the part of the glow that changes with the weapon; the headgear has the rest
      "to": "#rrggbb"                 the colour of the silhouette, white if it is left out
      "fade": 0..1                    how far the colours go to white; 1 = a silhouette
      "hollow": true                  only the rings are painted,
      "strict": true                  drops painted glow pixels far from the new gear (a leftover of the old weapon),
                                      and keeps glow that is painted on the edge of the weapon when that is "baked"}
    Layers can only add pixels. So the painted glow is not in base.png but in the default weapon and headgear (back
    layers), and every weapon and headgear item brings its own."""

    def __init__(self, fr, conf, lab, ulab):
        self.px, self.lab, self.ulab, self.shape = fr.px, lab, ulab, conf['shape']
        self.colors = [rgba(c) for c in conf['rings']]
        self.zone, self.fade, self.hollow = conf['weapon'], conf.get('fade', 0), conf.get('hollow', False)
        self.to, self.strict = rgb(conf.get('to', '#ffffff')), conf.get('strict', False)
        self.plain = self.hollow or self.fade >= 1
        self.painted = self.rings(set(lab))

    def rings(self, shape):
        out, done = {}, set(shape)
        for c in self.colors:
            ring = {(x + dx, y + dy) for x, y in done for dx, dy in N4} - done
            out.update(dict.fromkeys(ring, c))
            done |= ring
        return out

    def mine(self, slot, q):
        x0, y0, x1, y1 = self.zone
        return (slot == 'weapon') == (x0 <= q[0] <= x1 and y0 <= q[1] <= y1)

    def tone(self, pts):
        if self.hollow:
            return {}
        return {q: tuple(int(v + (w - v) * self.fade) for v, w in zip(c, self.to)) + (c[3],) for q, c in pts.items()}

    def original(self, pts):
        """Body and default clothes: as painted, and in the same tone where the baked weapon was in front."""
        out = self.tone(pts)
        out.update((q, self.px[q]) for q in pts if q in self.px and self.lab.get(q) != WEAPON)
        return out

    def default(self, slot):
        return {q: c for q, c in self.px.items() if q not in self.lab and self.mine(slot, q)}

    def around(self, slot, pts):
        """The glow that comes with an item whose visible pixels are pts."""
        solid = (set(self.ulab) if slot == 'weapon' else set(self.lab)) | set(pts)
        new, out = self.rings(solid), {}
        n = len(self.colors)
        close = {(x + i, y + j) for x, y in solid for i in range(-n, n + 1) for j in range(-n, n + 1)}
        for q in (set(new) | set(self.px) | set(self.lab)) - solid:
            if self.mine(slot, q):
                same = q not in self.lab and new.get(q) == self.painted.get(q)
                c = self.px.get(q) if same else new.get(q)
                # A painted bit of glow that the rings don't explain belongs to the old weapon if nothing is near it now.
                if same and self.strict and q not in new and q not in close:
                    c = None
            else:
                # The other piece has the painted glow here.
                free = q not in self.px or q in self.lab and not self.hollow
                c = new.get(q) if free and q not in self.painted else None
            if c:
                out[q] = c
        return out


# ---------------------------------------------------------------- taking pieces off

def unarmed(fr, lab, anch):
    """The frame without its weapon: (pixels, labels). Covered places are filled from both sides of the blade."""
    px = {q: c for q, c in fr.px.items() if lab[q] != WEAPON}
    ulab = {q: l for q, l in lab.items() if l != WEAPON}
    wp = [q for q in lab if lab[q] == WEAPON]
    if wp:
        w = anch.get('weapon')
        dirs = [(1, 0), (0, 1)]
        if w:
            dx, dy = w['tip'][0] - w['hilt'][0], w['tip'][1] - w['hilt'][1]
            dirs = [(1, 0)] if abs(dy) >= abs(dx) else [(0, 1)]
        fill = {}
        for x, y in wp:
            best = None
            for dx, dy in dirs:
                hits = []
                for s in (1, -1):
                    for n in range(1, 9):
                        q = (x + s * n * dx, y + s * n * dy)
                        if lab.get(q) != WEAPON:
                            # Skip the outline next to the blade, it belongs to the blade's side.
                            hits.append((n, q) if q in px and lab[q] != FX else None)
                            break
                    else:
                        hits.append(None)
                if all(hits):
                    hit = min(hits)
                    if best is None or hit < best:
                        best = hit
            if best:
                fill[(x, y)] = (px[best[1]], lab[best[1]])
        for q, (c, l) in fill.items():
            px[q], ulab[q] = c, l
    for op in fr.char.overrides(fr.key):
        if 'paint' in op:
            for q in op_area(op, fr, lab):
                if lab.get(q) != WEAPON:
                    continue
                if op['paint'] == 'fx':
                    near = min((math.dist(q, p), p) for p in lab if lab[p] == FX) if FX in lab.values() else None
                    if near:
                        px[q], ulab[q] = fr.px[near[1]], FX
                elif op['paint']:
                    px[q], ulab[q] = rgba(op['paint']), LABELS.index(op['to'])
                else:
                    px.pop(q, None)
                    ulab.pop(q, None)
    return px, ulab


def naked(fr, px, lab):
    """The body below the clothes: no cape, and plain dark underclothes in the shape of the coat, gloves and boots."""
    black = rgb(fr.char.config.get('outline', '#000000')) + (255,)
    ramp = [rgb(c) for c in fr.char.config.get('underclothes', ['#101014', '#1c1c22', '#2a2a32'])]
    out = {q: c for q, c in px.items() if lab[q] in (BODY, FX)}
    for q, c in px.items():
        if lab[q] in (ARMOR, GAUNTLETS, BOOTS):
            lum = luminance(c)
            i = 0 if lum < 30 else 1 if lum < 90 else 2
            out[q] = (ramp[min(i, len(ramp) - 1)] if lum >= 4 else black[:3]) + (255,)
    # Where the cape was, the underclothes need an outline. (The body itself must stay as painted: nothing covers it.)
    for (x, y), l in lab.items():
        if l in (ARMOR, GAUNTLETS, BOOTS) and any(lab.get((x + dx, y + dy)) == CAPE for dx, dy in N4):
            out[(x, y)] = black
    return out


def luminance(c):
    return 0.3 * c[0] + 0.59 * c[1] + 0.11 * c[2]


# ---------------------------------------------------------------- items

def color_map(char, recipe):
    out = {}
    for key, c in recipe.get('map', {}).items():
        for old in [rgb(key)] if re.fullmatch('#[0-9a-fA-F]{6}', key) else [char.color.get(ch) for ch in key]:
            out[old] = rgb(c)
    return out


def quantile(values, part):
    values = sorted(values)
    return values[min(len(values) - 1, int(len(values) * part))]


def repaint_torso(px, pts, edge, conf, head):
    """Plain new shading for a coat instead of the painted folds and laces, which are too busy for plate or leather.
    The torso runs from the head to the middle of the coat; its stripes follow this line in every pose. conf:
      "tones": [lit side, highlight, middle, far side]
      "belt": [colour, its far side]         (optional) "beltHeight": 2 px, "beltAt": 0.62 = its place in the coat
      "shoulders": [upper, lower colour]     (optional) a cap on both shoulders, "shoulderFrom": 3 px from the middle
    pts: the pixels of the coat, edge: those of them that are the black outline."""
    inner = [q for q in pts if q not in edge]
    if len(inner) < 8:
        return dict.fromkeys(inner, rgb(conf['tones'][2]))
    mx, my = quantile([x for x, _ in inner], 0.5), quantile([y for _, y in inner], 0.5)
    hx, hy = head['top'] if head else (mx, my - 20)
    d = math.hypot(mx - hx, my - hy) or 1
    ux, uy, face = (mx - hx) / d, (my - hy) / d, head.get('face', 1) if head else 1
    along = {(x, y): (x - mx) * ux + (y - my) * uy for x, y in inner}
    side = {(x, y): ((x - mx) * uy - (y - my) * ux) * face for x, y in inner}
    trunk = [along[q] for q in inner if abs(side[q]) <= 5] or list(along.values())
    belt, neck = quantile(trunk, conf.get('beltAt', 0.62)), quantile(along.values(), 0.06)
    tones = [rgb(c) for c in conf['tones']]
    out = {}
    for q in inner:
        t, s = along[q], side[q]
        out[q] = tones[0 if s < -2 else 1 if s < -0.7 else 2 if s < 2.5 else 3]
        # (Not on a raised sleeve next to the head.)
        if 'belt' in conf and t + d >= 12 and belt <= t < belt + conf.get('beltHeight', 2) and abs(s) <= 7:
            out[q] = rgb(conf['belt'][s >= 2.5])
        if 'shoulders' in conf and abs(s) >= conf.get('shoulderFrom', 3) and neck <= t < neck + 4:
            out[q] = rgb(conf['shoulders'][t >= neck + 2])
    return out


def paint_plates(fr, px, pts, edge, conf, torso, face, mapping=None):
    """Armor as small drawings that are laid on the coat and cut to its shape, at places that are set by hand for every
    pose (see "torso" in find_anchors), so it has real forms and does not flicker. conf:
      "colors": {"A": "#rrggbb", ...}
      "chest": [rows]      from the neck to the waist, 11 wide, drawn looking right. It is stretched to the length of the
                           torso, squeezed to its width and leans with it. The last row is the belt
      "shoulder": [rows]   a cap, drawn for the shoulder that is further back in the picture, centred on "near" / "far";
      "shoulderFar": [rows]  (optional) the one for the "far" shoulder
      "sleeve", "skirt": [fill, fold, trim]   colour letters for the rest above and below the belt: they go by what is
                           painted there (black, lighter cloth, coloured trim), so the painted folds stay
      "scrap": "C"         colour of cut-off bits that are smaller than "scrapBelow" (12) pixels
      "touch": [op, ...]   (optional) last corrections by hand for single frames, see touch_up
      "keep": true         (optional) the rest is the painted coat in the colours of "map" instead of sleeve, skirt and
                           scrap; "." in the drawings lets it show through"""
    keep = conf.get('keep')
    colors = {k: rgb(v) for k, v in conf['colors'].items()}
    inner = {q for q in pts if q not in edge}
    sleeve, skirt = conf.get('sleeve'), conf.get('skirt')
    tone = {q: 2 if fr.char.cls.get(px[q][:3]) == 'trim' else 0 if luminance(px[q]) < fr.char.config.get('dark', 20) else 1
            for q in inner}
    # Folds of one or two pixels are only noise in a plain colour.
    for t in (1, 2):
        for comp in components([q for q in tone if tone[q] == t]):
            if len(comp) < 3:
                tone.update(dict.fromkeys(comp, 0))

    def cloth(q, tones):
        return mapping.get(px[q][:3], px[q][:3]) if keep else tones[tone[q]]

    neck, waist = torso.get('neck'), torso.get('waist')
    out = {}
    if neck and waist:
        rows, half = conf['chest'], torso.get('half', fr.char.config.get('torsoHalf', 5))
        nx, ny = neck
        dx, dy = waist[0] - nx, waist[1] - ny
        steep = abs(dy) >= abs(dx)
        n = max(abs(dy if steep else dx), 1)
        sign = (1 if dy > 0 else -1) if steep else (-1 if dx > 0 else 1)
        mid = len(rows[0]) // 2
        for x, y in inner:
            i = ((y - ny) if steep else (x - nx)) * (1 if (dy if steep else dx) > 0 else -1)
            t = i / n
            off = x - math.floor(nx + dx * t + 0.5) if steep else y - math.floor(ny + dy * t + 0.5)
            off *= sign * face
            if abs(off) > half and i <= n:
                out[(x, y)] = cloth((x, y), sleeve)
            elif i > n:
                out[(x, y)] = cloth((x, y), skirt)
            elif i < 0:
                out[(x, y)] = cloth((x, y), sleeve) if keep else conf['scrap']
            else:
                r = len(rows) - 1 if i == n else min(max(i, 0) * (len(rows) - 1) // n, len(rows) - 2)
                ch = rows[r][min(max(mid + math.floor(off * mid / half + 0.5), 0), 2 * mid)]
                out[(x, y)] = cloth((x, y), sleeve) if ch == '.' else ch
    else:
        out = {q: cloth(q, sleeve) for q in inner}
    for comp in components(inner, N4) if not keep else []:
        if torso.get('plain') or len(comp) < conf.get('scrapBelow', 12):
            out.update(dict.fromkeys(comp, conf['scrap']))
    caps = {'near': [], 'far': []}
    for name in caps:
        if name in torso:
            cap = conf.get('shoulderFar', conf['shoulder']) if name == 'far' else conf['shoulder']
            x0, y0 = torso[name][0] - len(cap[0]) // 2 * face, torso[name][1]
            for j, row in enumerate(cap):
                for i, ch in enumerate(row):
                    q = (x0 + i * face, y0 + j)
                    if ch in colors and q in inner:
                        out[q] = ch
                        caps[name].append(q)
    for op in conf.get('touch', []):
        if fr.key in touch_frames(op):
            touch_up(fr, out, op, caps)
    return {q: colors[ch] if isinstance(ch, str) else ch for q, ch in out.items()}


def touch_frames(op):
    """"frames": ["running/0", "crouching/1-2"] as a set of keys"""
    out = set()
    for name in op['frames']:
        a, n = name.rsplit('/', 1)
        first, _, last = n.partition('-')
        out.update((a, i) for i in range(int(first), int(last or first) + 1))
    return out


def touch_up(fr, out, op, caps):
    """Corrects the colour letters of the plates (out) in the frames of one op. It never adds pixels to the armor and
    never changes its black outline. {"frames": ["running/0", "crouching/1-2"], and one of
      "at": [x, y], "rows": ["LA.", ...]   a small drawing with its top left corner there, "." = leave it
      "to": "D" or {"C": "D", "B": "C"}    new colours in an area as in the overrides ("rect", "poly", "px"; without an
                                           area the whole frame); "rim": true = only the pixels next to the background;
                                           "cap": "near" or "far" = only that shoulder}"""
    if 'at' in op:
        x0, y0 = op['at']
        new = {(x0 + i, y0 + j): ch for j, row in enumerate(op['rows']) for i, ch in enumerate(row) if ch != '.'}
    else:
        area = caps[op['cap']] if 'cap' in op else op_area(op, fr, out)
        if op.get('rim'):
            area = [(x, y) for x, y in area if any((x + dx, y + dy) not in fr.px for dx, dy in N4)]
        to = op['to']
        new = {q: to.get(out[q], out[q]) if isinstance(to, dict) else to for q in area if q in out}
    out.update((q, ch) for q, ch in new.items() if q in out)


def recolor(fr, px, lab, label, recipe, head=None, torso=None):
    """Ramp recolour. recipe:
      "map": {"<letters of the palette>" or "#rrggbb": "#rrggbb", ...}   direct replacements
      "fill": "#rrggbb"      the black inside of the piece; its outline stays black
      "shade": "#rrggbb"     (optional) black inside that touches the outline on the lower/back side
      "light": "#rrggbb"     (optional) black inside that touches the outline on the upper/front side
      "outline": "#rrggbb"   (optional) colour of the outline, default: as painted
      "specks": {"colors": "gy", "below": 4, "to": "#rrggbb"}   (optional) small loose spots of these
                             palette letters, fewer pixels than that, get another colour; "loose": 16 in it does the
                             same for every colour of a piece of the region that is cut off and smaller than that
      "plates": {...}        (optional, armor) small drawings on the coat, see paint_plates. "outline" still counts, the
                             rest does not
      "torso": {...}         (optional, armor) the same but simpler: new shading in stripes, see repaint_torso
    A dark pixel is outline when it touches the background or another region."""
    mapping = color_map(fr.char, recipe)
    dark = {q for q, l in lab.items() if l == label and luminance(px[q]) < fr.char.config.get('dark', 20)}
    edge = {(x, y) for (x, y) in dark if any(lab.get((x + dx, y + dy)) != label for dx, dy in N4)}
    out, specks = {}, set()
    if 'specks' in recipe:
        k = recipe['specks']
        bright = [q for q, l in lab.items() if l == label and fr.char.letter.get(px[q][:3]) in set(k['colors'])]
        specks = {q for comp in components(bright) if len(comp) < k['below'] for q in comp}
        specks |= {q for comp in components([q for q, l in lab.items() if l == label], N4)
                   if len(comp) < k.get('loose', 0) for q in comp}
    if 'torso' in recipe or 'plates' in recipe:
        pts = [q for q, l in lab.items() if l == label]
        # One black line to the next piece is enough: none here where that piece is black at the border itself.
        edge = {(x, y) for (x, y) in edge if any(
            lab.get(n) != label and (n not in px or luminance(px[n]) >= fr.char.config.get('dark', 20))
            for n in ((x + dx, y + dy) for dx, dy in N4))}
        out = {q: rgb(recipe['outline']) if 'outline' in recipe else px[q][:3] for q in edge}
        face = head.get('face', 1) if head else 1
        if head and 'armor' in head.get('over', []):
            # This shoulder covers a part of the head, and of a helm: the line between them belongs to the armor.
            edge |= {(x, y) for x, y in pts if any(lab.get((x + dx, y + dy)) == BODY and y + dy <= y
                                                   and y < head['top'][1] + fr.char.config.get('headHeight', 14) for dx, dy in N4)}
            out.update(dict.fromkeys(edge, rgb(recipe.get('outline', '#000000'))))
        if 'plates' in recipe:
            out.update(paint_plates(fr, px, pts, edge, recipe['plates'], torso or {}, face, mapping))
        else:
            out.update(repaint_torso(px, pts, edge, recipe['torso'], head))
        return {q: c + (px[q][3],) for q, c in out.items()}
    for q, l in lab.items():
        if l != label:
            continue
        x, y = q
        c = px[q]
        if q in dark:
            if q in edge:
                new = rgb(recipe['outline']) if 'outline' in recipe else c[:3]
            elif 'shade' in recipe and ((x, y + 1) in edge or (x - 1, y) in edge):
                new = rgb(recipe['shade'])
            elif 'light' in recipe and ((x, y - 1) in edge or (x + 1, y) in edge):
                new = rgb(recipe['light'])
            else:
                new = rgb(recipe['fill']) if 'fill' in recipe else c[:3]
        else:
            new = rgb(recipe['specks']['to']) if q in specks else mapping.get(c[:3], c[:3])
        out[q] = new + (c[3],)
    return out


def steps(p, q):
    """Pixels of a clean line from p to q: one per column (or row) of the longer side. Yields (major, x, y)."""
    dx, dy = q[0] - p[0], q[1] - p[1]
    n = max(round(max(abs(dx), abs(dy))), 1)
    return [(i, math.floor(p[0] + dx * i / n + 0.5), math.floor(p[1] + dy * i / n + 0.5)) for i in range(n + 1)]


def draw_weapon(anch, recipe, full):
    """Draws the weapon along hilt -> tip. Lengths are pixels of a weapon seen from the side; they shrink with the
    baked weapon when that is foreshortened (full = its length from the side). recipe:
      "length", "grip": length beyond the guard and below it, "bands": colours across the blade or shaft, upper side
      first, "point": length of the tapered tip, "outline", "guard": {"half", "color", "light"},
      "gripColors", "outline": "none" is possible too, "head": {"at", "offset", "rows": [...], "colors": {...}}  sprite-like axe head: a row per pixel
      along the shaft (towards the tip), characters going outwards from the shaft. "small": {"below": 0.6, "at",
      "offset", "rows"} in it is the head for frames where the weapon is foreshortened below that scale."""
    hx, hy = anch['hilt']
    tx, ty = anch['tip']
    d = math.hypot(tx - hx, ty - hy) or 1
    ux, uy = (tx - hx) / d, (ty - hy) / d
    scale = anch.get('scale') or min(1.0, max(0.35, d / full))
    length = recipe['length'] * scale
    steep = abs(uy) > abs(ux)
    out = {}
    minor = (1, 0) if steep else (0, 1)
    bands = [rgb(c) for c in recipe['bands']]
    # Diagonal lines look thinner when they are stacked along one axis.
    if max(abs(ux), abs(uy)) < 0.85 and recipe.get('thicken', True):
        bands.insert(len(bands) // 2, bands[len(bands) // 2])
    lo = -(len(bands) // 2)
    end = (hx + ux * length, hy + uy * length)
    line = steps((hx, hy), end)
    point = recipe.get('point', 0) * scale
    for i, x, y in line:
        left = len(line) - 1 - i
        for k, c in enumerate(bands):
            o = lo + k
            if point and left < point and abs(o) > left * (len(bands) / 2) / point:
                continue
            out[(x + minor[0] * o, y + minor[1] * o)] = c
    if recipe.get('grip'):
        g = [rgb(c) for c in recipe.get('gripColors', recipe['bands'])]
        for i, x, y in steps((hx, hy), (hx - ux * recipe['grip'], hy - uy * recipe['grip'])):
            for k, c in enumerate(g):
                o = -(len(g) // 2) + k
                out.setdefault((x + minor[0] * o, y + minor[1] * o), c)
    if 'guard' in recipe:
        g = recipe['guard']
        half = g['half']
        a, b = (hx - uy * half, hy + ux * half), (hx + uy * half, hy - ux * half)
        pts = steps(a, b)
        for i, x, y in pts:
            out[(x, y)] = rgb(g['light'] if 0 < i < len(pts) - 1 else g['color'])
            if g.get('thick'):
                out[(x + round(ux), y + round(uy))] = rgb(g['color'])
    if 'head' in recipe:
        h = recipe['head']
        if scale < h.get('small', {}).get('below', 0):
            h = {**h, **h['small']}
        colors = {k: rgb(v) for k, v in h['colors'].items()}
        side = anch.get('edge', 1)
        vx, vy = -uy * side, ux * side
        rows, at = h['rows'], h['at'] * scale
        cols = max(len(r) for r in rows)
        reach = len(rows) + cols + 4
        ox, oy = hx + ux * at, hy + uy * at
        for y in range(int(oy) - reach, int(oy) + reach + 1):
            for x in range(int(ox) - reach, int(ox) + reach + 1):
                t = (x - ox) * ux + (y - oy) * uy
                s = (x - ox) * vx + (y - oy) * vy - h.get('offset', 0)
                r, c = math.floor(t + 0.5), math.floor(s + 0.5)
                if 0 <= r < len(rows) and 0 <= c < len(rows[r]) and rows[r][c] in colors:
                    out[(x, y)] = colors[rows[r][c]]
    if recipe['outline'] == 'none':
        return {q: c + (255,) for q, c in out.items()}
    line = rgb(recipe['outline'])
    for x, y in list(out):
        for dx, dy in N4:
            out.setdefault((x + dx, y + dy), line)
    return {q: c + (255,) for q, c in out.items()}


def place_weapon(fr, w, recipe, full, ulab, baked):
    """draw_weapon, cut where the body hides it. Returns (pixels, on the back layer?)."""
    hx, hy = w['hilt']
    d = math.dist(w['hilt'], w['tip']) or 1
    ux, uy = (w['tip'][0] - hx) / d, (w['tip'][1] - hy) / d
    over = w.get('over', [])
    hide = set(range(len(LABELS))) if over == 'all' else {LABELS.index(l) for l in over}

    def draw(anch):
        pts = draw_weapon(anch, recipe, full)
        if 'from' in w:
            pts = {q: c for q, c in pts.items() if (q[0] - hx) * ux + (q[1] - hy) * uy >= w['from']}
        return {q: c for q, c in pts.items() if ulab.get(q, NONE) == NONE or ulab[q] not in hide}

    w = dict(w)
    w.setdefault('scale', min(1.0, max(0.35, d / full)))
    pts = draw(w)
    # The hilt is out of sight behind the body and so is most of a short weapon: push it out along its line, up to
    # where the tip of the baked weapon is. Nobody sees the hilt move, but without this the weapon would vanish.
    if over == 'all' and 'from' in w:
        room, want = d - recipe['length'] * w['scale'], 0.8 * sum(q not in ulab for q in baked)
        if 'head' in recipe:
            want = max(want, 1.4 * sum(ch in recipe['head']['colors'] for r in recipe['head']['rows'] for ch in r))
        push = 0
        while len(pts) < want and push + 1 <= room:
            push += 1
            pts = draw({**w, 'hilt': [hx + ux * push, hy + uy * push],
                        'tip': [w['tip'][0] + ux * push, w['tip'][1] + uy * push]})
    # An axe edge that would be hidden by the body is turned to the other side, unless the anchors say which side.
    if over == 'all' and 'head' in recipe and 'edge' not in w:
        other = draw({**w, 'edge': -1})
        if len(other) > 1.3 * len(pts):
            pts = other
    return pts, over == 'all'


def turned(sprite):
    """A quarter turn clockwise."""
    rows, (ax, ay) = sprite
    width = max(len(r) for r in rows)
    rows = [r.ljust(width) for r in rows]
    return [''.join(rows[len(rows) - 1 - x][y] for x in range(len(rows))) for y in range(width)], \
        [len(rows) - 1 - ay, ax]


def leaned(sprite, per):
    """A small clean tilt: every `per` columns go one pixel further down (up when per < 0), lines stay whole."""
    rows, (ax, ay) = sprite
    width = max(len(r) for r in rows)
    drop = [(x - ax + abs(per) // 2) // abs(per) * (1 if per > 0 else -1) for x in range(width)]
    lo = min(drop)
    out = [[' '] * width for _ in range(len(rows) + max(drop) - lo)]
    for y, row in enumerate(rows):
        for x, ch in enumerate(row):
            out[y + drop[x] - lo][x] = ch
    return [''.join(r) for r in out], [ax, ay - lo]


def pick_view(recipe, view, tilt):
    """The drawing (rows, at) for this view of the head that is closest to the tilt. Quarter turns are exact, what is
    left of the tilt is a lean of about 15 or 27 degrees."""
    drawn = {('front', 0): recipe}
    for name, r in recipe.get('views', {}).items():
        v, _, t = name.partition('@')
        drawn[(v, int(t or 0))] = r
    for v in {'front': ['front'], 'away': ['away', 'front'], 'back': ['back', 'away', 'front']}[view]:
        found = []
        for dv, t in drawn:
            for q in range(4 if dv == v else 0):
                rest = (tilt - t - 90 * q + 180) % 360 - 180
                found.append((abs(rest), t != 0, rest, q, t))
        if found:
            break
    _, _, rest, q, t = min(found)
    sprite = drawn[(v, t)]['rows'], drawn[(v, t)]['at']
    if abs(rest) >= 8:
        sprite = leaned(sprite, (4 if abs(rest) < 24 else 2) * (1 if rest > 0 else -1))
    for _ in range(q):
        sprite = turned(sprite)
    return sprite


def draw_headgear(anch, recipe, key):
    """recipe: "rows" (text, drawn looking right), "colors", "at": [x, y] = the place in rows on the top of the skull
    (it may be outside of the drawing). "views": {"<view>[@<tilt>]": {"rows", "at"}} are more drawings with the same
    colors: view front (the default), away (the face is turned away, only its edge is seen) or back; tilt in degrees,
    positive = nods forward. Every tilt is made from what there is (see pick_view); draw "@20" and the like only
    when that is not good enough.
    "poses": [{"frames": ["idle/0-7"], "rows", "at"}, ...] are drawings for single frames, used as they are."""
    out = {}
    pose = next((p for p in recipe.get('poses', []) if key in touch_frames(p)), None)
    rows, (ax, ay) = (pose['rows'], pose['at']) if pose else \
        pick_view(recipe, anch.get('view', 'front'), anch.get('tilt', 0))
    for j, row in enumerate(rows):
        for i, ch in enumerate(row):
            if ch in recipe['colors']:
                q = (anch['top'][0] + (i - ax) * anch['face'], anch['top'][1] + j - ay)
                out[q] = rgb(recipe['colors'][ch]) + (255,)
    return out


def draw_cape(anch, recipe, layer):
    """A cape as small hand-made drawings, for characters that have none (or want more than a recolour of their own).
    recipe: "colors": {...}, "back": {"<pose>": {"at": [x, y], "rows": [...]}, ...} is drawn behind the body, and
    "front": {"<pose>": ...} (optional; collar, clasp, the cape of a figure seen from behind) in front of it. The drawings
    look right. "at" = the place in rows that lies on the anchor. A pose that only one of the two has is fine. The names
    of the poses are free. Made for wind and steps: several poses that differ in the lower half, one per frame or two.
    anchors, "cape": {"at": [x, y]    the shoulder or nape where the cape hangs; needed
                      "pose": "hang"  default "hang"
                      "face": 1       default as the head
                      "lean": 0.2     every row below "at" goes this many px further to the back (rows above: front)
                      "tilt": 0       degrees like the head, for lying and falling figures
                      "floor": 54     no pixels below this row
                      "over": [...]   regions in front of the "front" drawing (default ["gauntlets"])
                      "drop": {area}  this part of the character's own piece is not drawn with a cape of this kind
                      "hidden": true}
    The recolouring keys count for the character's own piece; "own": false leaves that away."""
    pose = anch.get('pose', 'hang')
    poses = recipe.get(layer, {})
    if pose not in poses:
        if pose not in recipe.get('back', {}) and pose not in recipe.get('front', {}):
            sys.exit(f'the anchors use the cape pose "{pose}", which the recipe does not have')
        return {}
    rows, at = poses[pose]['rows'], poses[pose]['at']
    tilt, lean, face = anch.get('tilt', 0), anch.get('lean', 0), anch.get('face', 1)
    if tilt:
        rows, at = pick_view({'rows': rows, 'at': at}, 'front', tilt)
    out = {}
    for j, row in enumerate(rows):
        shift = math.floor(lean * (j - at[1]) + 0.5)
        for i, ch in enumerate(row):
            q = (anch['at'][0] + (i - at[0] - shift) * face, anch['at'][1] + j - at[1])
            if ch in recipe['colors'] and q[1] <= anch.get('floor', 9999):
                out[q] = rgb(recipe['colors'][ch]) + (255,)
    return out


def patches(recipe, key, layer):
    """"patches": [{"frames": ["idle/0-3"], "at": [x, y], "rows": [...], "layer": "back"}, ...] in any recipe: pixels by
    hand for single frames, with the letters of "colors" ("." = leave it, "x" = take the pixel of this item away unless
    "colors" has an x). "layer" is "front" if it is left out. They may lie outside of the region of the slot."""
    out = {}
    for op in recipe.get('patches', []):
        if op.get('layer', 'front') == layer and key in touch_frames(op):
            for j, row in enumerate(op['rows']):
                for i, ch in enumerate(row):
                    if ch in recipe['colors']:
                        out[(op['at'][0] + i, op['at'][1] + j)] = rgb(recipe['colors'][ch]) + (255,)
                    elif ch == 'x':
                        out[(op['at'][0] + i, op['at'][1] + j)] = None
    return out


def check_recipe(path, r):
    def bad(text):
        sys.exit(f'{path}: {text}')

    def colours(v, where):
        if isinstance(v, dict):
            for k, x in v.items():
                colours(x, f'{where}.{k}')
        elif isinstance(v, list):
            for x in v:
                colours(x, where)
        elif not isinstance(v, str) or not re.fullmatch('#[0-9a-fA-F]{6}', v):
            bad(f'{where}: {v!r} is not a colour like "#a0b0c0"')

    def drawing(d, where):
        for k in ('rows', 'at'):
            if k not in d:
                bad(f'{where}"{k}" is missing')
        unknown = set(''.join(d['rows'])) - set(r['colors']) - set(' .')
        if unknown:
            bad(f'{where}rows use {"".join(sorted(unknown))!r}, which "colors" does not have')

    if r.get('slot') not in FRONT_ORDER:
        bad(f'"slot" must be one of {", ".join(FRONT_ORDER)}')
    if r.get('default'):
        return
    for k in ('back', 'front'):
        for name, d in r.get(k, {}).items():
            if 'colors' not in r:
                bad('"colors" is missing')
            drawing(d, f'{k} {name}: ')
    for d in r.get('patches', []):
        if not d.get('frames') or 'colors' not in r:
            bad('patches: every entry needs "frames", and the recipe needs "colors"')
        drawing({**d, 'rows': [row.replace('x', '.') for row in d.get('rows', [])]}, 'patches: ')
    if r.get('outline') == 'none' and r['slot'] != 'weapon':
        bad('"outline": "none" is only for weapons. Without "outline" the outline stays as painted')
    for k in ('map', 'fill', 'shade', 'light', 'outline', 'bands', 'gripColors', 'colors'):
        if k in r and not (k == 'outline' and r[k] == 'none'):
            colours(r[k], k)
    for k in ('tones', 'belt', 'shoulders'):
        if k in r.get('torso', {}):
            colours(r['torso'][k], f'torso.{k}')
            if len(r['torso'][k]) != (4 if k == 'tones' else 2):
                bad(f'torso.{k} needs {4 if k == "tones" else 2} colours')
    if 'specks' in r:
        for k in ('colors', 'below', 'to'):
            if k not in r['specks']:
                bad(f'specks: "{k}" is missing')
        colours(r['specks']['to'], 'specks.to')
    if 'plates' in r:
        k = r['plates']
        for name in ('colors', 'chest', 'shoulder', 'sleeve', 'skirt', 'scrap'):
            if name not in k and not (k.get('keep') and name in ('sleeve', 'skirt', 'scrap')) or r['slot'] != 'armor':
                bad(f'"plates" is only for armor and needs "{name}"')
        colours(k['colors'], 'plates.colors')
        if len({len(row) for row in k['chest']}) != 1 or len(k['chest'][0]) % 2 == 0:
            bad('plates.chest: every row needs the same odd length')
        for name in ('chest', 'sleeve', 'skirt', 'scrap'):
            unknown = set(''.join(k.get(name, ''))) - set(k['colors']) - set('.' if k.get('keep') else '')
            if unknown:
                bad(f'plates.{name} uses {"".join(sorted(unknown))!r}, which "colors" does not have')
        for op in k.get('touch', []):
            if not op.get('frames') or ('rows' if 'at' in op else 'to') not in op:
                bad('plates.touch: every entry needs "frames", and "at" with "rows" or "to"')
            if not all(re.fullmatch(r'\w+/\d+(-\d+)?', f) for f in op['frames']):
                bad('plates.touch: "frames" are names like "running/0" or "running/0-3"')
            if op.get('cap', 'near') not in ('near', 'far'):
                bad('plates.touch: "cap" is "near" or "far"')
            to = op['rows'] if 'at' in op else op['to'].values() if isinstance(op['to'], dict) else op['to']
            unknown = set(''.join(to)) - set(k['colors']) - ({'.'} if 'at' in op else set())
            if unknown:
                bad(f'plates.touch uses {"".join(sorted(unknown))!r}, which "colors" does not have')
    if 'torso' in r and ('tones' not in r['torso'] or r['slot'] != 'armor'):
        bad('"torso" is only for armor and needs "tones"')
    if r['slot'] == 'headgear':
        if 'colors' not in r:
            bad('"colors" is missing')
        drawing(r, '')
        for name, d in r.get('views', {}).items():
            if not re.fullmatch(r'(front|away|back)(@-?\d+)?', name):
                bad(f'view "{name}" must be front, away or back, with an optional tilt like "away@-20"')
            drawing(d, f'view {name}: ')
        for d in r.get('poses', []):
            if not all(re.fullmatch(r'\w+/\d+(-\d+)?', f) for f in d.get('frames', [''])):
                bad('poses: "frames" are names like "running/0" or "running/0-3"')
            drawing(d, 'poses: ')
    elif r['slot'] == 'weapon' and not r.get('baked'):
        for k in ('length', 'bands', 'outline'):
            if k not in r:
                bad(f'"{k}" is missing')


def merge(recipe, more):
    """Keys of more replace those of the recipe. null removes a key, and "+key": {...} only adds to what is there."""
    out = dict(recipe)
    for k, v in more.items():
        if k.startswith('+') and v is not None:
            old = out.get(k[1:])
            out[k[1:]] = old + v if isinstance(v, list) and isinstance(old, list) else \
                merge(old if isinstance(old, dict) else {}, v) if isinstance(v, dict) else v
        elif v is None:
            out.pop(k.lstrip('+'), None)
        else:
            out[k] = v
    return out


def own_file(char, item):
    return os.path.join(char.src, 'items', item + '.json')


def lacks_own(char, item):
    """The shared recipes have the palette letters and the sizes of one character. One with a folder src/items/ needs a
    file of its own there for every item, or it would get a hat of the wrong size and colours that do nothing."""
    return os.path.isdir(os.path.join(char.src, 'items')) and not os.path.exists(own_file(char, item)) \
        and os.path.exists(os.path.join(ITEMS, item, 'paperdoll.json'))


def how_to_own(char, item):
    return f'write {os.path.relpath(own_file(char, item), ROOT)} ({{"default": true}} if {char.name} wears it already)'


def load_recipe(name, char):
    """The recipe of an item as it is for this character. On top of Texture/item/equipment/<item>/paperdoll.json come its
    "characters": {"<c>": {...}} and then Texture/character/<c>/paperdoll/src/items/<item>.json, see merge().
    With such a file the "anchors", "patches", "poses" and "plates.touch" of the shared recipe don't count: they name the frames
    and pixels of another character.
    {"default": true} in there: the item looks like the piece that the character has on anyway, so it gets no layer."""
    path = name if name.endswith('.json') else os.path.join(ITEMS, name, 'paperdoll.json')
    r = load_json(path)
    if r is None:
        sys.exit(f'no recipe: {path}')
    own = own_file(char, os.path.basename(name)[:-5] if name.endswith('.json') else name)
    has_own = os.path.exists(own) and not os.path.samefile(own, path)
    if has_own:
        for k in ('anchors', 'patches', 'poses'):
            r.pop(k, None)
        if r.get('plates'):
            r['plates'].pop('touch', None)
    # A recipe may have different values for one character.
    r = merge(r, r.get('characters', {}).get(char.name, {}))
    if has_own:
        path, r = own, merge(r, load_json(own))
    check_recipe(path, r)
    return r


def put(char, pixels, key, pts):
    """Writes frame pixels to a sheet; returns how many did not fit on it."""
    lost, spot = 0, char.cuts[key].spot
    for (x, y), c in pts.items():
        q = spot(x, y)
        if q:
            pixels[q] = c
        else:
            lost += 1
    return lost


def split_baked(fr, lab, anch, ulab):
    """The baked weapon as (front, back): a weapon behind the body goes under it, so that a hat covers it too."""
    behind = anch.get('weapon', {}).get('over') == 'all'
    two = {}, {}
    for q in lab:
        if lab[q] == WEAPON:
            two[behind and q not in ulab][q] = fr.px[q]
    return two


def item_layers(char, recipe, work, lost=None):
    """(front, back) sheets of an item for this character. lost: Counter of pixels per frame that did not fit."""
    front, back = Image.new('RGBA', char.sheet.size), Image.new('RGBA', char.sheet.size)
    fp, bp = front.load(), back.load()
    slot, full = recipe['slot'], char.config.get('weaponLength', 32)
    if recipe.get('default'):
        return front, back
    drawn = 'back' in recipe or 'front' in recipe
    for key, (fr, lab, anch, px, ulab) in work.items():
        pts, under, w = {}, {}, None
        glow = anch.get('glow')
        own = recipe.get('anchors', {})
        own = own.get(f'{key[0]}/{key[1]}') or (own.get(glow.shape if '/' in str(glow.shape) else f'{key[0]}/{glow.shape}') if glow else None) or {}
        if slot == 'weapon':
            w = anch.get('weapon')
            if w:
                w = {**w, **own}
                baked = {q: fr.px[q] for q in lab if lab[q] == WEAPON}
            if not w:
                pass
            elif recipe.get('baked'):
                colors = color_map(char, recipe)
                pts = {q: colors.get(c[:3], c[:3]) + (c[3],) for q, c in baked.items()}
                # Optional other colours for the guard, by palette letter.
                hx, hy = w['hilt']
                d = math.dist(w['hilt'], w['tip']) or 1
                ux, uy = (w['tip'][0] - hx) / d, (w['tip'][1] - hy) / d
                for (x, y) in pts:
                    c = recipe.get('guard', {}).get(fr.letter((x, y)))
                    if c and abs((x - hx) * ux + (y - hy) * uy) <= recipe.get('guardDepth', 1.6):
                        pts[(x, y)] = rgb(c) + (255,)
                under = {q: pts.pop(q) for q in split_baked(fr, lab, anch, ulab)[1]}
            else:
                pts, to_back = place_weapon(fr, w, recipe, full, ulab, baked)
                if to_back:
                    pts, under = {}, pts
        elif slot == 'headgear':
            h = {**anch['head'], **own} if anch.get('head') else None
            if h and not h.get('hidden'):
                # Hands in front of the face stay in front of the hat.
                hide = {LABELS.index(l) for l in h.get('over', ['gauntlets'])}
                pts = {q: c for q, c in draw_headgear(h, recipe, key).items()
                       if ulab.get(q) not in hide and q[1] <= h.get('floor', 9999)}
        else:
            pts = {} if glow and glow.plain or not recipe.get('own', True) else \
                recolor(fr, px, ulab, LABELS.index(slot), recipe, anch.get('head'), anch.get('torso'))
            c = {**anch.get('cape', {}), **own} if slot == 'cape' and drawn else {}
            if c.get('at') and not c.get('hidden'):
                c.setdefault('face', anch.get('head', {}).get('face', 1))
                if 'drop' in c:
                    for q in op_area(c['drop'], fr, ulab):
                        pts.pop(q, None)
                hide = {LABELS.index(l) for l in c.get('over', ['gauntlets'])}
                pts.update((q, v) for q, v in draw_cape(c, recipe, 'front').items() if ulab.get(q) not in hide)
                under = draw_cape(c, recipe, 'back')
        for two, layer in (pts, 'front'), (under, 'back'):
            for q, v in patches(recipe, key, layer).items():
                if v:
                    two[q] = v
                else:
                    two.pop(q, None)
        if 'tint' in anch:
            pts, under = ({q: rgb(anch['tint']) + (c[3],) for q, c in two.items()} for two in (pts, under))
        if glow:
            rim = glow.around(slot, {**pts, **under}) if slot in ('weapon', 'headgear') else {}
            if under and slot == 'cape':
                body = set(lab) | set(under) | set(pts)
                rim = {q: c for q, c in glow.rings(body).items() if q not in glow.painted}
            if under and slot == 'cape':
                # The painted ring would show as a line between the body and the cape.
                pts = {**{q: c for q, c in under.items() if q in glow.painted}, **pts}
            pts, under = glow.tone(pts), {**rim, **glow.tone(under)}
            if glow.strict and w and recipe.get('baked'):
                # Where the glow of this frame is painted on the edge of the weapon itself, it stays.
                edge = {q: glow.px.get(q) for q in lab if lab[q] == WEAPON
                        and (glow.hollow or q not in glow.px or glow.px[q] in glow.colors)}
                pts = {q: c for q, c in pts.items() if q not in edge}
                under.update((q, c) for q, c in edge.items() if c)
        n = put(char, fp, key, pts) + put(char, bp, key, under)
        if n and lost is not None:
            lost[key] += n
    return front, back


# ---------------------------------------------------------------- build, verify, review

def prepare(char, frames=None):
    """{frame: (its pixels, labels, anchors, pixels and labels without the weapon)}. All of these are those of the shape
    for a glowing frame, and anchors["glow"] is a Glow."""
    def look(key):
        fr = Frame(char, key)
        if not os.path.exists(char.mask_path(key)):
            sys.exit(f'{char.mask_path(key)} is missing: run segment first')
        lab = load_mask(fr)
        anch = anchors(fr, lab)
        px, ulab = unarmed(fr, lab, anch)
        if is_own(key):
            lab, ulab = ({q: l for q, l in d.items() if l != FX} for d in (lab, ulab))
            px = {q: c for q, c in px.items() if q in ulab}
        return fr, lab, anch, px, ulab

    def is_own(key):
        return (char.overrides(key, 'anchors').get('glow') or {}).get('shape') == 'own'

    work, shapes = {}, {}
    for key in frames or char.frames:
        own = char.overrides(key, 'anchors')
        if not own.get('glow'):
            work[key] = look(key)
            continue
        a, _, n = str(own['glow']['shape']).rpartition('/')
        shape = key if is_own(key) else (a or key[0], int(n))
        if shape not in char.cuts or char.overrides(shape, 'anchors').get('glow') and not is_own(shape):
            sys.exit(f'{key[0]}/{key[1]}: the shape of the glow must be a frame without a glow, or with the shape "own"')
        if shape not in shapes:
            shapes[shape] = look(shape)
        fr, lab, anch, px, ulab = shapes[shape]
        anch = {**lay_anchors(char, dict(anch), own), 'glow': Glow(Frame(char, key), own['glow'], lab, ulab)}
        work[key] = (fr, lab, anch, px, ulab)
    return work


def char_layers(char, work):
    sheets = {n: Image.new('RGBA', char.sheet.size) for n in ['base', 'weapon_back', 'headgear_back'] + FRONT_ORDER}
    px_of = {n: s.load() for n, s in sheets.items()}
    for key, (fr, lab, anch, px, ulab) in work.items():
        glow = anch.get('glow')
        if glow:
            painted = glow.original(px)
            clothes = {q: c for q, c in painted.items() if ulab[q] not in (BODY, FX) and not glow.plain}
            put(char, px_of['base'], key, {**painted, **glow.tone({q: c for q, c in naked(fr, px, ulab).items() if q in clothes})})
            for l, name in enumerate(LABELS):
                if name in px_of:
                    put(char, px_of[name], key, {q: c for q, c in clothes.items() if ulab[q] == l})
            for q in lab:
                if lab[q] == WEAPON and q in glow.px:
                    put(char, px_of['weapon' if q in ulab else 'weapon_back'], key, {q: glow.px[q]})
            put(char, px_of['weapon_back'], key, glow.default('weapon'))
            put(char, px_of['headgear_back'], key, glow.default('headgear'))
            continue
        put(char, px_of['base'], key, naked(fr, px, ulab))
        for l, name in enumerate(LABELS):
            if name in px_of:
                put(char, px_of[name], key, {q: px[q] for q in ulab if ulab[q] == l})
        front, back = split_baked(fr, lab, anch, ulab)
        put(char, px_of['weapon'], key, front)
        put(char, px_of['weapon_back'], key, back)
    return sheets


def save(img, path):
    """Writes the sheet, or removes an old one when there is nothing on it."""
    if img.getbbox() is None:
        if os.path.exists(path):
            os.remove(path)
        return
    os.makedirs(os.path.dirname(path), exist_ok=True)
    img.save(path, optimize=True)
    print('wrote', os.path.relpath(path, ROOT))


def all_items():
    return sorted(d for d in os.listdir(ITEMS) if os.path.exists(os.path.join(ITEMS, d, 'paperdoll.json')))


def paperdolls():
    """The names of all characters that have a config.json"""
    base = os.path.join(ROOT, 'character')
    return sorted(c for c in os.listdir(base) if os.path.exists(os.path.join(base, c, 'paperdoll', 'src', 'config.json')))


def build(char, items):
    work = prepare(char)
    if items is None:
        for name, img in char_layers(char, work).items():
            save(img, os.path.join(char.out, name + '.png'))
    for item in items if items is not None else all_items():
        if lacks_own(char, item):
            print(f'SKIPPED {item}: {char.name} has no recipe for it: {how_to_own(char, item)}')
            continue
        lost = Counter()
        front, back = item_layers(char, load_recipe(item, char), work, lost)
        if lost:
            print(f'note: {item}: {sum(lost.values())} pixels are outside of the frame in the sheet, most in',
                  ', '.join(f'{a}/{n} ({v})' for (a, n), v in lost.most_common(4)))
        d = os.path.join(ITEMS, item, 'paperdoll')
        save(front, os.path.join(d, char.name + '.png'))
        save(back, os.path.join(d, char.name + '_back.png'))


def composite(size, base, pieces):
    """pieces: {slot: (front, back)}; the same order as the game."""
    out = Image.new('RGBA', size)
    for slot in BACK_ORDER:
        if pieces.get(slot) and pieces[slot][1]:
            out.alpha_composite(pieces[slot][1])
    out.alpha_composite(base)
    for slot in FRONT_ORDER:
        if pieces.get(slot) and pieces[slot][0]:
            out.alpha_composite(pieces[slot][0])
    return out


def load_layer(path):
    return Image.open(path).convert('RGBA') if os.path.exists(path) else None


def same_mask(path, img):
    old = Image.open(path)
    return old.mode == img.mode and old.size == img.size and old.tobytes() == img.tobytes()


def default_pieces(char):
    return {s: (load_layer(os.path.join(char.out, s + '.png')), load_layer(os.path.join(char.out, s + '_back.png')))
            for s in FRONT_ORDER}


def verify(char):
    errors = 0

    def error(text):
        nonlocal errors
        errors += 1
        print('ERROR', text)

    base = load_layer(os.path.join(char.out, 'base.png'))
    if base is None:
        error(f'{char.out}/base.png is missing: run build')
        return errors
    pieces = default_pieces(char)
    for name, img in [('base', base)] + [(s, i) for s, two in pieces.items() for i in two]:
        if img and img.size != char.sheet.size:
            error(f'{name}: size {img.size}, expected {char.sheet.size}')
    if errors:
        return errors
    got = composite(char.sheet.size, base, pieces)
    for key, cut in char.cuts.items():
        a, b = cut.take(char.sheet), cut.take(got)
        pa, pb = a.load(), b.load()
        bad = [(x, y) for y in range(a.height) for x in range(a.width)
               if pa[x, y] != pb[x, y] and (pa[x, y][3] or pb[x, y][3])]
        if bad:
            error(f'{key[0]}/{key[1]}: base + default pieces differ from the sheet in {len(bad)} pixels, '
                  f'first at {bad[0]}')
    old = [key for key, (fr, lab) in find_regions(char, char.frames).items()
           if not os.path.exists(char.mask_path(key)) or not same_mask(char.mask_path(key), mask_image(fr, lab))]
    if old:
        error(f'{len(old)} masks are out of date or missing, first {old[0][0]}/{old[0][1]}: run segment {char.name}, then build')
    if any(not os.path.exists(char.mask_path(key)) for key in old):
        return errors
    work = prepare(char)
    fresh = char_layers(char, work)
    for file in sorted(f[:-4] for f in os.listdir(char.out) if f.endswith('.png')):
        if file not in fresh:
            error(f'{char.out}/{file}.png: the tool makes no such layer: delete it')
    for name, img in fresh.items():
        on_disk = load_layer(os.path.join(char.out, name + '.png'))
        if (on_disk.tobytes() if on_disk else None) != (img.tobytes() if img.getbbox() else None):
            error(f'{char.name}: {name}.png is out of date: run build {char.name}')
    recipes = all_items()
    for item in sorted(set(os.listdir(ITEMS)) - set(recipes)):
        for file in (char.name + '.png', char.name + '_back.png'):
            if os.path.exists(os.path.join(ITEMS, item, 'paperdoll', file)):
                error(f'{item}: paperdoll/{file} has no recipe (paperdoll.json): delete the layer or write one')
    folder = os.path.join(char.src, 'items')
    for file in sorted(os.listdir(folder)) if os.path.isdir(folder) else []:
        if file.endswith('.json') and file[:-5] not in recipes:
            error(f'{os.path.join(folder, file)}: there is no item with a recipe of this name')
    for item in recipes:
        if lacks_own(char, item):
            error(f'{item}: {char.name} has no recipe for it: {how_to_own(char, item)}')
            continue
        recipe = load_recipe(item, char)
        unknown = {ch for k in recipe.get('map', {}) if k[0] != '#' for ch in k if ch not in char.color}
        if unknown and not recipe.get('default'):
            error(f'{item}: "map" uses {"".join(sorted(unknown))!r}, which the palette of {char.name} does not have')
        built = []
        for suffix in ('', '_back'):
            path = os.path.join(ITEMS, item, 'paperdoll', char.name + suffix + '.png')
            layer = load_layer(path)
            if layer and layer.size != char.sheet.size:
                error(f'{path}: size {layer.size}, expected {char.sheet.size}')
            built.append(layer)
        if recipe.get('default'):
            if any(built):
                error(f'{item}: looks like the default piece of {char.name}, but there is a layer: run build --items {item}')
            continue
        if not any(built):
            error(f'{item}: no layer for {char.name}: run build --items {item}')
            continue
        fresh = item_layers(char, recipe, work)
        for suffix, old, new in zip(('', '_back'), built, fresh):
            if (old.tobytes() if old else None) != (new.tobytes() if new.getbbox() else None):
                error(f'{item}: {char.name}{suffix}.png is out of date: run build --items {item}')
        # Colours of the slot that the recipe forgot: they stay as the character's own piece has them.
        if recipe['slot'] in ('armor', 'cape', 'gauntlets', 'boots') and not {'torso', 'plates'} & set(recipe) \
                and recipe.get('own', True):
            known, holes, where = color_map(char, recipe), Counter(), {}
            for key, (fr, lab, anch, px, ulab) in work.items():
                for q, l in ulab.items():
                    if l == LABELS.index(recipe['slot']) and luminance(px[q]) >= char.config.get('dark', 20) \
                            and px[q][:3] not in known:
                        name = char.letter.get(px[q][:3]) or '#%02x%02x%02x' % px[q][:3]
                        holes[name] += 1
                        where.setdefault(name, f'{key[0]}/{key[1]} {q}')
            for ch, n in holes.most_common(8):
                print(f'note: {item} does not recolour {ch!r}: {n} pixels, first in {where[ch]}')
    print(f'{char.name}: {errors} errors, {len(char.cuts)} frames checked')
    return errors


def contact(char, frames, sheets, zoom, out, width=1900, titles=('',)):
    """sheets: the images to show side by side for every frame"""
    box = None
    for s in sheets:
        for k in frames:
            b = char.cuts[k].take(s).getbbox()
            if b:
                box = b if box is None else (min(box[0], b[0]), min(box[1], b[1]), max(box[2], b[2]), max(box[3], b[3]))
    if box is None:
        sys.exit('nothing to show in these frames')
    box = (max(0, box[0] - 1), max(0, box[1] - 1), box[2] + 1, box[3] + 1)
    w, h = (box[2] - box[0]) * zoom, (box[3] - box[1]) * zoom + 11
    cols = max(1, min(len(frames), width // (w * len(sheets) + 4)))
    cw = w * len(sheets) + 4
    img = Image.new('RGBA', (cols * cw, -(-len(frames) // cols) * h), (122, 130, 148, 255))
    d = ImageDraw.Draw(img)
    for i, k in enumerate(frames):
        x, y = i % cols * cw, i // cols * h
        for j, s in enumerate(sheets):
            t = char.cuts[k].take(s).crop(box).resize((w, h - 11), Image.NEAREST)
            img.alpha_composite(t, (x + j * w, y + 11))
        text = f'{k[0]}/{k[1]} {titles[0] if i == 0 else ""}'
        d.text((x + 2, y), text[:cw // 7], fill='white')
    if os.path.dirname(out):
        os.makedirs(os.path.dirname(out), exist_ok=True)
    img.convert('RGB').save(out)
    print('wrote', out, img.size)


def review(char, items, frames, zoom, out, pairs, work=None):
    """Everything is drawn from the sources, the layers on the disk may be old."""
    work = work or prepare(char, frames)
    own = char_layers(char, work)
    pieces = {s: (own[s], own.get(s + '_back')) for s in FRONT_ORDER}
    for item in items:
        if lacks_own(char, item):
            print(f'SKIPPED {item}: {char.name} has no recipe for it: {how_to_own(char, item)}')
            continue
        recipe = load_recipe(item, char)
        if recipe.get('default'):
            continue
        pieces[recipe['slot']] = item_layers(char, recipe, work)
    looks = composite(char.sheet.size, own['base'], pieces)
    contact(char, frames, [char.sheet, looks] if pairs else [looks], zoom, out, titles=('+'.join(os.path.basename(n) for n in items),))


def repack(name):
    """Writes the spritesheet of a character again: whole upright frames in a grid, with the names, the order and the
    format that the plist had. The frames come from the folders <name>_<anim>/<n>.png and have to look exactly like those in
    the sheet, so the game shows the same as before at the same place."""
    d = os.path.join(ROOT, 'character', name)
    paths = [os.path.join(d, 'spritesheet' + e) for e in ('.png', '.plist')]
    with open(paths[1], 'rb') as f:
        plist = plistlib.load(f)
    sheet, frames = Image.open(paths[0]).convert('RGBA'), {}

    def clean(img):
        # The colour of a transparent pixel doesn't matter.
        return Image.composite(img, Image.new('RGBA', img.size), img.getchannel('A').point(lambda v: 255 if v else 0))

    for key, v in plist['frames'].items():
        path = os.path.join(d, key)
        if not os.path.exists(path):
            sys.exit(f'{path} is missing')
        frames[key] = clean(Image.open(path).convert('RGBA'))
        if clean(Cut(v).take(sheet)).tobytes() != frames[key].tobytes():
            sys.exit(f'{key}: the picture in the folder is not the one in the sheet. Nothing was changed')
    sizes = {i.size for i in frames.values()}
    if len(sizes) != 1:
        sys.exit(f'the frames have different sizes: {sorted(sizes)}')
    (w, h), n = sizes.pop(), len(frames)
    # 1 px of space between the frames; about as wide as it is high.
    cols = min(range(1, n + 1), key=lambda c: (max(c * (w + 1) + 1, -(-n // c) * (h + 1) + 1), c))
    size = cols * (w + 1) + 1, -(-n // cols) * (h + 1) + 1
    out, lines = Image.new('RGBA', size), []
    order = {key: i for i, key in enumerate(sorted(frames, key=lambda k: (k.rsplit('/', 1)[0], int(k.rsplit('/', 1)[1][:-4]))))}
    for key, img in frames.items():
        x, y = 1 + order[key] % cols * (w + 1), 1 + order[key] // cols * (h + 1)
        out.paste(img, (x, y))
        lines += [f'<key>{key}</key>', '<dict>', '    <key>aliases</key>', '    <array/>']
        for k, v in (('spriteOffset', '{0,0}'), ('spriteSize', f'{{{w},{h}}}'), ('spriteSourceSize', f'{{{w},{h}}}'),
                     ('textureRect', f'{{{{{x},{y}}},{{{w},{h}}}}}')):
            lines += [f'    <key>{k}</key>', f'    <string>{v}</string>']
        lines += ['    <key>textureRotated</key>', '    <false/>', '</dict>']
    text = '''<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple Computer//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
    <dict>
        <key>frames</key>
        <dict>
''' + ''.join(f'            {t}\n' for t in lines) + f'''        </dict>
        <key>metadata</key>
        <dict>
            <key>format</key>
            <integer>3</integer>
            <key>pixelFormat</key>
            <string>RGBA8888</string>
            <key>premultiplyAlpha</key>
            <false/>
            <key>realTextureFileName</key>
            <string>spritesheet.png</string>
            <key>size</key>
            <string>{{{size[0]},{size[1]}}}</string>
            <key>textureFileName</key>
            <string>spritesheet.png</string>
        </dict>
    </dict>
</plist>
'''
    check = plistlib.loads(text.encode())
    for key, v in check['frames'].items():
        if Cut(v).take(out).tobytes() != frames[key].tobytes():
            sys.exit(f'{key}: went wrong, nothing was changed')
    out.save(paths[0], optimize=True)
    with open(paths[1], 'w') as f:
        f.write(text)
    print(f'wrote {paths[0]} {size}, {n} frames of {w}x{h}, all the same as before')


def init(name):
    """A first config.json: every colour of the sheet gets a letter; the classes are for a human to fill in."""
    d = os.path.join(ROOT, 'character', name)
    path = os.path.join(d, 'paperdoll', 'src', 'config.json')
    if os.path.exists(path):
        sys.exit(f'{path} exists already')
    sheet = Image.open(os.path.join(d, 'spritesheet.png')).convert('RGBA')
    count = Counter()
    for n, c in sheet.getcolors(sheet.width * sheet.height):
        if c[3] == 255:
            count[c[:3]] += n
    free = [chr(i) for i in list(range(97, 123)) + list(range(65, 91)) + list(range(48, 58)) + list(range(0xc0, 0x17f))]
    if len(count) > len(free):
        rare = sum(n for _, n in count.most_common()[len(free):])
        print(f'note: {name} has {len(count)} colours: the {len(count) - len(free)} rarest ({rare} pixels) get no letter')
        count = Counter(dict(count.most_common(len(free))))
    lines, letters = [], iter(free)
    for c, n in count.most_common():
        cls, ch = ('outline', '#') if c == (0, 0, 0) else ('other', next(letters))
        lines.append(f'  "#{c[0]:02x}{c[1]:02x}{c[2]:02x}": ["{ch}", "{cls}"]')
    # With this folder, build asks for a recipe of this character's own for every item, see lacks_own.
    os.makedirs(os.path.join(os.path.dirname(path), 'items'), exist_ok=True)
    with open(path, 'w') as f:
        f.write('{\n "weaponLength": 32,\n "shin": 18,\n "trusted": [],\n "palette": {\n' + ',\n'.join(lines) + '\n }\n}\n')
    print('wrote', path)
    print('Now give the colours their class: outline black cape cloth trim edge hair skin blade light (see heuristic())')


def new_item(char, item, slot, like):
    """A first recipe: the ramp of the icon laid over the colours that the character has in this slot."""
    path = os.path.join(ITEMS, item, 'paperdoll.json')
    if os.path.exists(path):
        sys.exit(f'{path} exists already')
    if os.path.isdir(os.path.join(char.src, 'items')):
        sys.exit(f'{char.name} has recipes of its own in src/items/. Make the shared one with a character that has none '
                 f'(sorin), then {how_to_own(char, item)}')
    if not os.path.isdir(os.path.dirname(path)):
        sys.exit(f'{os.path.dirname(path)} is missing: make the item and its icon.png first')
    if like:
        recipe = load_json(os.path.join(ITEMS, like, 'paperdoll.json'))
        if recipe is None:
            sys.exit(f'{like} has no recipe')
    elif slot in ('armor', 'cape', 'gauntlets', 'boots'):
        icon = Image.open(os.path.join(os.path.dirname(path), 'icon.png')).convert('RGBA')
        ramp = sorted({c[:3] for _, c in icon.getcolors(65536) if c[3] and luminance(c) >= 20}, key=luminance)
        if not ramp:
            sys.exit(f'{item}: the icon has no colours')
        used = Counter()
        for key in char.frames:
            fr = Frame(char, key)
            used.update(fr.letter(q) for q, l in load_mask(fr).items() if l == LABELS.index(slot))
        rare = 0.002 * sum(used.values())
        letters = sorted((c for c in used if c != '?' and used[c] > rare and luminance(char.color[c]) >= 20),
                         key=lambda c: luminance(char.color[c]))
        hexa = ['#%02x%02x%02x' % c for c in ramp]
        recipe = {'slot': slot, 'fill': hexa[0],
                  'map': {c: hexa[min(len(ramp) - 1, 1 + i * (len(ramp) - 1) // len(letters))] for i, c in enumerate(letters)}}
    else:
        sys.exit('say --slot armor, cape, gauntlets or boots, or --like <item> to start from another weapon or headgear')
    with open(path, 'w') as f:
        json.dump(recipe, f, indent=1)
        f.write('\n')
    print('wrote', path)
    for name in paperdolls():
        other = Character(name)
        if lacks_own(other, item):
            print(f'{name} needs its own version, build skips it until then: {how_to_own(other, item)}')


def mask_sheet(char, frames, zoom, out):
    over = Image.new('RGBA', char.sheet.size)
    p = over.load()
    for key in frames:
        fr = Frame(char, key)
        pts = {}
        for q, l in load_mask(fr).items():
            k = 0.45 + 0.55 * min(1, luminance(fr.px[q]) / 130)
            pts[q] = tuple(int(v * k) for v in LABEL_RGB[l]) + (255,)
        put(char, p, key, pts)
    contact(char, frames, [char.sheet, over], zoom, out)


def dump(char, name, labels):
    if not re.fullmatch(r'.+/\d+', name):
        sys.exit(f'{name}: a frame is called <animation>/<number>, for example idle/0')
    a, n = name.rsplit('/', 1)
    char.select(name)
    fr = Frame(char, (a, int(n)))
    lab = load_mask(fr) if labels else None
    x0, x1 = min(x for x, _ in fr.px), max(x for x, _ in fr.px)
    y0, y1 = min(y for _, y in fr.px), max(y for _, y in fr.px)
    print(name, (x0, y0, x1, y1))
    ruler = '    ' + ''.join(str(x // 10 % 10) if x % 10 == 0 else '.' if x % 5 == 0 else ' ' for x in range(x0, x1 + 1))
    print(ruler + ('  ' + ruler if labels else ''))
    for y in range(y0, y1 + 1):
        row = ''.join(fr.letter((x, y)) for x in range(x0, x1 + 1))
        if labels:
            row += '  %3d ' % y + ''.join(LABEL_CHR[lab.get((x, y), 0)] for x in range(x0, x1 + 1))
        print('%3d ' % y + row)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('command', choices=['segment', 'anchors', 'build', 'verify', 'sheet', 'masks', 'dump', 'init', 'new',
                                        'repack'])
    ap.add_argument('character', nargs='?')
    ap.add_argument('frame', nargs='?')
    ap.add_argument('--items')
    ap.add_argument('--anims')
    ap.add_argument('--zoom', type=int, default=4)
    ap.add_argument('--pairs', action='store_true', help='show the original next to the result')
    ap.add_argument('--labels', action='store_true')
    ap.add_argument('--all-items', action='store_true', help='sheet: one picture per item, -o is a folder')
    ap.add_argument('--slot', choices=FRONT_ORDER)
    ap.add_argument('--like', help='new: copy the recipe of this item')
    ap.add_argument('-o', '--out')
    a = ap.parse_args()
    items = [i for i in a.items.split(',') if i] if a.items else None
    if a.command == 'build' and not a.character:
        for c in paperdolls():
            build(Character(c), items)
        return 0
    if not a.character:
        ap.error('which character?')
    if a.command == 'init':
        init(a.character)
        return 0
    if a.command == 'repack':
        repack(a.character)
        return 0
    char = Character(a.character)
    frames = char.select(a.anims)
    if a.command in ('sheet', 'masks') and not a.out:
        ap.error('-o is missing')
    if a.command in ('dump', 'new') and not a.frame:
        ap.error('which frame? For example idle/0' if a.command == 'dump' else 'which item?')
    if a.command == 'new':
        new_item(char, a.frame, a.slot, a.like)
    elif a.command == 'segment':
        segment(char, frames)
    elif a.command == 'anchors':
        for key, (_, _, anch, _, _) in prepare(char, frames).items():
            anch = {k: {'shape': v.shape} if k == 'glow' else v for k, v in anch.items()}
            print(f'{key[0]}/{key[1]}', json.dumps(anch))
    elif a.command == 'build':
        build(char, items)
    elif a.command == 'verify':
        return 1 if verify(char) else 0
    elif a.command == 'sheet' and a.all_items:
        work = prepare(char, frames)
        for item in all_items():
            if lacks_own(char, item):
                print(f'SKIPPED {item}: {char.name} has no recipe for it: {how_to_own(char, item)}')
                continue
            review(char, [item], frames, a.zoom, os.path.join(a.out, item + '.png'), a.pairs, work)
    elif a.command == 'sheet':
        review(char, items or [], frames, a.zoom, a.out, a.pairs)
    elif a.command == 'masks':
        mask_sheet(char, frames, a.zoom, a.out)
    elif a.command == 'dump':
        dump(char, a.frame, a.labels)
    return 0


if __name__ == '__main__':
    sys.exit(main())
