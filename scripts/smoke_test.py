#!/usr/bin/env python3
"""Starts the packaged browser on Windows and checks how it behaves.

Usage: smoke_test.py PACKAGE_ZIP [PROCMON_EXE]     Needs: requests, websocket-client
"""
import csv
import ctypes
import json
import re
import sqlite3
import subprocess
import sys
import time
import zipfile
from pathlib import Path

import requests
import websocket

FOLDER = Path.home() / 'Desktop' / 'browser test'
ROOT = FOLDER / 'PortableBrowser'
DATA = ROOT / 'data'
PORT = 9333
failed = []


def check(name, ok, detail=''):
    print(('  ok: ' if ok else '  FAILED: ') + name + (f' ({detail})' if detail and not ok else ''), flush=True)
    if not ok:
        failed.append(name)


def registry():
    """Every key and value under the user's account and the machine's software."""
    found = {}
    for hive in ('HKCU', r'HKLM\SOFTWARE'):
        file = FOLDER / 'export.reg'
        subprocess.run(['reg', 'export', hive, str(file), '/y'], check=True, capture_output=True)
        text = file.read_text(encoding='utf-16').replace('\\\r\n', '').replace('\\\n', '')
        key = None
        for line in text.splitlines():
            if line.startswith('['):
                key = line.strip('[]')
                found[key] = ''
            elif key and line:
                name, _, value = line.partition('=')
                found[f'{key} : {name}'] = value
        file.unlink()
    return found


def difference(before, after):
    return sorted([f'added {k}' for k in after.keys() - before.keys()] +
                  [f'removed {k}' for k in before.keys() - after.keys()] +
                  [f'changed {k}' for k in before.keys() & after.keys() if before[k] != after[k]])


def running():
    out = subprocess.run(['tasklist', '/FI', 'IMAGENAME eq chrome.exe', '/FO', 'CSV'], capture_output=True, text=True)
    return out.stdout.count('chrome.exe')


def wait(what, seconds):
    end = time.time() + seconds
    while time.time() < end:
        value = what()
        if value:
            return value
        time.sleep(0.5)
    return None


def cookies():
    return DATA / 'Default' / 'Network' / 'Cookies'


class Recording:
    """Records registry writes of every program with Microsoft's Process Monitor."""

    def __init__(self, program):
        self.program, self.log = program, FOLDER / 'events.pml'
        subprocess.Popen([program, '/AcceptEula', '/Quiet', '/Minimized', '/BackingFile', str(self.log)])
        subprocess.run([program, '/AcceptEula', '/WaitForIdle'], timeout=60)

    def writes(self):
        subprocess.run([self.program, '/AcceptEula', '/Terminate'], timeout=120)
        table = self.log.with_suffix('.csv')
        subprocess.run([self.program, '/AcceptEula', '/Quiet', '/OpenLog', str(self.log), '/SaveAs', str(table)], timeout=300)
        found, total = {}, 0
        with table.open(encoding='utf-8-sig', newline='') as file:
            for row in csv.DictReader(file):
                total += 1
                operation, detail = row['Operation'], row['Detail']
                if row['Result'] == 'SUCCESS' and (
                        operation in ('RegSetValue', 'RegDeleteValue', 'RegDeleteKey', 'RegRenameKey')
                        or operation == 'RegCreateKey' and 'REG_CREATED_NEW_KEY' in detail):
                    entry = (row['Process Name'], operation, row['Path'])
                    found[entry] = found.get(entry, 0) + 1
        print(f'{total} events recorded')
        return found


