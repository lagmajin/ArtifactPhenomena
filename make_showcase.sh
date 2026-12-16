#!/bin/bash
# Retain only the final movie. Intermediates are scoped to this run.
set -euo pipefail
cd "$(dirname "$0")"
target=${1:-build/movies/showcase.mp4}
if [[ -e "$target" || -L "$target" ]]; then
    echo "Output exists: $target" >&2
    exit 1
fi
make all
temp=$(mktemp -d "$PWD/build/showcase.XXXXXXXX")
trap 'rm -rf -- "$temp"' EXIT
export MOVIE_DIR="$temp"
export XDG_CACHE_HOME="$temp/cache"
mkdir -p "$XDG_CACHE_HOME"
convert -size 1920x1080 xc:black -font DejaVu-Sans-Bold -pointsize 230 \
    -gravity center -fill none -stroke white -strokewidth 2 \
    -annotate +0+0 'F R O S T' -depth 8 "$temp/title.pgm"
bash movie.sh crystal 1920 1080 180 60 0 "$temp/title.pgm"
for effect in crystal film arc cracks rust coffee reaction ink coil surface; do
    bash movie.sh "$effect" 1920 1080 300 60
    python3 check_alpha.py "$effect" 1920 1080 300 60
    unlink "$temp/$effect-1920x1080-0-300f-60fps.mov"
done
bash showcase.sh
python3 -B - <<'PY'
from verify_movies import Path, verify
from os import environ
verify(Path(environ["MOVIE_DIR"]) / "showcase.mp4", 1920, 1080, 3180, 60)
PY
mkdir -p "$(dirname "$target")"
# Refuse replacement even if another run completed while this one rendered.
ln -T "$temp/showcase.mp4" "$target"
