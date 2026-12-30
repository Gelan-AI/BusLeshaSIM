"""Pack portable assets for the Windows executable's read-only data resource."""
from pathlib import Path
import struct
import sys

assets, build = map(Path, sys.argv[1:3])
build.mkdir(parents=True, exist_ok=True)
files = sorted(p for p in assets.iterdir() if p.is_file() and p.suffix != '.ico')
payload = bytearray(b'NKZA' + struct.pack('<I', len(files)))
for path in files:
    name = path.name.encode('utf-8')
    content = path.read_bytes()
    payload.extend(struct.pack('<II', len(name), len(content)))
    payload.extend(name)
    payload.extend(content)
(build / 'assets.bin').write_bytes(payload)
(build / 'nkz.ico').write_bytes((assets / 'nkz.ico').read_bytes())
(build / 'assets.rc').write_text('1 ICON "nkz.ico"\n201 RCDATA "assets.bin"\n', encoding='ascii')
