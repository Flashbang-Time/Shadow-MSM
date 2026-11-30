# SPDX-License-Identifier: GPL-3.0-only
"""Apply the checksum-pinned Linux link diagnostic build to an existing kit.

No serial ports, driver installs, flashing or modem operations are performed.
An optional archive path supports applying a separately downloaded CI artifact.
"""
import argparse
import ast
import binascii
import hashlib
from pathlib import Path, PurePosixPath
import pprint
import re
import urllib.request
import zipfile

ZIP_SHA = 'a2afdaca94924e8078d6be08426297593e2c7c5d023b9e7f6e63fcec9e57062e'
COMMIT = '9c713c722bc13548c6342c69cc338cb447131daa'
PINS = {
    'Image-k3765-probe': '3b9083c16340c5d6d45830d9629a99f0bfb3f569e3c8c78396a724315054b6bd',
    'k3765_bl1_linux_image.bin': '60f6edecdce5ffdeb49b3303d291b3f570445f3bb96fdda5fb1a7e0f69f82b6a',
    'k3765-z-probe.dtb': '1025f0a145c4c830b2e7820caea92f2a28d07177665893d172a3c87ab7fdf76e',
}
MONITOR_SHA = '588e897f46a3d7dfe4f5f989bcc85ab3b4604b4f7ccacd5d802b53be226f4f52'
RUNTIME_END = 0x00752020
ARCHIVE_NAME = 'desktop-link-diagnostic-ci.zip'
DOWNLOAD_URL_NAME = 'diagnostic-download-url.txt'
BUILD_LABEL = 'Shadow-MSM Linux desktop link diagnostic'

def digest(data):
    return hashlib.sha256(data).hexdigest()

def verified_archive(path):
    data = path.read_bytes()
    if digest(data) != ZIP_SHA:
        raise RuntimeError('Diagnostic archive SHA-256 mismatch; no kit files changed')
    with zipfile.ZipFile(path) as z:
        members = z.namelist()
        if len(members) != len(set(members)):
            raise RuntimeError('Duplicate archive member')
        files = {}
        for name in members:
            if name.endswith('/'):
                continue
            p = PurePosixPath(name)
            if p.is_absolute() or len(p.parts) != 1 or '\\' in name or ':' in name:
                raise RuntimeError('Unsafe archive member')
            files[name] = z.read(name)
    for line in files['SHA256SUMS'].decode('ascii').splitlines():
        expected, name = line.split('  ', 1)
        name = name.removeprefix('./')
        if digest(files[name]) != expected:
            raise RuntimeError('CI member checksum mismatch: ' + name)
    for name, expected in PINS.items():
        if digest(files[name]) != expected:
            raise RuntimeError('Pinned payload mismatch: ' + name)
    report = files['ARTIFACTS.txt'].decode()
    runtime = int(re.search(r'^Linux runtime end: ([0-9A-Fa-f]+)$', report, re.M)[1], 16)
    if runtime != RUNTIME_END or runtime > 0x780000:
        raise RuntimeError('Unexpected kernel runtime boundary')
    if b'PASS: ARM Linux desktop' not in files['desktop-selftest.txt']:
        raise RuntimeError('ARM application CI self-test missing')
    return files

def main():
    parser = argparse.ArgumentParser(__doc__)
    parser.add_argument('archive', nargs='?', type=Path)
    parser.add_argument('--kit', type=Path, default=Path(__file__).resolve().parent)
    args = parser.parse_args()
    root = args.kit.resolve()
    launcher = root / 'SHADOW_MSM_BOOT.py'
    if not launcher.is_file():
        raise RuntimeError('Extract this update into the existing Linux desktop kit folder')
    if digest((root / 'armprg_stage0_monitor.bin').read_bytes()) != MONITOR_SHA:
        raise RuntimeError('Existing resident monitor does not match the known kit')
    archive = args.archive or root / ARCHIVE_NAME
    if not archive.is_file():
        url_file = root / DOWNLOAD_URL_NAME
        if not url_file.is_file():
            raise RuntimeError('Put '+ARCHIVE_NAME+' in the kit folder first')
        print('Downloading the diagnostic CI archive; no modem access...')
        try:
            with urllib.request.urlopen(url_file.read_text().strip(), timeout=60) as response:
                data = response.read(20 * 1024 * 1024 + 1)
        except Exception:
            raise RuntimeError('Download unavailable. Save '+ARCHIVE_NAME+
                               ' beside this script, then retry.') from None
        if digest(data) != ZIP_SHA:
            raise RuntimeError('Downloaded archive SHA-256 mismatch; kit unchanged')
        archive.write_bytes(data)
    files = verified_archive(archive)
    source = launcher.read_text(encoding='utf8')
    tree = ast.parse(source)
    node = next(n for n in tree.body if isinstance(n, ast.Assign) and
                any(isinstance(t, ast.Name) and t.id == 'PAYLOADS' for t in n.targets))
    payloads = ast.literal_eval(node.value)
    for info in payloads.values():
        data = files.get(info['name'])
        if data is None:
            data = (root / info['name']).read_bytes()
        info.update(size=len(data), sha256=digest(data), crc32=binascii.crc32(data) & 0xffffffff)
    lines = source.splitlines(keepends=True)
    lines[node.lineno-1:node.end_lineno] = [
        'PAYLOADS = ' + pprint.pformat(payloads, width=100, sort_dicts=False) + '\n']
    source, count = re.subn(r'^IMAGE_RUNTIME_END = 0x[0-9A-Fa-f]+$',
                           f'IMAGE_RUNTIME_END = 0x{RUNTIME_END:08X}', ''.join(lines), flags=re.M)
    if count != 1:
        raise RuntimeError('Launcher runtime boundary not found; kit unchanged')
    ast.parse(source)
    # All input validation precedes replacement of the existing boot payloads.
    for name, data in files.items():
        if name != 'SHA256SUMS':
            (root / name).write_bytes(data)
    launcher.write_text(source, encoding='utf8')
    (root / 'DIAGNOSTIC_BUILD.txt').write_text(
        'Kernel commit: ' + COMMIT + '\nCI artifact SHA256: ' + ZIP_SHA +
        '\nApplication stage/error and failed SDCC command diagnostics.\n'
        'Pico firmware and transport timing unchanged. Hardware fix unverified.\n')
    (root / 'BUILD_INFO.txt').write_text(
        BUILD_LABEL+'\nKernel commit: ' + COMMIT + '\n'
        'Source: https://github.com/Flashbang-Time/Shadow-MSM/tree/feature/linux-pico-desktop-v1\n'
        f'Image runtime end: {RUNTIME_END:08X}\nPico clock: stock 125 MHz\n'
        'Pico firmware unchanged. No MMC probing or NAND operations.\n'
        'Integrated desktop communication remains unverified.\n')
    paths = sorted(p for p in root.rglob('*') if p.is_file() and
                   p.name != 'SHA256SUMS' and p.suffix.lower() not in {'.zip', '.log', '.pyc'} and
                   '__pycache__' not in p.parts and 'logs' not in p.relative_to(root).parts)
    with (root / 'SHA256SUMS').open('w', encoding='ascii', newline='\n') as f:
        for path in paths:
            f.write(digest(path.read_bytes()) + '  ' + path.relative_to(root).as_posix() + '\n')
    print('Diagnostic update verified and applied. Pico firmware unchanged.')
    print('Run VERIFY_KIT.cmd, power-cycle modem, then BOOT_DESKTOP.cmd.')

if __name__ == '__main__':
    try:
        main()
    except Exception as exc:
        raise SystemExit(str(exc))
