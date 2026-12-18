#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Repackage the verified release binaries as a standalone Launcher app."""
import argparse
from copy import copy
from hashlib import sha256
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

SOURCES = Path(__file__).resolve().parents[2]
APP = SOURCES / 'development/integrations/s4launcher/link'
RELEASE_SHA256 = '6f24672d55a9bbaca180a24e5b92c5a68c615aeefa36b560cc287808c8e36be6'
RELEASE_APP = 'USB-Installer/launcher/apps/link/'
APP_PATH = 'apps/link/'
OVERRIDES = ('app.sh', 'link_control.py')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('installation_zip', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    if sha256(args.installation_zip.read_bytes()).hexdigest() != RELEASE_SHA256:
        parser.error('expected the published LINK AUDIO BRIDGE 0.2.26 installation ZIP')

    with ZipFile(args.installation_zip) as release:
        with ZipFile(args.output, 'x', compression=ZIP_DEFLATED) as result:
            for info in release.infolist():
                name = info.filename
                if name.startswith('S4-Drive/'):
                    destination = name
                    data = release.read(info)
                elif name.startswith(RELEASE_APP) and not name.startswith(RELEASE_APP + 'receiver/'):
                    relative = name.removeprefix(RELEASE_APP)
                    destination = APP_PATH + relative
                    data = (APP / relative).read_bytes() if relative in OVERRIDES else release.read(info)
                else:
                    continue
                item = copy(info)
                item.filename = destination
                result.writestr(item, data)
            for name, source in ((APP_PATH + 'APP-ONLY', APP / 'APP-ONLY'),
                                 ('README.md', SOURCES / 'STANDALONE.md')):
                item = ZipInfo(name, release.getinfo(RELEASE_APP + 'app.sh').date_time)
                item.external_attr = 0o100644 << 16
                result.writestr(item, source.read_bytes(), compress_type=ZIP_DEFLATED)


if __name__ == '__main__':
    main()