def through_launcher(monitor):
    print('== Start with the launcher, close, delete the session', flush=True)
    noise = {re.sub(r'^\w+ ', '', d) for d in difference(registry(), (time.sleep(25), registry())[1])}
    before = registry()
    recording = Recording(monitor) if monitor else None
    launcher = subprocess.Popen([str(ROOT / 'PortableBrowser.exe'), 'https://accounts.google.com/'])
    check('browser runs', wait(running, 30))
    time.sleep(25)
    check('still runs after 25 seconds', running() >= 3, f'{running()} processes')
    check('data is in the folder next to the program', (DATA / 'Local State').exists())
    subprocess.run(['taskkill', '/IM', 'chrome.exe'], capture_output=True)
    user32 = ctypes.windll.user32
    box = wait(lambda: user32.FindWindowW('#32770', 'Portable Browser'), 40)
    check('asks whether to delete the session', box)
    check('browser has closed by itself', running() == 0, f'{running()} processes')
    check('Google set a cookie, so there is something to delete', cookies().exists())
    if cookies().exists():
        database = sqlite3.connect(f'file:{cookies().as_posix()}?mode=ro', uri=True)
        rows = database.execute('select value, encrypted_value from cookies').fetchall()
        database.close()  # An open file can't be deleted.
        check('cookies are encrypted', rows and all(not v and e[:3] in (b'v10', b'v20') for v, e in rows),
              f'{len(rows)} cookies')
    check('settings file has the Windows-protected key',
          'encrypted_key' in json.loads((DATA / 'Local State').read_text(encoding='utf-8')).get('os_crypt', {}))
    user32.PostMessageW(box, 0x0111, 6, 0)  # Yes
    check('launcher ends', wait(lambda: launcher.poll() is not None, 20))
    check('cookies deleted', not cookies().exists())
    time.sleep(3)
    if recording:
        writes = recording.writes()
        # The Windows kernel notes every program start under "bam", in the name of that program.
        own = {w: n for w, n in writes.items()
               if w[0].lower() in ('chrome.exe', 'portablebrowser.exe') and '\\Services\\bam\\' not in w[2]}
        for (program, operation, path), count in sorted(own.items()):
            print(f'    {program} {operation} {path} x{count}')
        # Windows libraries write these in every program that uses them: system
        # notices, Microsoft's own feature tests, and a refresh of the zone settings.
        known = ('\\Windows NT\\CurrentVersion\\Notifications\\Data\\', '\\Software\\Microsoft\\TIP\\',
                 '\\Internet Settings\\ZoneMap\\')
        new = [w for w in own if not any(k in w[2] for k in known)]
        check('no registry writes except the known ones of Windows libraries', not new, f'{len(new)} entries')
        print('  written by Windows itself, about the browser:')
        for (program, operation, path), count in sorted(writes.items()):
            if (program, operation, path) not in own and re.search(r'chrom|portablebrowser|cbegnoyr|puebz', path, re.I):
                print(f'    {program} {operation} {path} x{count}')
    changes = [d for d in difference(before, registry()) if re.sub(r'^\w+ ', '', d) not in noise]
    print(f'registry changes while the browser ran: {len(changes)}')
    for change in changes[:60]:
        print('   ', change[:300])


class Page:
    def __init__(self):
        target = requests.put(f'http://127.0.0.1:{PORT}/json/new?about:blank', timeout=10).json()
        self.socket = websocket.create_connection(target['webSocketDebuggerUrl'], suppress_origin=True, timeout=5)
        self.count, self.requests, self.blocked = 0, {}, set()
        for domain in ('Page', 'Network', 'Runtime'):
            self.call(f'{domain}.enable')

    def event(self, message):
        details = message.get('params', {})
        if message.get('method') == 'Network.requestWillBeSent':
            self.requests[details['requestId']] = details['request']['url']
        elif message.get('method') == 'Network.loadingFailed' and 'BLOCKED_BY_ADMIN' in details.get('errorText', ''):
            self.blocked.add(self.requests.get(details['requestId'], '?').split('?')[0][:120])

    def call(self, method, **parameters):
        self.count += 1
        number = self.count
        self.socket.send(json.dumps({'id': number, 'method': method, 'params': parameters}))
        end = time.time() + 30
        while time.time() < end:
            try:
                message = json.loads(self.socket.recv())
            except websocket.WebSocketTimeoutException:
                continue
            if message.get('id') == number:
                return message.get('result', message)
            self.event(message)
        return {}

    def listen(self, seconds):
        end = time.time() + seconds
        while time.time() < end:
            try:
                self.event(json.loads(self.socket.recv()))
            except websocket.WebSocketTimeoutException:
                pass

    def script(self, code):
        return self.call('Runtime.evaluate', expression=code, userGesture=True, returnByValue=True,
                         awaitPromise=True).get('result', {}).get('value')

    def open(self, url, seconds=10):
        self.blocked = set()
        error = self.call('Page.navigate', url=url).get('errorText', '')
        self.listen(seconds)
        return error, self.script('location.href'), self.script('document.title'), \
            re.sub(r'\s+', ' ', self.script('document.body ? document.body.innerText : ""') or '')


