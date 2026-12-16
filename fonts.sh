#!/bin/bash
# Locate a DejaVu TrueType file, ready to embed as fontfile='<path>'.
# drawtext needs a real TTF: a fontconfig alias can resolve to a 1bpp font.
# On MSYS2, native ffmpeg cannot open POSIX paths and splits on the drive
# colon, so the returned path uses backslashes converted to slashes with the
# colon escaped (W\:/msys64/...).
dejavu_font() {
    local name=$1 candidate path
    for candidate in \
        "/usr/share/fonts/truetype/dejavu/$name.ttf" \
        "/ucrt64/share/fonts/TTF/$name.ttf" \
        "/mingw64/share/fonts/TTF/$name.ttf"; do
        if [[ -f $candidate ]]; then
            path=$candidate
            if command -v cygpath >/dev/null 2>&1; then
                path=$(cygpath -w "$candidate")
                path=${path//\\//}
                path=${path/:/\\:}
            fi
            echo "$path"
            return 0
        fi
    done
    echo "DejaVu font not found: $name" >&2
    return 1
}
