"""Check that skipping wait loops with subroutine calls changes nothing.

Generated HuCards wait for their interrupt handler in loops that call
subroutines, which store, push and patch zero page on the way. Some do work or
count in between, so not all may be skipped. Others wait with BBR and BBS, alone
or after some loads. Both cores have to agree on the
state in every frame, see lockstep.py. The interpreter runs all iterations.
"""
from argparse import Namespace
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import sys
import tempfile

import lockstep
from raster import finish, reg

SUB = 0xE100
# Bodies of the subroutine at SUB
SUBS = {
    "stores": "5a a5 20 85 30 49 ff 85 31 25 30 7a 60",
    "nested": "48 5a 20 40 e1 85 32 7a 68 60",
    "counts": "e6 33 a5 33 29 07 60",
    "timer": "a5 20 c5 34 f0 04 85 34 e6 35 18 60",
    "bits": "07 36 97 37 a5 37 0a 26 38 64 38 3f 37 02 e6 39 60",
}


def rom(sub, branch):
    c = bytearray.fromhex("78 d4 a2 ff 9a a9 ff 53 01 a9 f8 53 02 82 74 00 e8 d0 fb")
    c += reg(5, 0) + reg(13, 0xef) + reg(12, 0xf02) + bytes.fromhex("a9 05 8d 02 14") + reg(6, 0x60) + reg(5, 0x0c)
    c += bytes.fromhex("58")
    top = len(c)
    c += bytes.fromhex("a5 20 85 21")
    loop = len(c)
    c += bytes([0x20, SUB & 255, SUB >> 8]) + bytes.fromhex("a5 20 c5 21")
    if branch:
        c += bytes([0xf0, (loop - len(c) - 2) & 255])
    else:
        c += bytes([0xd0, 3, 0x4c, loop & 255, 0xe0])
    c += bytes([0xe6, 0x3a, 0x4c, top & 255, 0xe0])
    assert len(c) <= 0x100
    image = finish(c, bytes.fromhex("48 ad 00 00 e6 20 68 40"))
    body = bytes.fromhex(SUBS[sub])
    image[0x100:0x100 + len(body)] = body
    image[0x140:0x143] = bytes.fromhex("a9 11 60")
    return image


# Loops that wait for bits of the byte that the handler counts up: BBR0, BBS0 and BBR1 $20
BITS = {
    "alone": "0f 20 fd e6 3a 8f 20 fd e6 3b 1f 20 fd e6 3c",
    "loads": "a5 3a ea 0f 20 fa 85 3d e6 3a a6 3a 8f 20 fb 86 3e",
    "stores": "0f 20 02 80 04 e6 3a 80 f7 e6 3b 8f 20 fd",
    "changes": "18 a5 3a 69 01 85 3a 0f 20 f9 e6 3b 8f 20 fd",
}


def bit_rom(name):
    c = bytearray.fromhex("78 d4 a2 ff 9a a9 ff 53 01 a9 f8 53 02 82 74 00 e8 d0 fb")
    c += reg(5, 0) + reg(13, 0xef) + reg(12, 0xf02) + bytes.fromhex("a9 05 8d 02 14") + reg(6, 0x60) + reg(5, 0x0c)
    c += bytes.fromhex("58")
    top = len(c)
    c += bytes.fromhex(BITS[name]) + bytes([0x4c, top & 255, 0xe0])
    return finish(c, bytes.fromhex("48 ad 00 00 e6 20 68 40"))


def main():
    args = Namespace(cores="asm,jit", guest=300, frames=1700, defs="", loose=False)
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(4) as pool:
        cards = []
        for sub in SUBS:
            for branch in (0, 1):
                cards.append(Path(tmp) / f"{sub}{branch}.rom")
                cards[-1].write_bytes(rom(sub, branch) * 4)
        for name in BITS:
            cards.append(Path(tmp) / f"bit_{name}.rom")
            cards[-1].write_bytes(bit_rom(name) * 4)
        results = list(pool.map(lambda c: lockstep.check(c, args), cards))
    for _, text in results:
        print(text)
    sys.exit(not all(ok for ok, _ in results))


if __name__ == "__main__":
    main()
