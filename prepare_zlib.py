"""Fetch verified build inputs for the RISC OS 5 installer. No ROMs."""
import hashlib
import io
import os
from pathlib import Path
import tarfile
import urllib.request

root = Path('build')
root.mkdir(exist_ok=True)


def prepare(key, name, url, expected):
    filename = url.rsplit('/', 1)[1]
    source = Path(os.environ.get(key, root / filename))
    if source.exists():
        data = source.read_bytes()
    elif key in os.environ:
        raise FileNotFoundError(source)
    else:
        with urllib.request.urlopen(url, timeout=90) as stream:
            data = stream.read(32 * 1024 * 1024)
    if hashlib.sha256(data).hexdigest() != expected:
        raise SystemExit(filename + ' failed the SHA-256 check')
    if not source.exists():
        source.write_bytes(data)
    with tarfile.open(fileobj=io.BytesIO(data), mode='r:*') as archive:
        for member in archive:
            if not member.isfile() or not member.name.startswith(name + '/'):
                continue
            if '..' in Path(member.name).parts:
                raise ValueError(member.name)
            path = root / member.name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(archive.extractfile(member).read())


prepare('RPCEMU_ZLIB_ARCHIVE', 'zlib-1.4', 'https://zlib.net/zlib-1.4.tar.gz',
        '02dd159783677a749c04adbdd02b55b8a2bcc7e054f51b76b549199a916ad584')
