---
name: map-building
description: Design and build new maps for the game, or whole new areas - layout, terrain with matching collision, layered scenery, secrets, enemies, gates - and prove by playing that they work. Use whenever a task asks for a new map, a longer road, a bigger world, a dungeon or a secret area. For small changes to an existing map use tiled-map instead.
---

# Building new maps

Run from the repo root. `K=.claude/skills/map-building`

```
python3 $K/build.py SCRIPT.js Map/Area/Main.tmx --png out.png [--objects] [--overwrite]
python3 $K/probe.py WORKDIR SAVE ALIAS HEIGHT "x,row" STEP...    # climb a route with real keys
```

`example.js` is a complete small map (stairs, cave, pit, bridge, scenery). Copy it to a temporary folder to start.

**The main idea:** describe the ground once, as cells that are solid or not. `lib.js` paints the right edge,
corner and filling tiles and makes the collision lines from the same cells, so what you see is always what you
can stand on. Scenery is then stamped on top in whole pieces cut from the tileset pictures.

`--overwrite` rebuilds the whole map. If somebody has edited it in Tiled since, use `tiled-map` instead.

## Steps

1. **Look first.** Render the neighbouring maps (`tiled-map` render) and open the tileset PNGs with a 16 px grid
   drawn on top, numbered by column and row. Write down the rectangle of each piece you want: `x, y, w, h` in tiles.
2. **Plan on one line**, left to right: width and surface row of every section. Give each section one idea.
3. **Shape**: `ground`, `solid`, `carve`, `slope`, then `paint`, `collide`. Render and look.
4. **Scenery**, far to near. Render and look again, zoomed in. Fix hard cuts before adding anything else.
5. **Contents**: gates, chests, enemies, signs, lights.
6. **Connect**: gates on both sides, an alias in `Resources/Map/map_aliases.ini`, and any dialogue or quest text
   that describes the way.
7. **Prove it** (see below). Then commit in the `Resources` repo.

## Layout rules

The player's body is 12 x 40 px. The screen shows 600 x 300 px, only about 37 x 19 tiles, so every screenful needs
something to look at, and ground that is far below the path is never seen.

| Move | Limit | Design for |
|---|---|---|
| Jump | 3 rows up | 2 rows |
| Double jump | 6 rows up | 3, at most 4 rows |
| Gap with a double jump | about 7 tiles | 5 tiles or less |
| Walking | 112 px/s | 140 tiles = about 20 s |

- A cave or tunnel needs at least 4 free rows.
- **The main path is easy and always visible.** Everything hard is optional and has a reward.
- **Three heights:** the road, something below it, something above it. Let the player see a chest before they
  know how to get there.
- **Every pit has a way out on both sides**, unless it leads somewhere. Spikes do 20 damage, not 50.
- The road is walked in **both directions**, also by companions.
- A bridge is a platform, so crouch + jump drops through it. A good way to hide a cave.
- Make ledges 5 to 8 tiles wide. Narrower ones are annoying rather than hard.
- Keep enemies at least 15 tiles away from gates, and never on a landing spot. About one per screen.
- Change with the time of day: `shouldShowDuring*` on an Npc gives a place a different night.
- Move gradually between areas: the last trees of the forest stand on the first rocks of the mountains.

## What makes it look handmade

- **5 to 8 depth layers**, pale to dark: backdrop, far trees or hills, second far row, near trees, dark
  brambles or walls, rocks and bushes, ground, ledges, flowers. Most tilesets have a pale "far" variant of each piece.
- **Overlap** pieces instead of lining them up, with uneven spacing. Vary the pieces; don't repeat one within a screen.
- **Let pieces run behind the ground and out of the map.** A tree at `x = -5` looks better than one that just fits.
- **Cluster** the small things: a fence, a bush and two mushrooms together, then nothing for a while.
- **Ragged edges.** A cave's back wall ends in rough tiles (`backwall`), big rocks get a staggered outline, never a box.
- **Dark inside.** Deep rock is nearly plain black with few details. Detail everywhere looks like noise.
- **One landmark per area** (a ruin, a shrine, a broken bridge), so that people can say where they are.
- Something has to explain each place: posts under a bridge, rubble below a hole in the roof.