def start(*switches):
    process = subprocess.Popen([str(ROOT / 'app' / 'chrome.exe'), f'--user-data-dir={FOLDER / "data2"}', '--no-first-run',
                                '--no-default-browser-check', f'--remote-debugging-port={PORT}', *switches])

    def ready():
        try:
            return requests.get(f'http://127.0.0.1:{PORT}/json/version', timeout=2).json()
        except (requests.RequestException, ValueError):
            return None
    version = wait(ready, 40)
    check('browser answers', version)
    return process, version


def stop():
    subprocess.run(['taskkill', '/F', '/T', '/IM', 'chrome.exe'], capture_output=True)
    wait(lambda: not running(), 15)


def sites():
    lines = (ROOT / 'allowed-sites.txt').read_text(encoding='utf-8').splitlines()
    return ','.join(line.strip() for line in lines if line.strip() and not line.startswith('#'))


def pages():
    print('== Which pages open', flush=True)
    _, version = start(f'--allowed-sites={sites()}')
    if not version:
        return
    print('user agent:', version.get('User-Agent'))
    page = Page()
    for url in ('https://accounts.google.com/', 'https://gemini.google.com/app', 'https://mail.google.com/',
                'https://drive.google.com/', 'https://docs.google.com/', 'https://www.youtube.com/',
                'https://claude.ai/login', 'https://claude.com/', 'https://www.anthropic.com/'):
        error, address, title, text = page.open(url)
        print(f'{url}\n    -> {address[:130]} | {title} | {text[:110]!r}')
        if page.blocked:
            print('    blocked parts:', sorted(page.blocked))
        check(f'{url} opens', not error and text, error)
    for url in ('https://example.com/some/page?x=1', 'https://www.bing.com/', 'http://neverssl.com/',
                'https://www.gstatic.com/', 'https://google.com.example.com/'):
        error, address, title, text = page.open(url, 5)
        # Chromium first warns about addresses without encryption, and then we block them.
        if url.startswith('http:'):
            check(f'{url} does not open', 'BLOCKED' in error, f'{error} {address}')
            print('    page says:', text[:200])
            continue
        check(f'{url} blocked', 'BLOCKED_BY_ADMIN' in error, f'{error} {address}')
        check('    says why', 'only opens Google services and Claude' in text, text[:200])
    page.open('https://example.com/some/page?x=1', 2)
    page.call('Page.bringToFront')
    label = page.script('(() => {const b = document.getElementById("copy-link-button"); if (!b) return "no button";'
                        ' b.click(); return b.textContent.trim();})()')
    clipboard = subprocess.run(['powershell', '-NoProfile', 'Get-Clipboard'], capture_output=True, text=True).stdout.strip()
    check('copy button copies the link', clipboard == 'https://example.com/some/page?x=1', f'button {label!r}, clipboard {clipboard!r}')
    page.open('https://claude.com/', 3)
    result = page.script('fetch("https://example.com/", {mode: "no-cors"}).then(() => "loaded", e => "blocked")')
    check('an allowed page cannot load from another site', result == 'blocked', result)
    stop()
    print('== Without a list', flush=True)
    start()
    error, *_ = Page().open('https://www.google.com/', 2)
    check('everything is blocked', 'BLOCKED_BY_ADMIN' in error, error)
    stop()


def main():
    FOLDER.mkdir(parents=True)
    with zipfile.ZipFile(sys.argv[1]) as package:
        package.extractall(FOLDER)
    through_launcher(sys.argv[2] if len(sys.argv) > 2 else None)
    stop()
    pages()
    print(f'{len(failed)} failed')
    sys.exit(bool(failed))


if __name__ == '__main__':
    main()
