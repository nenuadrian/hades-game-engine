#!/usr/bin/env bash
# Regenerates the screenshots and the homepage animation in docs/assets by
# running the editor through docs/media/tour.json on a copy of the Ember Keeper
# example. It needs a built editor (./build/Hades by default) and ffmpeg, and
# it opens a window for about a minute while the tour plays.
#
#   scripts/capture_docs_media.sh [path/to/Hades]
set -euo pipefail

repo="$(cd "$(dirname "$0")/.." && pwd)"
editor="${1:-$repo/build/Hades}"
assets="$repo/docs/assets"

command -v ffmpeg >/dev/null || { echo "ffmpeg is needed to encode the images" >&2; exit 1; }
[ -x "$editor" ] || { echo "no editor at $editor, build it first" >&2; exit 1; }

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

# The editor saves worlds and layout on exit, so the tour runs on a copy and
# the example in the repository stays untouched.
cp -R "$repo/examples/ember-keeper" "$work/ember-keeper"
sed "s|@WORKSPACE@|$work/ember-keeper|" "$repo/docs/media/tour.json" > "$work/tour.json"

"$editor" --tour "$work/tour.json" --capture-dir "$work/capture"

capture="$work/capture"
ffmpeg -loglevel error -y -i "$capture/editor.bmp" "$assets/editor.png"
ffmpeg -loglevel error -y -i "$capture/blueprints.bmp" "$assets/blueprints.png"
# The game UI shot keeps the World panel, where the Game View draws the HUD.
ffmpeg -loglevel error -y -i "$capture/game-ui.bmp" -vf "crop=820:582:354:90" "$assets/game-ui.png"

# The tour records every other frame of a 30 fps run, so reading the frames at
# 15 fps plays them back in real time, and resampling to 12 fps at 800 pixels
# wide with one 128-colour palette keeps the GIF near 5 MB.
ffmpeg -loglevel error -y -framerate 15 -i "$capture/tour/%05d.bmp" \
  -vf "fps=12,scale=800:-1:flags=lanczos,split[a][b];[a]palettegen=max_colors=128:stats_mode=diff[p];[b][p]paletteuse=dither=none:diff_mode=rectangle" \
  "$assets/hades-tour.gif"

ls -la "$assets/editor.png" "$assets/blueprints.png" "$assets/game-ui.png" "$assets/hades-tour.gif"
