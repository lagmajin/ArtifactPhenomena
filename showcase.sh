#!/bin/bash
# Assemble a single full-HD review movie from the 60 fps previews.
set -euo pipefail
cd "$(dirname "$0")"
source ./fonts.sh
dejavu_sans=$(dejavu_font DejaVuSans)
dejavu_sans_bold=$(dejavu_font DejaVuSans-Bold)
root=${MOVIE_DIR:-build/movies}
temp=$(mktemp -d "$PWD/build/reel.XXXXXXXX")
trap 'rm -rf -- "$temp"' EXIT
export XDG_CACHE_HOME="$temp"
inputs=()
filter=""
streams=""
i=0
add() {
    local file="$1" title="$2" tag="$3" crop="$4" duration="$5"
    local font=$dejavu_sans
    local bold=$dejavu_sans_bold
    local n
    n=$(printf '%02d' "$i")
    inputs+=(-i "$root/$file")
    filter+="[$i:v]${crop}scale=1920:1080:flags=lanczos,setsar=1,"
    filter+="drawbox=x=0:y=956:w=iw:h=124:color=0x060e18@0.89:t=fill,"
    filter+="drawbox=x=54:y=981:w=4:h=72:color=0x7de4da:t=fill,"
    filter+="drawtext=fontfile='$font':text='ARTIFACT  /  PHENOMENA     $n':fontsize=19:x=80:y=981:fontcolor=0x7de4da,"
    filter+="drawtext=fontfile='$bold':text='$title':fontsize=35:x=78:y=1016:fontcolor=white,"
    filter+="drawtext=fontfile='$font':text='$tag':fontsize=22:x=w-tw-60:y=1012:fontcolor=0xb3c7dc,"
    filter+="fade=in:s=0:n=12,fade=out:s=$((duration-12)):n=12[v$i];"
    streams+="[v$i]"
    i=$((i+1))
}
clip() { add "$1-1920x1080-0-300f-60fps.mp4" "$2" "$3" "${4:-}" 300; }
add crystal-mask-1920x1080-0-180f-60fps.mp4 'Frost lettering' 'Alpha mask' '' 180
clip crystal 'Crystal growth' 'Hexagonal lattice' 'crop=1152:648,'
clip arc 'Branching discharge' 'Stochastic growth'
clip cracks 'Desiccation cracks' 'Colliding fronts'
clip rust 'Corrosion' 'Arrival time field'
clip coffee 'Coffee ring' 'Radial pigment transport'
clip ink 'Ink absorption' 'Heterogeneous diffusion' 'crop=224:126,'
clip surface 'Marangoni flow' 'Surface tension gradient'
clip reaction 'Reaction diffusion' 'Gray-Scott model' 'crop=960:540,'
clip coil 'Viscous coiling' 'Constant flow rate'
clip film 'Thin film' 'Optical interference'
ffmpeg -v error -nostdin -n -filter_complex_threads 3 "${inputs[@]}" \
    -filter_complex "$filter${streams}concat=n=$i:v=1:a=0[v]" -map '[v]' \
    -c:v libx264 -preset medium -crf 16 -pix_fmt yuv420p -movflags +faststart "$root/showcase.mp4"
