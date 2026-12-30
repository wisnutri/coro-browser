#!/usr/bin/env python3
"""Puts the browser, the launcher and the site list into one portable zip.

Usage: package.py CHROMIUM_ZIP LAUNCHER_EXE OUTPUT_FOLDER

Fails if any program in the package imports a function that writes to the
Windows registry.
"""
import hashlib
import re
import sys
import zipfile
from pathlib import Path, PurePosixPath

import pefile

CONFIG = Path(__file__).resolve().parent.parent / 'config'
# Services and helpers that only work after an installer has registered them.
UNWANTED = {
    'chrome_proxy.exe', 'chrome_pwa_launcher.exe', 'chrome_wer.dll',
    'chromedriver.exe', 'elevated_tracing_service.exe', 'elevation_service.exe',
    'eventlog_provider.dll', 'notification_helper.exe',
    'platform_experience_helper.exe', 'setup.exe', 'mini_installer.exe',
}
REQUIRED = {'chrome.exe', 'chrome.dll', 'chrome_elf.dll', 'icudtl.dat', 'resources.pak'}
REGISTRY_WRITE = re.compile(
    r'(Reg(Set|Create|Delete|Rename|Load|UnLoad|Restore|Replace|Save|Copy)\w*'
    r'|SH(Reg)?(Set|Create|Delete|Write|Copy)(US)?(Key|Value|EmptyKey|Path)\w*'
    r'|SHRegCreateUSKey\w*|SHRegDelete\w*|SHRegSet\w*|SHRegWrite\w*'
    r'|(Nt|Zw)(Set|Create|Delete|Rename|Load|Restore|Replace)\w*Key\w*'
    r'|Write(PrivateProfile|Profile)\w*)$')


def registry_writes(data):
    pe = pefile.PE(data=data, fast_load=True)
    pe.parse_data_directories(directories=[
        pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_IMPORT'],
        pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT']])
    found = set()
    for kind in ('DIRECTORY_ENTRY_IMPORT', 'DIRECTORY_ENTRY_DELAY_IMPORT'):
        for library in getattr(pe, kind, []):
            for function in library.imports:
                name = (function.name or b'').decode()
                if REGISTRY_WRITE.match(name):
                    found.add(f'{library.dll.decode()}!{name}')
    return sorted(found)


def main():
    source, launcher, output = map(Path, sys.argv[1:4])
    files = {'PortableBrowser.exe': launcher.read_bytes()}
    # Windows line ends, so that every editor shows the list correctly.
    sites = (CONFIG / 'allowed-sites.txt').read_text(encoding='utf-8')
    files['allowed-sites.txt'] = sites.replace('\n', '\r\n').encode()

    with zipfile.ZipFile(source) as archive:
        names = [n for n in archive.namelist() if not n.endswith('/')]
        chrome = [n for n in names if PurePosixPath(n).name == 'chrome.exe']
        if len(chrome) != 1:
            sys.exit(f'error: expected one chrome.exe, found {chrome}')
        root = PurePosixPath(chrome[0]).parent
        for name in names:
            path = PurePosixPath(name)
            if '..' in path.parts or path.is_absolute():
                sys.exit(f'error: unsafe path {name}')
            if path.is_relative_to(root) and path.name not in UNWANTED:
                files[f'app/{path.relative_to(root)}'] = archive.read(name)
    missing = {n for n in REQUIRED if f'app/{n}' not in files}
    if missing:
        sys.exit(f'error: missing {sorted(missing)}')

    bad = False
    for name, data in files.items():
        if name.lower().endswith(('.exe', '.dll')):
            writes = registry_writes(data)
            print(f'{name}: {", ".join(writes) or "no registry writes"}')
            bad |= bool(writes)
    if bad:
        sys.exit('error: the package can write to the registry')

    version = re.search(r'(\d+\.\d+\.\d+\.\d+)', source.name)
    if not version:
        sys.exit(f'error: no version number in {source.name}')
    output.mkdir(parents=True, exist_ok=True)
    result = output / f'PortableBrowser-{version[1]}.zip'
    with zipfile.ZipFile(result, 'w', zipfile.ZIP_DEFLATED) as package:
        for name in sorted(files):
            package.writestr(zipfile.ZipInfo(f'PortableBrowser/{name}', (2026, 1, 1, 0, 0, 0)),
                             files[name], zipfile.ZIP_DEFLATED)
    digest = hashlib.sha256(result.read_bytes()).hexdigest()
    (output / f'{result.name}.sha256').write_text(f'{digest}  {result.name}\n')
    print(f'{result}: {digest}')


if __name__ == '__main__':
    main()
