#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
source ./fonts.sh
font=$(dejavu_font DejaVuSans)
output=${MOVIE_DIR:-build/movies}
export XDG_CACHE_HOME="$output/cache"
mkdir -p "$XDG_CACHE_HOME"
inputs=()
filter=""
idx=0
for effect in crystal film arc cracks rust coffee reaction ink coil; do
    inputs+=(-i "$output/$effect-960x540-0-150f-30fps.mp4")
    crop=""
    case "$effect" in
        crystal) crop="crop=512:288," ;;
        ink) crop="crop=160:90," ;;
    esac
    filter+="[$idx:v]${crop}scale=640:360:flags=lanczos,drawtext=fontfile='$font':text='$effect':fontsize=20:fontcolor=white:box=1:boxcolor=black@0.64:boxborderw=7:x=18:y=16[v$idx];"
    idx=$((idx+1))
done
ffmpeg -n -nostdin -v error "${inputs[@]}" -filter_complex_threads 3 \
    -filter_complex "${filter}[v0][v1][v2][v3][v4][v5][v6][v7][v8]xstack=inputs=9:grid=3x3[v]" \
    -map '[v]' -c:v libx264 -crf 16 -pix_fmt yuv420p -movflags +faststart "$output/overview.mp4"
