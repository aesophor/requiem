#!/bin/bash
# Play-tests the game without a keyboard, see Source/util/TestDriver.h.
# It never shows a window, takes the focus or makes a sound. The Mac's own audio isn't touched.
#
#   tools/playtest.sh build
#       Build the current source and Resources into build-test/. It never touches build/,
#       which has the player's own copy and saves. The first time takes several minutes.
#       Files that were deleted from Resources are deleted from the test build, too.
#   tools/playtest.sh start <workdir> [none|<save file>]
#       Copy the test build to <workdir>/requiem.app, launch the copy and print its PID.
#       The game saves to quicksave.vgs inside of the launched app, so neither the build
#       nor the player's own saves are ever written to. What the copy starts with:
#         (default)    the quicksave.vgs of the last run in <workdir>, or else that of the build
#         none         no quicksave.vgs
#         <save file>  a copy of this file
#       The copy is silent, since its Music and Sfx folders are deleted.
#   tools/playtest.sh send <workdir> [timeout sec, default 120] <<< "lines"
#       Execute the lines and print their results. Fails if any of them has failed.
#   tools/playtest.sh stop <workdir>
#       Quit the game (and kill the PID started above if it doesn't).
set -u

REPO="$(cd "$(dirname "$0")/.." && pwd)"
TEST_BUILD="$REPO/build-test"
# Set PLAYTEST_APP to launch a copy of another app bundle than the test build.
BUILT_APP="${PLAYTEST_APP:-$TEST_BUILD/bin/requiem/Debug/requiem.app}"
SAVE="Contents/Resources/quicksave.vgs"

die() {
  echo "playtest: $*" >&2
  exit 1
}

# Xcode copies the folders of Resources into the app, but never deletes a file there.
remove_stale_resources() {
  local src="$REPO/Resources" dst="$TEST_BUILD/bin/requiem/Debug/requiem.app/Contents/Resources" dir file count=0
  for dir in "$src"/*/; do
    dir="$(basename "$dir")"
    [ -d "$dst/$dir" ] || continue
    while IFS= read -r file; do
      [ -e "$src/$file" ] && continue
      command rm -f "$dst/$file" && count=$((count + 1))
    done < <(cd "$dst" && find "$dir" -type f ! -name "*.vgs" ! -name "*.log")
    # The game counts animations by their folders.
    find "$dst/$dir" -mindepth 1 -type d -empty -delete
  done
  echo "playtest: removed $count files that are no longer in Resources"
}

build() {
  local cmake log="$TEST_BUILD/build.log"
  cmake="$(command -v cmake || echo /opt/homebrew/bin/cmake)"
  mkdir -p "$TEST_BUILD"
  # Generate the project every time, or else new resource files would be missing.
  "$cmake" -G Xcode -S "$REPO" -B "$TEST_BUILD" > "$log" 2>&1 &&
    xcodebuild -project "$TEST_BUILD/requiem.xcodeproj" -scheme requiem build >> "$log" 2>&1 || {
      grep -E "error:|Error" "$log" | head -n 20 >&2
      die "the build has failed, see $log"
    }
  remove_stale_resources
  echo "$TEST_BUILD/bin/requiem/Debug/requiem.app"
}

is_running() {
  [ -s "$DIR/pid" ] || return 1
  # The PID may have been reused by another process.
  ps -p "$(cat "$DIR/pid")" -o command= 2>/dev/null | grep -qF "$DIR/requiem.app/Contents/MacOS/requiem"
}

report_exit() {
  echo "playtest: the game isn't running. The end of $DIR/game.log:" >&2
  tail -n 15 "$DIR/game.log" >&2
  if [ -s "$DIR/requiem.app/Contents/Resources/requiem.log" ]; then
    echo "playtest: it has crashed (requiem.log):" >&2
    cat "$DIR/requiem.app/Contents/Resources/requiem.log" >&2
  fi
}

start() {
  is_running && die "already running in $DIR, PID $(cat "$DIR/pid")"
  [ -d "$BUILT_APP" ] || die "no such build: $BUILT_APP (run: tools/playtest.sh build)"
  # Older builds open a window.
  grep -rqF REQUIEM_TEST_SHOW "$BUILT_APP/Contents/MacOS" ||
    die "this build is too old to run without a window (run: tools/playtest.sh build)"

  # Keep the save of the last run, but nothing else.
  if [ -d "$DIR/requiem.app" ]; then
    [ -f "$DIR/requiem.app/$SAVE" ] && cp -p "$DIR/requiem.app/$SAVE" "$DIR/last-quicksave.vgs"
    command rm -rf "$DIR/requiem.app"
  fi
  command rm -f "$DIR/cmd.txt" "$DIR/done.txt" "$DIR/pid"

  ditto "$BUILT_APP" "$DIR/requiem.app" || die "failed to copy the build"
  command rm -f "$DIR/requiem.app/Contents/Resources/requiem.log"
  # Play-tests are silent: the game skips audio files that don't exist.
  command rm -rf "$DIR/requiem.app/Contents/Resources/Music" "$DIR/requiem.app/Contents/Resources/Sfx"
  case "$1" in
    "") [ -f "$DIR/last-quicksave.vgs" ] && cp -p "$DIR/last-quicksave.vgs" "$DIR/requiem.app/$SAVE" ;;
    none) command rm -f "$DIR/requiem.app/$SAVE" ;;
    *) cp -p "$1" "$DIR/requiem.app/$SAVE" || die "failed to copy $1" ;;
  esac
  command rm -f "$DIR/last-quicksave.vgs"

  mkdir -p "$DIR/cwd"
  cd "$DIR/cwd" || exit 1
  REQUIEM_TEST_DIR="$DIR" nohup "$DIR/requiem.app/Contents/MacOS/requiem" > "$DIR/game.log" 2>&1 < /dev/null &
  echo $! > "$DIR/pid"

  send 30 <<< "wait 0.5" > /dev/null || die "the game doesn't respond"
  cat "$DIR/pid"
}

send() {
  is_running || { report_exit; return 1; }

  command rm -f "$DIR/done.txt"
  cat > "$DIR/cmd.txt.tmp"
  mv -f "$DIR/cmd.txt.tmp" "$DIR/cmd.txt"

  local deadline=$((SECONDS + $1))
  until [ -f "$DIR/done.txt" ]; do
    is_running || [ -f "$DIR/done.txt" ] || { report_exit; return 1; }
    [ $SECONDS -lt $deadline ] || { echo "playtest: no done.txt after $1 seconds" >&2; return 1; }
    sleep 0.1
  done
  cat "$DIR/done.txt"
  ! grep -q "^error: " "$DIR/done.txt"
}

stop() {
  is_running || { echo "playtest: not running"; return 0; }
  echo "quit" > "$DIR/cmd.txt.tmp"
  mv -f "$DIR/cmd.txt.tmp" "$DIR/cmd.txt"
  for _ in $(seq 50); do
    is_running || { echo "playtest: stopped"; return 0; }
    sleep 0.2
  done
  kill -9 "$(cat "$DIR/pid")"
  echo "playtest: it didn't quit, so it was killed"
}

[ "${1:-}" = build ] && { build; exit; }
[ $# -ge 2 ] || die "usage: build, or start|send|stop <workdir>, see the top of $0"
mkdir -p "$2" || exit 1
DIR="$(cd "$2" && pwd -P)"
case "$1" in
  start) start "${3:-}" ;;
  send) send "${3:-120}" ;;
  stop) stop ;;
  *) die "unknown subcommand: $1" ;;
esac
