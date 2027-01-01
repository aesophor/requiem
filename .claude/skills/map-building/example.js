/* {
 "size": [60, 30],
 "properties": {"locationName": "Example", "ambientLightLevelDay": 1, "ambientLightLevelNight": 0.4,
                "parallaxBackground": "Map/Parallax/Ballaeter", "bgm": ""},
 "tilesets": {"MainLevBuild": "Map/Riverside/Resources/MainLevBuild.png",
              "Decoratives": "Map/Riverside/Resources/Decoratives.png",
              "background_day4A": "Map/Riverside/Resources/background_day4A.png"},
 "layers": ["Background1", "TreeFar", "TreeNear", "CaveBack", "Bushes", "Bridge", "GroundLower", "GroundMid",
            "GroundUpper", "Decoration", "Flowers"]
} */
STYLE = GREEN;
initSolid();
const M = "MainLevBuild", D = "Decoratives";

// 1. Shape: [width, surface row] from left to right, then holes, then stairs
ground([[14, 22], [4, 22], [14, 20], [10, 26], [18, 20]]);
carve(22, 23, 10, 3);                       // a cave under the hill, open to the pit
slope(14, 22, "up");
paint("GroundLower", "GroundMid");
collide();

// 2. Far to near
stamp("Background1", "background_day4A", 0, 0, 40, 30, 0, 0); stamp("Background1", "background_day4A", 0, 0, 20, 30, 40, 0);
const tree = (layer, x, r, far) => stamp(layer, D, 0, far ? 20 : 0, 16, 20, x, r - 20);
tree("TreeFar", 20, 21, true); tree("TreeFar", 42, 21, true); tree("TreeNear", -4, 22); tree("TreeNear", 46, 20);
backwall("CaveBack", 21, 22, 13, 4, M, 0, 49);
stamp("Bushes", D, 0, 40, 11, 6, 3, 16);

// 3. A bridge over the pit that one can drop through, and the way back up
for (let i = 0; i < 12; i++) put("Bridge", 31 + i, 20, M, 8 * 64 + (i === 0 ? 53 : i === 11 ? 60 : 54 + i % 2));
plat(31 * 16, 20, 12 * 16);
ledge("GroundUpper", 37, 23, 5, { x: 16, y: 23, w: 8, h: 3, e: 2 });
stamp("Decoration", M, 52, 14, 6, 2, 46, 18); stamp("Flowers", D, 64, 40, 2, 2, 9, 20); stamp("Flowers", D, 70, 42, 2, 2, 26, 24);

// 4. What's in it
portal(8, 22, "Map/Riverside/ExteriorEast1.tmx", 0);
anim(19, 22 * 16 - 39, "Texture/fx/portal", "white", 10, true);
npc(600, 26, "slime");
chest(370, 26, ["Data/item/misc/gold_coin.json 10"]);
