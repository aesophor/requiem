---
name: paperdoll
description: Draw equipped items (weapon, headgear, armor, gauntlets, boots, cape) on a character's sprites in the game world. Use whenever a task adds a new equipment item that should be visible on the character, changes how an equipped item looks, fixes a wrong pixel region, hat or weapon position in an animation, or gives another character (NPC) a paperdoll.
---

# Paperdoll: visible equipment

The game keeps one sprite per character. When the equipment changes, it puts layer images over each other into one
spritesheet (`Source/character/Paperdoll.cc`). `tools/paperdoll.py` (python3 + Pillow) draws those layers from masks
and recipes. Everything but the tool is in the private `Resources` submodule.

```
Texture/character/<c>/spritesheet.png, .plist    the original art. Only `repack` may write it.
Texture/character/<c>/paperdoll/                 OUTPUT: base.png, <slot>.png, <slot>_back.png
Texture/character/<c>/paperdoll/src/             config.json, overrides/, anchors/ (by hand), masks/ (output)
Texture/character/<c>/paperdoll/src/items/<item>.json   changes to a recipe for this character only (by hand)
Texture/item/equipment/<item>/paperdoll.json     the recipe (by hand)
Texture/item/equipment/<item>/paperdoll/<c>.png  OUTPUT, and <c>_back.png for the part behind the body
```

Slots: `weapon headgear armor gauntlets boots cape`. An empty slot shows the character's own clothes (the default piece).
The shared recipes are made for `sorin` (his palette letters, his size). Every other character has a folder `src/items/`
with its own file for every item.

```
T=tools/paperdoll.py
python3 $T sheet <c> -o out.png --items a,b [--anims idle,running] [--zoom 5] [--pairs]   # look; writes no layers
python3 $T sheet <c> -o folder --all-items                                                # one picture per item
python3 $T build [<c>] [--items a,b]      # write the layers; without --items also the body and the default pieces
python3 $T verify <c>                     # must end with "0 errors"
python3 $T anchors <c> [--anims a]        # the weapon, head, torso and cape places that are used in every frame
python3 $T dump <c> idle/0 --labels       # a frame as text with coordinates, palette letters and regions
```

`python3 $T -h` and the docstrings of `find_anchors`, `Glow`, `recolor`, `paint_plates`, `touch_up`, `draw_weapon`,
`draw_headgear`, `draw_cape`, `patches`, `find_templates` and `load_recipe` list every key.
To try something destructive, copy `Resources/Texture` and set `PAPERDOLL_TEXTURES=<copy>`: the tool then reads and writes there.

## Add a new item

