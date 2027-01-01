---
name: paperdoll
description: Draw equipped items (weapon, headgear, armor, gauntlets, boots, cape) on a character's sprites in the game world. Use whenever a task adds a new equipment item that should be visible on the character, changes how an equipped item looks, fixes a wrong pixel region, hat or weapon position in an animation, or gives another character (NPC) a paperdoll.
---

# Paperdoll: visible equipment

The game keeps one sprite per character. When the equipment changes, it puts layer images over each other into one
spritesheet (`Source/character/Paperdoll.cc`). `tools/paperdoll.py` (python3 + Pillow) draws those layers from masks
and recipes. Everything but the tool is in the private `Resources` submodule.

```
Texture/character/<c>/spritesheet.png, .plist    the original art. Never changed by this.
Texture/character/<c>/paperdoll/                 OUTPUT: base.png, <slot>.png, <slot>_back.png
Texture/character/<c>/paperdoll/src/             config.json, overrides/, anchors/ (by hand), masks/ (output)
Texture/item/equipment/<item>/paperdoll.json     the recipe (by hand)
Texture/item/equipment/<item>/paperdoll/<c>.png  OUTPUT, and <c>_back.png for the part behind the body
```

Slots: `weapon headgear armor gauntlets boots cape`. An empty slot shows the character's own clothes.

```
T=tools/paperdoll.py
python3 $T sheet <c> -o out.png --items a,b [--anims idle,running] [--zoom 5] [--pairs]   # look; writes no layers
python3 $T sheet <c> -o folder --all-items                                                # one picture per item
python3 $T build [<c>] [--items a,b]      # write the layers; without --items also the body and the default pieces
python3 $T verify <c>                     # must end with "0 errors"
python3 $T dump <c> idle/0 --labels       # a frame as text with coordinates, palette letters and regions
```

`python3 $T -h` and the docstrings of `segment`, `find_anchors`, `recolor`, `draw_weapon` and `draw_headgear` list
every key.

## Add a new item

1. The item needs its data json and a folder with `icon.png`. Enlarge the icon and take its colours.
2. Write the recipe. For a quick start: `new <c> <item> --slot armor` (lays the icon's ramp over the character's
   colours) or `new <c> <item> --like <other item>` (weapons and headgear).
3. `sheet` in all animations, together with other items too, look at it enlarged, change the recipe, repeat.
4. `build --items <item>`, then `verify <c>`.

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
- `"torso": {"tones": [...], "belt": [...], "shoulders": [...]}` is the older, simpler way (stripes).

**Weapons** are drawn from the hand to the tip in every frame, lengths in pixels:

```json
{"slot": "weapon", "length": 19, "point": 4, "grip": 3, "bands": ["#b3b3b3", "#f0f0f0", "#848484"],
 "outline": "#252525", "guard": {"half": 3, "light": "#b3b3b3", "color": "#4a4a4a"}}
```

- `bands` are the colours across the blade or shaft. `"thicken": false` keeps a thin shaft thin on diagonals.
- `head` puts an axe or hammer head on it: `at` (distance from the hand), `offset`, `rows` (one per pixel along the
  shaft, characters going outwards), `colors`, and `small` for frames where the weapon points at the viewer.
- `{"slot": "weapon", "baked": true, "map": {...}, "guard": {...}}` keeps the painted weapon in other colours.

**Headgear** is a small text drawing that looks right; `at` is the spot on the top of the skull:

```json
{"slot": "headgear", "at": [2, 1], "colors": {"#": "#000000", "m": "#3b3643"},
 "rows": [".###.", "#mmm#", "#####"], "views": {"back": {"at": [2, 1], "rows": [".###.", "#mmm#", "#####"]}}}
```

- Mirroring, quarter turns and small tilts are made from it. `views` holds more drawings: `away` (the face is turned
  from us), `back`, and a tilt such as `front@20` if the automatic one is not good enough.
- Layers can only add pixels. Headgear must be big enough to cover the hair it should hide.

Extras for one character go in `"characters": {"<c>": {...}}`, for one frame in `"anchors": {"<anim>/<n>": {...}}`.

## Fix a character, or add one

1. New character: `init <c>` writes `src/config.json` with every colour. Give each one its class (see `heuristic`),
   set `weaponLength`, `shin`, `skull` and `face`. The guesses fit a longhaired hero in a coat: expect more handwork.
2. `segment <c> --anims <a>` writes the masks. Look at `masks <c> -o m.png --anims <a>`.
3. Correct them in `src/overrides/<anim>.json`, run `segment` again, and repeat:
   `{"3": [{"to": "boots", "from": ["body"], "rect": [50, 70, 60, 84]}]}`. Get one idle, one running and one attack
   animation perfect first and list them in `trusted`: the others then learn from them.
4. Place weapons and heads in `src/anchors/<anim>.json`:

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
   - a frame that is a glowing, faded or outlined copy of another frame needs no masks of its own:

```json
{"9": {"glow": {"shape": 0, "rings": ["#ffffff", "#ed000072"], "weapon": [73, 45, 95, 62], "fade": 0.7255}}}
```

     `shape` = the frame that it copies (masks, hat and weapon come from there), `rings` = colours of the 1 px glow from
     the inside out, `weapon` = the rect where the glow belongs to the weapon (the headgear carries the rest), `fade` =
     how white it is (1 = silhouette), `"hollow": true` = only the rings. The glow then goes around what is worn.
5. `build <c>`, `verify <c>`, and `sheet --all-items` over all animations.

A sheet with trimmed frames works, but pixels outside of the trimmed frame are lost (`build` tells how many): long
weapons and tall hats need an untrimmed sheet.

## Rules

- Never edit `masks/` or any output png by hand: the next `segment` or `build` overwrites them.
- Never change the original spritesheet. `base` + the default pieces must equal it pixel by pixel (`verify`).
- Run `build` and `verify` after every change of masks, anchors or recipes. Check for `verify` notes about colours that
  a recipe does not recolour.
- Few shades, dark outlines, no gradients, and no region that flickers between neighbouring frames.
- Judge by looking: `sheet --pairs` with loud items at zoom 5 or more, then play-test in the background.
- Art, masks and recipes belong in `Resources`, never in the public repo.
