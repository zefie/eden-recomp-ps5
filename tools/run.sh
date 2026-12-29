#!/bin/bash
# run.sh SECONDS OUTDIR [eden arguments...]: runs the Linux build without sound and with its own home folder.
# Saves run.log, threads.txt (the busiest threads every 5 s) and a picture every SHOT seconds (default 5).
P=$(cd "$(dirname "$0")/.." && pwd); T=$1; O=$2; shift 2; mkdir -p "$O/home"; O=$(cd "$O" && pwd); rm -f "$O"/shot*.png "$O"/threads.txt
export HOME=$O/home SDL_AUDIODRIVER=${SDL_AUDIODRIVER:-dummy} SDL_VIDEODRIVER=x11 DISPLAY=${DISPLAY:-:0} VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json
cd "$O" || exit 1
# A display of its own, so that no window shows up. SHOW=1 uses the real one.
if [ -z "$SHOW" ] && [ -x "$P/build/sysdeps/usr/bin/Xvfb" ]; then
  export DISPLAY=:$((100 + $$ % 800))
  # Unpacked from Debian's packages, not installed: its path to xkbcomp was changed to one relative to build/xvfb.
  (cd "$P/build/xvfb" && LD_LIBRARY_PATH=$P/build/sysdeps/usr/lib/x86_64-linux-gnu exec "$P/build/sysdeps/usr/bin/Xvfb" $DISPLAY -screen 0 1920x1080x24 -nolisten tcp -xkbdir "$P/build/sysdeps/usr/share/X11/xkb" > "$O/xvfb.log" 2>&1) &
  xvfb=$!; trap 'kill $xvfb 2>/dev/null' EXIT; sleep 1
fi
timeout -k 3 "$T" "${BIN:-$P/build/linux/eden}" --title.game_root="$P/game" --app.root="$O/home" --ui.fullscreen=false --ui.window_width=1280 --ui.window_height=720 "$@" > run.log 2>&1 &
p=$!; sleep 1; c=$(pgrep -P $p | head -1); n=0 s=0
while kill -0 "$c" 2>/dev/null; do
  sleep 1; s=$((s+1)); [ -d "/proc/$c" ] || break
  [ $((s % ${SHOT:-5})) = 0 ] || continue
  n=$((n+1))
  ps -L -o comm,pcpu,stat -p "$c" --sort=-pcpu | sed -n 2,7p | tr '\n' ';' >> threads.txt; echo >> threads.txt
  w=$(xwininfo -root -tree 2>/dev/null | grep -iE '"(eden|child of eden)' | grep -oE '0x[0-9a-f]+' | head -1)
  [ -z "$w" ] || timeout 5 import -silent -window "$w" "$(printf 'shot%03d.png' $n)" 2>/dev/null
done
wait $p; echo "exit $?"
