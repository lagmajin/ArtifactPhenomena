import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory


def render(*args, valid=True):
    proc = subprocess.run(['./build/render', *args], capture_output=True)
    if valid:
        assert proc.returncode == 0, proc.stderr
    else:
        assert proc.returncode == 1 and not proc.stdout
    return proc.stdout


with TemporaryDirectory() as folder:
    mask = Path(folder) / 'input.pgm'
    header = b'P5\n# test\n4 1\n255\n'
    mask.write_bytes(header + bytes([10, 35, 255, 0]))
    seq = render('crystal', '0', '2', '4', '1', '30', str(mask))
    initial = render('crystal', '0', '1', '4', '1', '30', str(mask))
    assert initial.split(b'ENDHDR\n')[1][3::4] == bytes([0, 0, 255, 0])
    assert seq == initial + render('crystal', '1', '1', '4', '1', '30', str(mask))
    render('film', '0', '1', '4', '1', '30', str(mask), valid=False)
    render('ink', '0', '1', '8', '1', '30', str(mask), valid=False)
    mask.write_bytes(header + b'xyz')
    render('reaction', '0', '1', '4', '1', '30', str(mask), valid=False)
    render('unknown', '1', valid=False)
    render('film', '-1', valid=False)
    render('film', '0', '1', '4', '1', '0', valid=False)
