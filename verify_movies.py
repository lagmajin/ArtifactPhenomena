"""Decode every frame, check timing, motion and transparency with FFmpeg."""
import json
import os
from pathlib import Path
import subprocess as sp


def temporal_stats(pixels, size, frames):
    changes = []
    longest_run = run = 1 if frames else 0
    previous = pixels[:size]
    for i in range(1, frames):
        current = pixels[i*size:(i+1)*size]
        difference = sum(abs(a-b) for a, b in zip(previous, current)) / size
        changes.append(difference)
        if difference == 0:
            run += 1
            longest_run = max(longest_run, run)
        else:
            run = 1
        previous = current
    return (sum(changes) / len(changes) if changes else 0.0,
            max(changes, default=0.0), longest_run)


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
    mean_change, max_change, longest_run = temporal_stats(pixels, size, frames)
    print(f'{path.name}: {unique} distinct frames, adjacent mean abs diff '
          f'{mean_change:.3f}/255, max {max_change:.3f}/255, '
          f'longest identical run {longest_run} frames', flush=True)


if __name__ == '__main__':
    root = Path(os.environ.get('MOVIE_DIR', Path(__file__).parent / 'build' / 'movies'))
    for effect in 'crystal film arc cracks rust coffee reaction ink coil surface phase mycelium peel magnet cavitation leidenfrost sinter granular paper electromigration dendrite buckling spiral sandpile liesegang ferro3d leidenfrost3d cavitation3d granular3d peel3d sinter3d paper3d dendrite3d buckling3d mycelium3d electromigration3d granulardem bucklingmesh peelsim cavitationrp leidenfrostsim electromigrationsim magnetdem dendritehist myceliumhist sinterhist inkhist'.split():
        for ext in ('mov', 'mp4'):
            verify(root / f'{effect}-960x540-0-150f-30fps.{ext}', 960, 540, 150, 30)
    verify(root / 'overview.mp4', 1920, 1080, 150, 30)
