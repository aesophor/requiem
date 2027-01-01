#!/usr/bin/env python3
"""Walk and jump through a map with real key presses, in a muted copy of the game.

probe.py WORKDIR SAVE MAP_ALIAS MAP_HEIGHT "x,row" STEP...     try a route, starting on surface `row` at pixel x
probe.py WORKDIR SAVE MAP_ALIAS MAP_HEIGHT gate X,ROW          walk to the gate at pixel x and press F

Steps: gX = walk to x | jX,ROW = double jump so that we land on ROW | dX = drop through the platform, then walk to x
       e = interact (chest, sign)
WORKDIR must be a folder of its own, outside the repo. PLAYTEST_APP selects the build, see tools/playtest.sh.
"""
import json, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
WORK, SAVE, ALIAS, HEIGHT = Path(sys.argv[1]).resolve(), sys.argv[2], sys.argv[3], int(sys.argv[4])
SPEED = 112  # px/s


def tool(*args, text=None):
    return subprocess.run([ROOT / "tools/playtest.sh", *map(str, args)], input=text, text=True, capture_output=True)


def send(*lines):
    r = tool("send", WORK, 60, text="\n".join(lines) + "\n")
    if r.returncode:
        sys.exit("the game failed:\n" + (r.stdout + r.stderr)[-1500:])


def state():
    send("dump d.json")
    d = json.loads((WORK / "d.json").read_text())
    if "x" not in d.get("player", {}):
        sys.exit("the player is dead or there is no game")
    return d, d["player"]["x"], d["player"]["y"]


def stand(row):  # y of the player's center when standing on a surface row
    return HEIGHT - row * 16 - 1 + 20


def go(x):
    for _ in range(14):
        dx = x - state()[1]
        if abs(dx) < 6:
            return
        send(f"hold {'RIGHT' if dx > 0 else 'LEFT'} {min(abs(dx) / SPEED, 1.5):.2f}", "wait 0.15")


def jump(x):
    dx = x - state()[1]
    key, t = ("RIGHT" if dx > 0 else "LEFT"), abs(dx) / SPEED
    if abs(dx) < 12:
        send("key ALT", "wait 0.2", "key ALT", "wait 1.1")
    elif abs(dx) > 55:
        send(f"keydown {key}", "key ALT", "wait 0.2", "key ALT", f"wait {max(t - .24, .02):.2f}", f"keyup {key}", "wait 0.6")
    else:
        send("key ALT", "wait 0.2", "key ALT", "wait 0.1", f"hold {key} {t * .65:.2f}", "wait 0.6")


def attempt(start, steps):
    x, row = map(int, start.split(","))
    send(f"cmd setpos player {x} {stand(row) + 2}", "hold RIGHT 0.04", "wait 0.6")
    for s in steps:
        if s == "e":
            send("key E", "wait 1")
        elif s[0] == "g":
            go(int(s[1:]))
        elif s[0] == "d":
            before = state()[2]
            send("keydown DOWN", "wait 0.15", "key ALT", "wait 0.1", "keyup DOWN", "wait 0.8")
            if before - state()[2] < 8:
                return f"{s}: didn't drop, is there a platform?"
            go(int(s[1:]))
        elif s[0] == "j":
            tx, trow = map(int, s[1:].split(","))
            jump(tx)
            _, px, py = state()
            if abs(py - stand(trow)) >= 8:
                return f"{s}: at {px:.0f},{py:.0f} instead of height {stand(trow)}"
    return None


r = tool("start", WORK, SAVE)
if r.returncode:
    sys.exit(r.stderr)
try:
    # Without a break the game misses the first key; so it does right after loading a map.
    send("wait 2", "key ENTER", "wait 2", "cmd setingametime 12 0 0", f"cmd loadgamemap {ALIAS} 2 2", "wait 4", "hold UP 0.3", "wait 0.3")
    if sys.argv[5] == "gate":
        x, row = map(int, sys.argv[6].split(","))
        send(f"cmd setpos player {x + (50 if x < 100 else -50)} {stand(row) + 2}", "wait 0.6")
        go(x)
        send("key F", "wait 2.2")
        d, px, py = state()
        print("now in", d["map"]["file"], round(px), round(py))
    else:
        for n in range(1, 5):
            error = attempt(sys.argv[5], sys.argv[6:])
            print(f"try {n}:", error or "OK")
            if not error:
                break
        d, px, py = state()
        print("ends at", round(px), round(py), "| on the ground:", [Path(i["json"]).stem for i in d["itemsOnGround"]])
    send("shot probe.png")
    print("picture:", WORK / "probe.png")
finally:
    tool("stop", WORK)
