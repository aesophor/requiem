# Working on Requiem

## Work in the background

Do everything in the background, without interfering with the owner of this Mac. This includes coding, editing assets
and play-testing, and it applies to subagents too.

1. **Never show the game.** Play-test only with `tools/playtest.sh`: the game draws into a window that is never put on
   a screen, and it has no Dock icon and never takes the focus. Don't use `open`, don't start the binary yourself, and
   don't set `REQUIEM_TEST_SHOW=1` (it shows the window), unless the user asks to see or play the game.
2. **Never touch the Mac's audio.** The test game is silent by itself. Don't mute the Mac, change its volume or its
   output device.
3. **Don't use the real screen, keyboard or mouse.** No `screencapture`, no AppleScript key presses or clicks, and no
   opening Xcode, Tiled, Preview or Finder. Send keys with `playtest.sh send`, take pictures with its `shot` line, and
   edit maps with the `tiled-map` and `map-building` skills, which work without a window.
4. **Leave the user's own copy alone.** `build/` is the copy that the user plays, and the saves are inside it. Build
   tests into `build-test/` instead. Update `build/` only when the user wants the new version, and never while the
   game is running (`pgrep -x requiem` also finds test copies, so look at the path with `ps`).
5. **Clean up.** Stop every test copy that you have started, and only those.

## Play-testing

```shell
tools/playtest.sh build                      # builds build-test/; again after every change, new assets included
tools/playtest.sh start <workdir> [none|<save.vgs>]
tools/playtest.sh send <workdir> <<'EOF'
key ENTER
wait 4
window
shot menu.png
dump state.json
EOF
tools/playtest.sh stop <workdir>
```

- Use a workdir outside the repo. Each one has its own copy of the game and its own saves, so several can run at once.
- All lines that `send` understands are listed in `handlers` in `Source/util/TestDriver.cc`. Relative paths are inside
  the workdir. Look at the screenshots with the Read tool.
- `window` must say `shown=0 focused=0 appActive=0`. If not, stop it and fix that first.
- In the main menu, `key ENTER` loads the save. Keys are ignored for a few seconds after a map has loaded, so wait.
- After `cmd setpos <character json> <x> <y>`, send `hold RIGHT 0.04`, or else the player hangs in the air.
- Check the data files with `python3 tools/check_data.py`.

## When the user wants to play

Only when asked ("open", "run"): build with `xcodebuild -project build/requiem.xcodeproj -scheme requiem build`, then
`open build/bin/requiem/Debug/requiem.app`. This one has a window and sound. Run
`cmake -S . -B build` first if there are new resource files.

## Git

- `Resources` is a private submodule and this repo is public. Never put story texts, assets, saves, secrets or personal
  paths into this repo. Push `Resources` first, then this repo.
- Commit on `master`. Don't commit while subagents are still changing files.
