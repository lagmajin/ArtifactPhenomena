"""Decode every frame, check timing, motion and transparency with FFmpeg."""
import json
import os
from pathlib import Path
import subprocess as sp


def verify(path, width, height, frames, fps):
    metadata = sp.check_output([
        'ffprobe', '-v', 'error', '-select_streams', 'v:0', '-show_streams',
        '-of', 'json', str(path)])
    stream = json.loads(metadata)['streams'][0]
    if (stream['width'], stream['height'], stream['avg_frame_rate']) != (width, height, f'{fps}/1'):
        raise ValueError(f'Unexpected format in {path}')
    alpha = path.suffix == '.mov'
    if alpha and stream['pix_fmt'] != 'argb':
        raise ValueError(f'Missing alpha in {path}')
    # A change in alpha alone must survive the lossless export.
    filt = ('alphaextract,' if alpha else '') + 'scale=160:90:flags=area,format=gray'
    pixels = sp.check_output([
        'ffmpeg', '-v', 'error', '-xerror', '-i', str(path),
        '-vf', filt, '-f', 'rawvideo', '-pix_fmt', 'gray', '-'])
    size = 160 * 90
    if len(pixels) != frames * size:
        raise ValueError(f'Unexpected frame count in {path}')
    if alpha and (min(pixels) >= max(pixels) or max(pixels) < 32):
        raise ValueError(f'Unexpected alpha range in {path}')
    unique = len({pixels[i:i+size] for i in range(0, len(pixels), size)})
    if unique < frames // 3:
        raise ValueError(f'Insufficient movement in {path} ({unique})')
    print(path.name, unique, 'distinct downsampled frames', flush=True)


if __name__ == '__main__':
    root = Path(os.environ.get('MOVIE_DIR', Path(__file__).parent / 'build' / 'movies'))
    for effect in 'crystal film arc cracks rust coffee reaction ink coil surface phase mycelium peel magnet cavitation leidenfrost sinter granular paper electromigration dendrite buckling spiral sandpile liesegang ferro3d leidenfrost3d cavitation3d granular3d peel3d sinter3d paper3d dendrite3d buckling3d mycelium3d electromigration3d granulardem bucklingmesh peelsim cavitationrp leidenfrostsim electromigrationsim magnetdem dendritehist myceliumhist sinterhist inkhist'.split():
        for ext in ('mov', 'mp4'):
            verify(root / f'{effect}-960x540-0-150f-30fps.{ext}', 960, 540, 150, 30)
    verify(root / 'overview.mp4', 1920, 1080, 150, 30)
