"""Offline OS 5 installer tests. All ROM and ZIP data here are synthetic."""
from pathlib import Path
import io
import struct
import subprocess
import sys
import tempfile
import zipfile

exe = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    fixtures = root / 'fixtures'
    fixtures.mkdir()
    roms, discs = [], []

    def archive(items):
        out = io.BytesIO()
        with zipfile.ZipFile(out, 'w') as z:
            for path, data in items:
                entry = zipfile.ZipInfo(path)
                entry.extra = struct.pack('<HH4sIIII', 0x4341, 20, b'ARC0', 0xffffeb00, 0, 3, 0)
                z.writestr(entry, data, compress_type=zipfile.ZIP_DEFLATED if data else 0)
        return out.getvalue()

    files = [('HardDisc4/', b''), ('HardDisc4/!Boot/', b''), ('HardDisc4/!Boot/!Run', b'Boot')]
    files.extend(('HardDisc4/File' + str(i), bytes([i])) for i in range(30))
    for minor, stem in [(30, 'IOMD-Soft'), (42, 'IOMD-Soft'), (43, 'IOMDHALDev')]:
        rom = f'{stem}.5.{minor}.zip'
        hd = 'HardDisc4.zip' if minor == 43 else f'HardDisc4.5.{minor}.zip'
        roms.append(f'<a href="/zipfiles/platform/riscpc/{rom}?1234">')
        discs.append(f'<a href="/zipfiles/platform/common/{hd}">')
        data = (b'\x38\xf0\x9f\xe5' + f'RISC OS 5.{minor}'.encode()).ljust(4 * 1024 * 1024, b'\0')
        (fixtures / rom).write_bytes(archive([('soft/!Boot/Resources/SoftLoad/riscos', data)]))
        (fixtures / hd).write_bytes(archive(files))
    (fixtures / 'riscpc.html').write_text('\n'.join(reversed(roms)))
    (fixtures / 'common.html').write_text('\n'.join(discs))

    def run(name, case):
        d = root / name
        d.mkdir()
        subprocess.run([exe, fixtures, str(case)], cwd=d, check=True)
        m = d / 'Machines/Five'
        assert not list(m.glob('OS5Work*'))
        if case == 2:
            assert (m / 'ROM').read_bytes() == b'old'
            assert (m / 'Choices').read_bytes() == b'original'
            assert (m / 'HostFS/mine').read_bytes() == b'old'
            assert not list(m.glob('OS5Save*'))
            return
        assert (m / 'ROM').read_bytes()[4:16] == (b'RISC OS 5.43' if case == 1 else b'RISC OS 5.42')
        assert (m / 'HostFS/!Boot/!Run').read_bytes() == b'Boot'
        assert (m / 'HostFS/File29').read_bytes() == bytes([29])
        assert (m / 'Choices').read_bytes() == b'new choices\n'
        if case != 3:
            assert (m / 'OS5Save00/ROM').read_bytes() == b'old'
            assert (m / 'OS5Save00/Choices').read_bytes() == b'original'
            assert (m / 'OS5Save01/HostFS/mine').read_bytes() == b'old'
            assert (m / 'CMOS').read_bytes() == b'preserve'

    run('stable', 0)
    run('development', 1)
    run('fresh', 3)
    hd = fixtures / 'HardDisc4.5.42.zip'
    valid = hd.read_bytes()
    hd.write_bytes(valid[:-8])
    run('truncated', 2)
    corrupt = bytearray(valid)
    with zipfile.ZipFile(io.BytesIO(valid)) as z:
        start = z.getinfo('HardDisc4/File2').header_offset
    pos = start + 30 + sum(struct.unpack_from('<HH', valid, start + 26))
    corrupt[pos] ^= 0x80
    hd.write_bytes(corrupt)
    run('corrupt', 2)
    for i, path in enumerate(('../ROM', 'test/../ROM', '^.CMOS', '<Boot$Dir>', '/bad', 'a:b')):
        hd.write_bytes(archive(files + [('HardDisc4/' + path, b'bad')]))
        run('unsafe' + str(i), 2)
    hd.write_bytes(archive(files[3:]))
    run('no-boot', 2)
    hd.write_bytes(valid)
    (fixtures / 'riscpc.html').write_text('<a href="http://example.invalid/IOMD-Soft.5.30.zip">')
    run('unknown-link', 2)
    print('PASS OS 5 release selection, new and existing machines, backups, cancellation, rollback and archive checks')
