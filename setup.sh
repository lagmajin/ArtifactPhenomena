#!/bin/sh
set -eu
cd /workspace/ArtifactPhenomena
mkdir -p /workspace/deps
file=/workspace/deps/libtbb-dev_2022.1.0-1+deb13u1_amd64.deb
curl -fsSL "https://deb.debian.org/debian/pool/main/o/onetbb/${file##*/}" -o "$file"
echo "1ccef2f481992df5e632c2dbfe3e7da2124061b76cb81dcc952dae2c6f28021b  $file" | sha256sum -c -
dpkg-deb -x "$file" /workspace/deps
make check