1. The item needs its data json and a folder with `icon.png`. Enlarge the icon and take its colours.
2. Write the shared recipe, for sorin. For a quick start: `new sorin <item> --slot armor` (lays the icon's ramp over the
   character's colours) or `new sorin <item> --like <other item>` (weapons and headgear).
3. **For every other character with a paperdoll** write `src/items/<item>.json` (`new` prints the paths). Start from that
   character's file for a similar item, see "Another character". `{"default": true}` if it wears this already. Until
   then `build` prints `SKIPPED` and writes no layer, and `verify <c>` is an error.
4. `sheet` in all animations, alone and together with other items, look at it enlarged, change the recipe, repeat.
5. `build --items <item>`, `verify <c>` for every character, `python3 tools/check_data.py`.

**Armor, gauntlets, boots, cape** are recolours, so they follow the body in every frame:

```json
{"slot": "boots", "fill": "#671915", "shade": "#4a100e", "map": {"du": "#7d2c1a", "m": "#983e1d", "g": "#bc6c17"}}
```

- `map`: palette letters of the character (`config.json`), or a `"#rrggbb"` of the sheet, to the new colour.
- `fill` is the black inside of the piece, `shade` / `light` (optional) its lower-back / upper-front rim.
- The outline stays black unless there is an `outline`.
- `"specks": {"colors": "gy", "below": 4, "loose": 16, "to": "#6a0a2a"}` calms stray bright pixels: spots of these
  palette letters with fewer than `below` pixels, and cut-off bits of the region with fewer than `loose` pixels.
- **Body armor uses `plates` instead of all that.** A recolour of the painted folds and laces is noise, and stripes that
  are computed from the shape of the region look filled and flicker. So the armor is a few small drawings that are laid
  on the coat and cut to its shape, at places set by hand for every pose (`torso` in the anchors, see below):

```json
{"slot": "armor", "plates": {
 "colors": {"L": "#e4ecf2", "A": "#aebccb", "B": "#7f8fa3", "C": "#56647a", "D": "#3a4459", "Y": "#ffcc61"},
 "chest": ["CBBBDDDDCCD", "BALLABCABCC", "CBAABBCBBCD", "YYYYYYYYYYY"],
 "shoulder": [".ALA.", "ALLAB", "AAABC", "CBBCD", ".DDD."], "shoulderFar": [".AAB.", "BAABC", "BBBCC", "DCCCD"],
 "sleeve": ["C", "B", "C"], "skirt": ["C", "D", "B"], "scrap": "C"}}
```

  `chest` goes from the neck to the belt (its last row), looks right, and has an odd width; it is stretched and leaned to
  fit. `sleeve` and `skirt` (below the belt) are the colours for the painted black, folds and trim, so the coat-tails
  keep the artist's folds: keep them darker than the chest. `scrap` is the colour of cut-off bits. For another armor copy
  `iron_armor` or `leather_armor` and change the drawings; the places are shared by all armors.
  `touch` holds the last corrections by hand for single frames, as small drawings or as new colours in an area (see
  `touch_up`): a highlight where the pose has no `torso`, a dark flying coat-tail with a black rim. Give the same touch to
  all frames that show the same drawing, and check it again after a change of the masks:
  Shoulder pads in a bright colour blink if their size changes from frame to frame. Keep one pad of about the same size
  (6 to 10 bright pixels) in every frame where a shoulder shows, drawn with `touch` where the cap is cut off, and make the
  second one dark where both show: `{"frames": ["running/1-2"], "cap": "near", "to": {"Y": "b", "O": "b"}}`.
  `"touch": [{"frames": ["running/1-3"], "at": [70, 60], "rows": ["AL.", "BAB"]},
  {"frames": ["crouching/0"], "rect": [54, 58, 63, 71], "rim": true, "to": "K"}]`
- A shoulder pad right under the face reads as a beard in any skin, hair or gold tone. Use the cloth tones of the coat with
  a thin rim there.
- `"torso": {"tones": [...], "belt": [...], "shoulders": [...]}` is the older, simpler way (stripes).

**Weapons** are drawn from the hand to the tip in every frame, lengths in pixels:

```json
{"slot": "weapon", "length": 19, "point": 4, "grip": 3, "bands": ["#b3b3b3", "#f0f0f0", "#848484"],
 "outline": "#252525", "guard": {"half": 3, "light": "#b3b3b3", "color": "#4a4a4a"}}
```

- `bands` are the colours across the blade or shaft. `"thicken": false` keeps a thin shaft thin on diagonals.
- `head` puts an axe or hammer head on it: `at` (distance from the hand), `offset`, `rows` (one per pixel along the
  shaft, characters going outwards), `colors`, and `small` for frames where the weapon points at the viewer.
- `"outline": "none"` is for weapons only.
- `{"slot": "weapon", "baked": true, "map": {...}, "guard": {...}}` keeps the painted weapon in other colours.
- Longer or wider than the painted weapon: check the lowest pixel against the feet, and the frames where it crosses the
  body. Correct single frames in the item: `"anchors": {"running/2": {"hilt": [..], "tip": [..], "scale": 0.9}}`.
  `{"from": 99}` hides the weapon in a frame, `{"over": []}` stops a hand region from cutting holes into it.

**Headgear** is a small text drawing that looks right; `at` is the spot on the top of the skull:

```json
{"slot": "headgear", "at": [2, 1], "colors": {"#": "#000000", "m": "#3b3643"},
 "rows": [".###.", "#mmm#", "#####"], "views": {"back": {"at": [2, 1], "rows": [".###.", "#mmm#", "#####"]}}}
```

- Mirroring, quarter turns and small tilts are made from it. `views` holds more drawings: `away` (the face is turned
  from us), `back`, and a tilt such as `front@20` if the automatic one is not good enough.
- `"poses": [{"frames": ["idle/0-7"], "at": [5, 0], "rows": [...]}]` is another drawing for the frames in which the face
  sits elsewhere under the same hair. Compare idle with running: an open helm must show both eyes in both.
- Layers can only add pixels. Headgear must be big enough to cover the hair it should hide.
- Loose hair that sticks out of every hat: label it `headgear` in the overrides. It becomes the character's default
  `headgear.png`, is drawn as always, and disappears under any hat. Never for hair that lies over the body: the body has a
  hole there.

Corrections for one frame go in the recipe's `"anchors": {"<anim>/<n>": {...}}` (weapon, headgear, drawn capes) or `patches`.

## Fix a character, or add one

1. New character: read "Another character" below, `repack` if its sheet is trimmed, then `init <c>` writes
   `src/config.json` with every colour and makes `src/items/`. Give each colour its class (see `heuristic`), set
   `weaponLength`, `shin`, `skull` and `face`.
2. `segment <c> --anims <a>` writes the masks. Look at `masks <c> -o m.png --anims <a>`.
3. Correct them in `src/overrides/<anim>.json`, run `segment` again, and repeat:
   `{"3": [{"to": "boots", "from": ["body"], "rect": [50, 70, 60, 84]}]}`. Get one idle, one running and one attack
   animation perfect first and list them in `trusted`: the others then learn from them.
   A blade that lies over the body must be `weapon` over its whole length, in blur frames too. Then say what is behind it
   where the automatic filling is wrong, above all the arm and hand:
   `{"paint": "#cfa277", "to": "gauntlets", "px": [[60, 41]]}`. Or else other weapons float without a hand.
4. Place weapons and heads in `src/anchors/<anim>.json` (`null` takes a detected anchor away):

```json
{"2": {"weapon": {"hilt": [52, 50], "tip": [80, 34], "from": 12, "over": "all"},
       "head": {"top": [64, 37], "face": 1, "tilt": 20, "view": "away"},
       "torso": {"neck": [65, 47], "waist": [65, 57], "near": [59, 46], "far": [70, 50], "half": 5}}}
```

   - weapon: `over` = regions in front of it (the weapon is then in front of hats and hair), or `"all"` = behind the
     whole body and behind hats; `from` = pixels from
     the hand that are out of sight; `edge: -1` turns an axe; `null` = no weapon (motion blur frames).
   - head: `tilt` in degrees, positive nods forward, `-90` lies on the back; `view` front / away / back; `over` =
     regions in front of the hat (default the gauntlets); `hidden`. With the armor in `over` (a shoulder in front of the
     head) the armor gets a black line along the head, so that the two don't melt together.
   - torso (for armor with `plates`): `neck` = top middle of the visible chest, `waist` = middle of the belt, `half` = half
     of the width of the chest, `near` / `far` = top middle of the shoulder on the back / front side, only where it can be
     seen in the neighbouring frames too. `{"like": "idle/0", "dx": 0, "dy": 1}` is the same pose again. Leave it out
     where only bits of the coat show: they become calm dark cloth. `"plain": true` = one dark tone.
     Back views need it too (`neck`, `waist`, `half`, no shoulders), or the plates vanish for the whole swing. Turn the front's
     lacing and buckle into a plain seam and belt there with `touch`.
   - a frame that is a glowing, faded or outlined copy of another frame needs no masks of its own:

```json
{"9": {"glow": {"shape": 0, "rings": ["#ffffff", "#ed000072"], "weapon": [73, 45, 95, 62], "fade": 0.7255}}}
```

     `shape` = the frame that it copies (masks, hat and weapon come from there), `rings` = colours of the 1 px glow from
     the inside out, `weapon` = the rect where the glow belongs to the weapon (the headgear carries the rest), `fade` =
     how white it is (1 = silhouette), `"hollow": true` = only the rings. The glow then goes around what is worn.
     `"shape": "own"` = the frame itself without its `fx` pixels, if there is no copy without the glow. `"strict": true` drops
     bits of the old weapon's glow. `"to"` = another colour than white to fade to. `weapon`, `head`, `torso`, `cape` and `tint`
     next to `glow` change those of the shape for this frame, `null` removes one.
     A baked weapon that lies on a glow: `{"paint": "fx", "to": "fx", "rect": [...]}` in the overrides.
5. `build <c>`, `verify <c>`, and `sheet --all-items` over all animations.

`verify` errors: base + default pieces are not the sheet; masks, body layers or item layers differ from what the sources
give now (run `segment`, `build`); an item without a file in `src/items/`; a file there without an item; a layer whose
recipe is gone; letters in `map` that the palette doesn't have. Notes (colours that are not recoloured) are for you to judge.

## Another character (NPC)

Worked examples: `Resources/Texture/character/*/paperdoll/src/`. Start from the one that is built most alike.

1. **Trimmed sheet** (frames in the .plist are smaller than their source size): run `repack <c>` first. It writes an
   untrimmed sheet from the frame folders, and only if every frame stays the same. Else hats, capes and long weapons are
   cut off at the trimmed edge (`build` tells how many pixels). Keep a copy of the old sheet and .plist (`cp -p`) outside
   of the repo. `repack` compares every frame itself and stops at a difference; to prove it again, run in the repo:

```python
import plistlib, sys
sys.path.insert(0, 'tools')
from paperdoll import Cut, Image
def frames(d):
    sheet = Image.open(d + '/spritesheet.png').convert('RGBA')
    cuts = {k: Cut(v).take(sheet) for k, v in plistlib.load(open(d + '/spritesheet.plist', 'rb'))['frames'].items()}
    return {k: (i.size, [c if c[3] else 0 for c in i.getdata()]) for k, i in cuts.items()}
print(frames('<folder of the copy>') == frames('Resources/Texture/character/<c>'))    # True
```

2. **config.json.** No black outlines: `"dark": 0`. A colour that is always one piece may have the region as its class:
   `"#61330b": ["b", "boots"]`. Rules for every frame go in `"ops"`, with areas `"bottom": [a, b]` (rows above the
   feet) and `"head": [x0, y0, x1, y1]` (from the top of the head). Same head drawing in most frames: `"templates"`
   finds it and sets the head, torso and cape anchors. Also `"smooth": false` (keep small bits as they are),
   `"flash": 2` (unknown colours never make a frame count as a white flash), `"weaponMin"`, `"learnWeapon"`,
   `"torsoHalf"`, `"headHeight"`, `"outline"`, `"underclothes"` (see the top of the tool).
3. **Items.** Every item needs `src/items/<item>.json`. It is laid over the shared recipe: a key replaces, `null` removes,
   `"+key"` adds to it. Only `anchors`, `patches` and `plates.touch` of the shared recipe never come along, because they
   hold frames and pixels of sorin: write the character's own where needed. Everything else does, so look at each key.
   - `{"default": true}`: he wears this already. No layer, the original piece is drawn.
   - The letters in `map` are those of his own config, so write a new `map`, and `null` for `fill`, `shade`, `specks`.
   - Draw `rows` for hats at the size of his head, and the `views` too (or `"views": null`).
   - Without outlines in his art, use `"outline": "none"` for weapons.
   - `"+plates": {"keep": true, "chest": [...]}` lays the drawings over the recolour. `chest` and `shoulder` need
     his size, `"shoulderFar": null` uses one cap for both sides, and corrections go in a `touch` with his own frames.
4. **Something he doesn't have** (a cape) is a drawing for each pose, behind (`back`) or in front of him (`front`):

```json
{"map": null, "fill": null, "shade": null, "specks": null, "colors": {"r": "#8a0d33", "R": "#ed053e"},
 "back": {"hang0": {"at": [3, 0], "rows": [".Rrr", "Rrrr"]}}, "front": {"behind0": {"at": [1, 0], "rows": ["RrR"]}}}
```

   Every frame names its pose in the anchors: `"cape": {"at": [44, 21], "pose": "hang0", "lean": 0.1, "floor": 52}`, with
   `drop` = an area of his own piece that goes away (a scarf's tail; `"rows"` in it can cut to a slope), `over` = regions in
   front of it, `tilt` for lying figures, `hidden`. `"own": false` in the recipe leaves his own piece away. Make 3 or 4
   phases for idle and for running, one or two for the rest. A dotted edge means that the edge of the cape runs exactly
   along a sleeve: move the anchor by 1 px.
5. `"patches": [{"frames": ["killed/1"], "at": [42, 16], "rows": [".A", "x."]}]` corrects single pixels of any item
   (`.` leaves, `x` removes, `"layer": "back"` = behind the body). If a pose repeats, patch it in all of its frames, or the
   patch itself blinks. A white flash frame: `"tint": "#f1f1f1"` in its anchors. A lying head: `"tilt": 90, "floor": 52`.
6. `build`, `verify`, `tools/check_data.py`. All characters that share the texture get the paperdoll together.

`check_data.py` checks that every layer has exactly the size of its spritesheet, that a character with a paperdoll has
`base.png`, sheet and .plist, and that item layers belong to a character with a paperdoll. It doesn't look at pixels.

**What an NPC wears**: `"defaultEquipment": ["Data/item/equipment/<item>.json"]` in `Data/character/<npc>.json`, one per slot.
It is put on when the character appears. It has the amount 0 and is not in the inventory, so it can't be traded. Saves keep
what a party member wears; `hasDefaultEquipment` in them says that an empty slot was emptied on purpose, older saves get the
default equipment once. If all of it is `default` for the texture, the character looks exactly as before. To try things in
the test game (`equip` and `unequip` also work in the console, with `player` or a character json):

```
cmd equip Data/character/<npc>.json Data/item/equipment/iron_helm.json
cmd unequip Data/character/<npc>.json HEADGEAR
cmd unequip player Data/item/equipment/rusty_axe.json
dump look.json          # look (player), party[].look, npcs[].look: slots, layers, drawn = paperdoll or spritesheet
```

He must be on the map or in the party. Look at him in both directions, idle, running, attacking, hit and killed.

## Rules

- Never edit `masks/` or any output png by hand: the next `segment` or `build` overwrites them.
- Never change the original spritesheet (but for `repack`). `base` + the default pieces must equal it pixel by pixel (`verify`).
- Run `build` and `verify` after every change of masks, anchors or recipes. Check for `verify` notes about colours that
  a recipe does not recolour.
- Few shades, dark outlines, no gradients, and no region that flickers between neighbouring frames.
- Judge by looking: `sheet --pairs` with loud items at zoom 5 or more, then play-test in the background. Look at each item
  alone, and at armor without the cape: the cape hides missing back plates.
- A deleted layer stays inside of every app that is already built, and is still drawn. So after deleting one, or making an item
  `default` for a character: `tools/playtest.sh build` cleans the test build, but in the user's copy (`build/`) the
  stale file must be removed by hand, or its resources copied anew.
- Art, masks and recipes belong in `Resources`, never in the public repo.
