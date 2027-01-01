#!/bin/bash
# Play-tests the game without a keyboard, see Source/util/TestDriver.h.
#
#   tools/playtest.sh start <workdir> [none|<save file>]
#       Copy the latest build to <workdir>/requiem.app, launch the copy and print its PID.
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

# Set PLAYTEST_APP to launch a copy of another app bundle than the latest build.
BUILT_APP="${PLAYTEST_APP:-$(cd "$(dirname "$0")/.." && pwd)/build/bin/requiem/Debug/requiem.app}"
SAVE="Contents/Resources/quicksave.vgs"

die() {
  echo "playtest: $*" >&2
  exit 1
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
  [ -d "$BUILT_APP" ] || die "no such build: $BUILT_APP"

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
  REQUIEM_TEST_DIR="$DIR" REQUIEM_TEST_MUTE=1 nohup "$DIR/requiem.app/Contents/MacOS/requiem" > "$DIR/game.log" 2>&1 < /dev/null &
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

[ $# -ge 2 ] || die "usage: start|send|stop <workdir>, see the top of $0"
mkdir -p "$2" || exit 1
DIR="$(cd "$2" && pwd -P)"
case "$1" in
  start) start "${3:-}" ;;
  send) send "${3:-120}" ;;
  stop) stop ;;
  *) die "unknown subcommand: $1" ;;
esac
