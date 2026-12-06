#!/usr/bin/env bash
# Runs the standalone under Xvfb (software OpenGL), clicks through the interface with xdotool and saves
# screenshots into $OUT. Edit the "shot" calls below to change what is captured.
# Usage: shoot.sh <standalone binary> <output dir>
set -u
BIN="$1"; OUT="$2"; mkdir -p "$OUT"
export LIBGL_ALWAYS_SOFTWARE=1 MESA_GL_VERSION_OVERRIDE=4.5 MESA_GLSL_VERSION_OVERRIDE=450
W=1600; H=1000
"$BIN" > "$OUT/run.log" 2>&1 &
APP=$!
sleep 25
WIN=$(xdotool search --onlyvisible --name "." 2>/dev/null | tail -n +1 | head -20 | tr '\n' ' ')
echo "windows: $WIN" >> "$OUT/run.log"
xdotool search --onlyvisible --name "." getwindowname %@ >> "$OUT/run.log" 2>&1
# Move/resize the main window to fill the screen.
MAIN=$(xdotool search --onlyvisible --class "VialFX" 2>/dev/null | head -1)
[ -z "$MAIN" ] && MAIN=$(xdotool search --onlyvisible --name "VialFX" 2>/dev/null | head -1)
echo "main window: $MAIN" >> "$OUT/run.log"
if [ -n "$MAIN" ]; then xdotool windowmove "$MAIN" 0 0; xdotool windowsize "$MAIN" $W $H; fi
sleep 6
shot() { sleep "${2:-3}"; import -window root "$OUT/$1.png"; }
click() { xdotool mousemove "$1" "$2"; sleep 0.3; xdotool click 1; }
shot 00-startup 2
# Probe grid of clicks is added here once the layout is known.
[ -f "$(dirname "$0")/shots.inc.sh" ] && source "$(dirname "$0")/shots.inc.sh"
kill $APP 2>/dev/null
