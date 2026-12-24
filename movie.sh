#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
effect=${1:?effect required}
width=${2:-960}
height=${3:-540}
frames=${4:-150}
fps=${5:-30}
first=${6:-0}
mask=()
label=""
if [[ $# -eq 7 ]]; then
    mask=("$7")
    label="-mask"
fi
case "$effect" in
    coffee) bg=0xf5eddc ;;
    cracks) bg=0xd8b48a ;;
    rust) bg=0x95a6ae ;;
    crystal|ink|reaction|arc|film|coil|surface|phase|mycelium|peel|magnet|cavitation|leidenfrost|sinter|granular|paper|electromigration|dendrite|buckling|spiral|sandpile|liesegang|ferro3d|leidenfrost3d|cavitation3d|granular3d|peel3d|sinter3d|paper3d|dendrite3d|buckling3d|mycelium3d|electromigration3d|granulardem|bucklingmesh|peelsim|cavitationrp|leidenfrostsim|electromigrationsim|magnetdem|dendritehist|myceliumhist|sinterhist|inkhist) bg=0x09131f ;;
    *) exit 2 ;;
esac
output=${MOVIE_DIR:-build/movies}
mkdir -p "$output"
target="$output/$effect$label-${width}x$height-$first-${frames}f-${fps}fps"
for suffix in mp4 mov; do
    if [[ -e "$target.$suffix" || -L "$target.$suffix" ]]; then
        echo "Output exists: $target.$suffix" >&2
        exit 1
    fi
done
work=$(mktemp -d "$output/encode.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
base="$work/render"
./build/render "$effect" "$first" "$frames" "$width" "$height" "$fps" "${mask[@]}" |
ffmpeg -nostdin -v error -n -f image2pipe -framerate "$fps" -c:v pam -i pipe:0 \
    -f lavfi -i "color=c=$bg:s=${width}x$height:r=$fps" \
    -filter_complex '[0:v]split[raw][fg];[1:v][fg]overlay=shortest=1:format=rgb,format=yuv420p[preview]' \
    -map '[raw]' -c:v qtrle -pix_fmt argb "$base.mov" \
    -map '[preview]' -c:v libx264 -preset veryfast -crf 16 -movflags +faststart "$base.mp4"
for file in "$base.mov" "$base.mp4"; do
    actual=$(ffprobe -v error -count_frames -select_streams v:0 -show_entries stream=nb_read_frames -of csv=p=0 "$file")
    test "$actual" = "$frames"
done
for suffix in mov mp4; do
    ln -T "$base.$suffix" "$target.$suffix"
    echo "$target.$suffix ($frames frames)"
done
