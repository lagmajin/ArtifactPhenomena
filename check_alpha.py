"""Compare the straight RGBA delivered by the CLI to a lossless MOV."""
import argparse
import os
from pathlib import Path
import subprocess as sp
from hashlib import sha256


def checksum(cmd):
    digest = sha256()
    length = 0
    with sp.Popen(cmd, stdout=sp.PIPE) as proc:
        while data := proc.stdout.read(1024 * 1024):
            digest.update(data)
            length += len(data)
        if proc.wait():
            raise RuntimeError(f'Failed to generate raw frames: {cmd}')
    return digest.hexdigest(), length


def check(effect, width, height, frames, fps):
    path = Path(os.environ.get('MOVIE_DIR', 'build/movies')) / f'{effect}-{width}x{height}-0-{frames}f-{fps}fps.mov'
    # Independent CLI render streamed through PAM decoding.
    source = ['./build/render', effect, '0', str(frames), str(width), str(height), str(fps)]
    ffmpeg = ['ffmpeg', '-v', 'error', '-xerror']
    raw = ['-f', 'rawvideo', '-pix_fmt', 'rgba', '-']
    with sp.Popen(source, stdout=sp.PIPE) as render:
        with sp.Popen(ffmpeg+['-f','image2pipe','-c:v','pam','-i','-']+raw,
                      stdin=render.stdout, stdout=sp.PIPE) as decoder:
            render.stdout.close()
            expected = sha256()
            while block := decoder.stdout.read(1024 * 1024):
                expected.update(block)
            if decoder.wait() or render.wait():
                raise RuntimeError('PAM render failed')
    result, length = checksum(ffmpeg + ['-i', str(path)] + raw)
    if length != width * height * frames * 4 or result != expected.hexdigest():
        raise ValueError(f'RGBA mismatch in {path}')
    print(f'{path.name}: {length} bytes, SHA256 {result}', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('effect')
    parser.add_argument('width', type=int)
    parser.add_argument('height', type=int)
    parser.add_argument('frames', type=int)
    parser.add_argument('fps', type=int)
    check(**vars(parser.parse_args()))