## Helpers in lib.js

Rows and columns are tiles from the top left. `r` is a **surface row**: the row of the ground tile to stand on.

| Call | |
|---|---|
| `STYLE = GREEN` or `ROCK` | the ground tiles: grass and soil (Riverside), rock (Crystal Mountains, set `ROCK.set` to the tileset's name) |
| `initSolid()` | call this first |
| `ground([[width, r], ...])` | the surface from left to right, must add up to the map's width |
| `solid(x, y, w, h)`, `carve(x, y, w, h)` | add or remove solid cells |
| `slope(x, lowRow, "up" or "down", kind)` | 2 rows over 4 tiles. `GREEN` kind `"b"`: 4 rows over 6. `ROCK` kind `"g"`: grassy |
| `paint(layer, topLayer, grassAt)` | draw it. `topLayer` gets the blades of grass, which overlap the row above |
| `collide()` | Ground and Wall lines, ceilings, and the map's sides |
| `stamp(layer, set, tx, ty, w, h, x, y, {flip, erase})` | a piece of a tileset. `erase` also clears where the piece is transparent |
| `put(layer, x, y, set, id)` | one tile, `id` null clears |
| `backwall(layer, x, y, w, h, set, c0, r0)` | a dark wall with ragged sides, from a 10 tile wide block |
| `ledge(layer, x, r, w, piece)`, `plat(px, r, widthPx)` | a one-way ledge, or only its collision |
| `portal(px, r, map, id)`, `chest(px, r, items)`, `npc(px, r, name, props)`, `anim(...)`, `trigger(px, py, w, h, props)` | objects, x in pixels |

For a new tileset, add a style: which columns hold the left, middle and right edges, the inner corners, the filling
and the slopes. Everything else stays the same.

The header's `tilesets` maps a name to an image below `Resources/`. A map may use the tilesets of several areas.

## Traps that cost time

- **One tileset per layer.** The game draws any other tiles in that layer wrong. `build.py` refuses to mix them.
  Two pieces that touch also need two layers, or the second one cuts a hole into the first.
- **A wrong `framesName` crashes the game** when the map loads. It's the part after the folder name: the frames
  `torch_short` in `fx/torch` are `short`. `build.py` checks this, the gates, and the item and character files.
- New files aren't copied into the app until the project is generated again (`cmake`), see the play-test notes.
- Chests, gates and triggers are saved by their number in the layer. After release, only append.
- Flying enemies don't really fly, they fall to the ground below.
- Maps below `Map/Riverside/` count as "in Riverside" for the story. Put wild places somewhere else.
- Use rewards that the player can't get yet: search the other maps' chests and the traders' goods first.
- Keep story texts in maps short, and don't tell the user what they say: they play the story themselves.

## Prove it

Looking right isn't enough. Test in muted copies (`tools/playtest.sh`), several at once:

1. **Every gate, both ways**: `probe.py ... gate X,ROW`. Look at where the player comes out.
2. **Every climb and every chest**: `probe.py ... "520,20" d520 g380 e j600,20`. One "OK" proves that it's possible;
   several misses mean that it's too tight, so widen the ledge.
3. **A walk from end to end in both directions**, with a companion following.
4. **Every sign and story text**, then save in the new map and load it again.
5. **Screenshots in the game**, by day and by night.

Misses are often the tester's fault: an enemy pushed the player, or the start was off the ledge. Walk right up to a chest's own x before `e`; 15 px away is already too far. To test only the
jumps, remove the enemies from the **test copy's** maps. Use a test save with lots of health for walking, and say
honestly that the difficulty is untested.

Report with pictures, and keep the build script: changing one number and rebuilding beats editing tiles.
