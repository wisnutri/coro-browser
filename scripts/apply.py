#!/usr/bin/env python3
"""Adds our patches to a checkout of ungoogled-chromium-windows.

Usage: apply.py UPSTREAM_FOLDER
"""
import shutil
import sys
from pathlib import Path

OURS = Path(__file__).resolve().parent.parent / 'patches'
# These upstream patches add switches that store logins without encryption.
UNWANTED = ('windows-disable-encryption.patch', 'windows-disable-machine-id.patch')


def main():
    upstream = Path(sys.argv[1]) / 'patches'
    series = upstream / 'series'
    lines = series.read_text(encoding='utf-8').splitlines()
    for name in UNWANTED:
        matches = [line for line in lines if line.rsplit('/', 1)[-1] == name]
        if len(matches) != 1:
            sys.exit(f'error: expected {name} once in {series}, found {len(matches)}')
        lines.remove(matches[0])
    (upstream / 'portable-browser').mkdir()
    for patch in sorted(OURS.glob('*.patch')):
        shutil.copyfile(patch, upstream / 'portable-browser' / patch.name)
        lines.append(f'portable-browser/{patch.name}')
    series.write_text('\n'.join(lines) + '\n', encoding='utf-8', newline='\n')
    print('\n'.join(lines))


if __name__ == '__main__':
    main()
