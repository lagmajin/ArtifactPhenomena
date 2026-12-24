#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
make all
temporary=$(mktemp -d "$PWD/build/movie-test.XXXXXXXX")
trap 'rm -rf -- "$temporary"' EXIT
export MOVIE_DIR="$temporary"
for effect in crystal film arc cracks rust coffee reaction ink coil surface phase mycelium peel magnet cavitation leidenfrost sinter granular paper electromigration dendrite buckling spiral sandpile liesegang ferro3d leidenfrost3d cavitation3d granular3d peel3d sinter3d paper3d dendrite3d buckling3d mycelium3d electromigration3d granulardem bucklingmesh peelsim cavitationrp leidenfrostsim electromigrationsim magnetdem dendritehist myceliumhist sinterhist inkhist; do
    bash movie.sh "$effect"
done
bash reel.sh
python3 verify_movies.py

# Existing outputs must survive a duplicate job. A missing mask must not
# leave behind truncated containers or temporary directories.
before=$(sha256sum "$temporary/crystal-960x540-0-150f-30fps.mov")
if bash movie.sh crystal 2>/dev/null; then exit 1; fi
test "$before" = "$(sha256sum "$temporary/crystal-960x540-0-150f-30fps.mov")"
if bash movie.sh crystal 32 32 1 30 0 "$temporary/nonexistent.pgm" 2>/dev/null; then exit 1; fi
test -z "$(find "$temporary" -name 'encode.*' -o -name 'crystal-mask-*')"
