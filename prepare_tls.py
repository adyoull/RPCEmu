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
prepare('RPCEMU_TLS_ARCHIVE', 'mbedtls-3.6.8',
        'https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2',
        'bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b')
(root / 'mbedtls-3.6.8/include/mbedtls/riscos.h').write_text(
    '#undef MBEDTLS_NET_C\n#undef MBEDTLS_TIMING_C\n#undef MBEDTLS_HAVE_ASM\n'
    '#define MBEDTLS_NO_PLATFORM_ENTROPY\n#define MBEDTLS_PLATFORM_MS_TIME_ALT\n',
    encoding='ascii')
