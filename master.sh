#!/bin/bash
# Render display copies at native 4K, with a solid background.
set -euo pipefail
cd "$(dirname "$0")"
effect=${1:?effect}
frames=${2:?frames}
fps=${3:-30}
first=${4:-0}
case "$effect" in
    crystal|reaction|film|surface) ;;
    *) exit 2 ;;
esac
mkdir -p build/masters
target="build/masters/$effect-2160p-$first-${frames}f-${fps}fps.mp4"
if [[ -e "$target" || -L "$target" ]]; then
    echo "Output exists: $target" >&2
    exit 1
fi
work=$(mktemp -d "build/masters/encode.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
file="$work/render.mp4"
./build/render "$effect" "$first" "$frames" 3840 2160 "$fps" |
ffmpeg -n -nostdin -v error -f image2pipe -framerate "$fps" -c:v pam -i pipe:0 \
    -f lavfi -i "color=c=0x09131f:s=3840x2160:r=$fps" \
    -filter_complex '[1:v][0:v]overlay=shortest=1:format=rgb,format=yuv420p[preview]' \
    -map '[preview]' -c:v libx264 -preset fast -crf 16 -movflags +faststart "$file"
test "$(ffprobe -v error -count_frames -select_streams v:0 -show_entries stream=nb_read_frames -of csv=p=0 "$file")" = "$frames"
ln -T "$file" "$target"
echo "verified $target"
