---
name: tiled-map
description: Inspect, edit, render and restore the game's Tiled .tmx maps from the command line. Use whenever a task reads or changes a map in Resources/Map - tiles, collision lines, platforms, portals, triggers, NPCs, chests, lights, map properties.
---

# Editing requiem maps

Run from the repo root. Never edit `.tmx` files by hand or with sed; use this tool.

```
T=.claude/skills/tiled-map/tiledmap.py
python3 $T inspect MAP                                   # size, tilesets, layers
python3 $T inspect MAP --layer NAME                      # objects, or the most used tiles
python3 $T inspect MAP --layer NAME --region X,Y,W,H     # tiles as tileset:id (/H /V /D = flips)
python3 $T render MAP out.png [--region X,Y,W,H] [--scale N] [--only LAYER]... [--objects]
python3 $T edit MAP script.js [--dry-run]
python3 $T restore MAP BACKUP                            # also saves the current version first
```

## Workflow

1. `inspect` the map and `render` the area; look at the PNG.
2. Write the edit script and the PNGs to a temporary folder outside the repo.
3. Run `edit --dry-run` and check that the listed changes are exactly the intended ones.
4. Run `edit`. It backs up the map to `backups/` in this folder, then replaces the map.
5. `render` the same area again and compare. Tell the user what changed and the backup path.

If the user has the map open in Tiled with unsaved changes, ask them to save or close it first.

## Edit scripts

Plain JavaScript run by Tiled. `map` is the open TileMap (any Tiled scripting API works on it).
If the script throws, nothing is written. Do not save the map yourself.

```js
const grass = tile("MainLevBuild", 68);
setTile("GroundLower", 10, 4, grass);
fill("GroundLower", 10, 5, 8, 2, grass);              // x, y, w, h; null erases
copyRect("HouseNear", 40, 8, 6, 5, "HouseNear", 60, 8); // copies empty cells too
addObject("Platform", {x: 160, y: 64, width: 48, height: 8});
addObject("Ground", {x: 0, y: 400, points: [[0, 0], [320, 0], [400, 40]]});
object("Npcs", 42).x += 16;                           // by object id
object("Portal", 180).setProperty("isLocked", true);
map.setProperty("bgm", "Music/Breeze.mp3");
```

- Tile coordinates are cells; object coordinates are pixels. y grows downwards.
- Tile and object layers can share a name (`Ground`): `tileLayer(name)` / `objectLayer(name)`.
- Copying existing regions of the same map usually looks better than placing single tiles.
- Visible tiles have no collision. Solid ground needs `Ground`/`Wall`/`Platform` objects as well.

## What the game reads (Source/map/GameMap.cc)

| Object layer | Shape | Required properties |
|---|---|---|
| Ground, Wall, PivotMarker | polyline | |
| Platform | rectangle | |
| Portal | rectangle | destMap, destPortalID, willInteractOnContact, shouldAdjustOffsetX, isLocked |
| Trigger | rectangle | cmds, canBeTriggeredOnlyOnce, canBeTriggeredOnlyByPlayer, shouldBlockWhileInBossFight, controlHintText, damage |
| Npcs | point | json (optional: isFacingRight, spawnCondition, shouldShowDuring{Dawn,Day,Dusk,Night}, routineBeginHour + routineEndHour + routineCondition: the hours that replace shouldShowDuring* while the condition holds) |
| Chest | point | items |
| AnimatedObjects | point | textureResDir, framesName, frameInterval (optional: flipped, zOrder, spawnCondition: only visible while it holds) |
| LightSources | point | (optional: spawnCondition: only lit while it holds) |
| Player | point | |

- Portals, triggers and chests are identified by their index in the layer. `destPortalID` is the
  index of a portal in the destination map, and save data stores these indexes too. Only append;
  never remove or reorder them. Portals come in pairs: add one on each side.
- `edit` refuses changes that break these rules. Use `--force` only if the user agrees.
- `destMap` is relative to `Resources/`. New maps may need an alias in `Resources/Map/map_aliases.ini`.
- `Resources` is a separate git repo: commit map changes there.
