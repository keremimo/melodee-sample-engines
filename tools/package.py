#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Kerem Kilic (Ellic Studio)
"""The release zip: build/mpc/Plugins as one folder, "Melodee Sample Engines", with README, NOTICE and LICENSE.

Melodee's web page unzips a *-mpc-sample.zip into Melodee/Plugins (one top folder, so it stays one group there);
copying the folder there by hand does the same.

    tools/build.py && tools/package.py v0.1.0     dist/melodee-sample-engines-v0.1.0-mpc-sample.zip and .sha256
"""
import hashlib
import sys
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
TOP = 'Melodee Sample Engines'


def main():
    if len(sys.argv) != 2 or not sys.argv[1].startswith('v'):
        sys.exit('usage: tools/package.py vX.Y.Z')
    version = sys.argv[1]
    plugins = REPO / 'build/mpc/Plugins'
    if not plugins.is_dir():
        sys.exit('build first: tools/build.py')
    dist = REPO / 'dist'
    dist.mkdir(exist_ok=True)
    out = dist / f'melodee-sample-engines-{version}-mpc-sample.zip'
    files = sorted(p for p in plugins.rglob('*') if p.is_file())
    with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name in ('README.md', 'NOTICE.md', 'LICENSE'):
            z.write(REPO / name, f'{TOP}/{name}')
        for f in files:
            info = zipfile.ZipInfo(f'{TOP}/{f.relative_to(plugins).as_posix()}', date_time=(2026, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = (0o755 if f.suffix == '.so' else 0o644) << 16
            z.writestr(info, f.read_bytes())
    digest = hashlib.sha256(out.read_bytes()).hexdigest()
    (dist / (out.name + '.sha256')).write_text(f'{digest}  {out.name}\n')
    print(out, out.stat().st_size, digest)


if __name__ == '__main__':
    main()
