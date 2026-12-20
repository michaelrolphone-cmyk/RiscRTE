#!/usr/bin/env python3
"""Extract the original 0.1.99 source patch from immutable Git history."""
import argparse
import base64
import hashlib
import lzma
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
SOURCE = '8204b58b18816a571f59fc06fb277de0877ec9d3'
FOLLOWUP = 'a9587bec00015ad56c302192a8359b6d70cde01a'
DIGEST = '2fdd58949051dca905ab53378c6863d4b3d0fc38594633b4a939b457440e6cc4'


def git(*args):
    return subprocess.check_output(['git', *args], cwd=ROOT)


def recover():
    # Part 14 of the historical upload is incomplete. The next revision
    # contains the identical final two files. Use their ordinary Git diff
    # and require a byte-for-byte match with the importer's original digest.
    chunks = b''.join(git('show', f'{SOURCE}:.integration/current-native/{part:02d}.b64')
                      for part in range(14))
    prefix = lzma.LZMADecompressor().decompress(base64.b64decode(chunks, validate=True))
    marker = b'diff --git a/test/test_native_startup.py '
    if prefix.count(marker) != 1:
        raise ValueError('Unexpected patch boundary')
    tail = git('diff', '--no-ext-diff', '--no-color', '--no-textconv', '--abbrev=7',
               '--src-prefix=a/', '--dst-prefix=b/', '--diff-algorithm=myers', '-U3',
               SOURCE, FOLLOWUP, '--', 'test/test_native_startup.py', 'test/test_usb_controller_policy.py')
    patch = prefix[:prefix.index(marker)] + tail
    if not patch.startswith(prefix) or hashlib.sha256(patch).hexdigest() != DIGEST:
        raise ValueError('Historical patch differs from the original source digest')
    return patch


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, help='Create a new patch file. No checkout is modified.')
    args = parser.parse_args()
    data = recover()
    if args.output:
        with args.output.open('xb') as stream:
            stream.write(data)
    print(f'Runtime 0.1.99  {len(data)} bytes  SHA-256 {DIGEST}')
