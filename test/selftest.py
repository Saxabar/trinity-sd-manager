# Runs the self-testing window on a simulated 32 MB card and checks what changed on it.
# Usage: selftest.py path\to\TrinityGUI-selftest.exe path\to\SAMdisk.exe   (see Makefile)
# Copyright (c) 2026 Giuseppe Papa
import os, random, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, 'data')
SIZE, REC, HEADER, FIRST = 32112640, 819200, 534, 3 * 512     # records start at sector 3 on this card
NAMES = {1: 'Trinity Software', 2: 'Trinity Autoboot', **{r: 'Game %d' % r for r in range(3, 13)}}


def samdisk(args):
    """Stands in for SAMdisk: the card is the file card.hdf in the current folder."""
    if args == ['list']:
        print('7:\n Name:      GenericMassStorageClass\n Capacity:  %d bytes = %d sectors = 32MB\n Format:    BDOS (Atom Lite), 40 records' % (SIZE, SIZE // 512))
    elif args == ['list', '7:']:
        names = open('card.hdf', 'rb').read()[HEADER + 512:HEADER + 1536]
        for i in range(40):
            n = names[i * 16:i * 16 + 16].rstrip(b'\0 ').decode('latin1')
            if n:
                print('%5d : %s' % (i + 1, n))
    elif len(args) == 2 and args[0] == '7:':        # copy of the whole card, slow enough to see the progress bar
        data = open(os.environ['ST_CARD'], 'rb').read()
        step = len(data) // 24 + 1
        with open(args[1], 'wb', 0) as out:
            for i in range(0, len(data), step):
                out.write(data[i:i + step])
                time.sleep(.3)
    else:
        a = ['card.hdf' + x[1:] if x.startswith('7:') else x for x in args]
        return subprocess.run([os.environ['SAMDISK']] + a).returncode
    return 0


def disk(files, label=''):
    """An 800K disk as in a .mgt file: the sides alternate."""
    b = bytearray(random.randbytes(REC))
    b[:40960] = bytes(40960)                        # tracks 0-3: directory
    for i in range(files):
        e = i // 20 * 10240 + i % 20 * 256
        used = (1023 << i * 10).to_bytes(195, 'little')      # sector map: 10 sectors, on track 4 + i
        b[e:e + 210] = bytes([19]) + b'FILE%-6d' % i + bytes([0, 10, 4 + i, 1]) + used
    if label:
        b[210:220] = label[:10].ljust(10).encode()
        b[250:256] = label[10:16].ljust(6).encode()
        b[232:236] = b'BDOS'
    return b


def on_card(b):
    """The same disk as stored in a record: all of side 0, then all of side 1."""
    t = [b[i:i + 5120] for i in range(0, REC, 5120)]
    return b''.join(t[0::2] + t[1::2])


def make_card():
    sectors = SIZE // 512
    h = bytearray(HEADER)
    h[:11] = b'RS-IDE\x1a\x11\0' + HEADER.to_bytes(2, 'little')
    cyls = sectors // 1008
    for i, v in ((0, 0x40), (1, cyls), (3, 16), (6, 63), (49, 0x200), (53, 1), (54, cyls), (55, 16), (56, 63),
                 (57, sectors & 65535), (58, sectors >> 16), (60, sectors & 65535), (61, sectors >> 16)):
        h[22 + i * 2:24 + i * 2] = v.to_bytes(2, 'little')
    c = bytearray(SIZE)
    for r in range(1, 40):
        o = FIRST + (r - 1) * REC
        if r in NAMES:
            c[o:o + REC] = on_card(disk(3 * r, NAMES[r]))
            c[512 + (r - 1) * 16:512 + r * 16] = NAMES[r].encode().ljust(16, b'\0')
        else:
            c[o + 232:o + 236] = b'BDOS'
    c[FIRST + 39 * REC + 232:FIRST + 39 * REC + 236] = b'BDOS'
    return bytes(h + c)


def main(exe, sd):
    random.seed(7)
    os.makedirs(DATA, exist_ok=True)
    p = lambda n: os.path.join(DATA, n)
    for n in ('window.log', 'after.hdf', 'window.hdf'):
        if os.path.exists(p(n)):
            os.remove(p(n))
    before, image = make_card(), disk(5)
    open(p('selftest.hdf'), 'wb').write(before)
    open(p('newgame.mgt'), 'wb').write(image)
    env = dict(os.environ, SAMDISK=os.path.abspath(sd), ST_SAMDISK=os.path.join(HERE, 'selftest-samdisk.cmd'), ST_CARD=p('selftest.hdf'),
               ST_IMG=p('newgame.mgt'), ST_LOG=p('window.log'), ST_PIC=p('window'), ST_AFTER=p('after.hdf'))
    subprocess.run([os.path.abspath(exe)], env=env, timeout=100)
    log = open(p('window.log'), encoding='utf-8').read()
    b, a = before[HEADER:], open(p('after.hdf'), 'rb').read()[HEADER:]
    part = lambda d, r: d[FIRST + (r - 1) * REC:FIRST + r * REC]
    name = lambda d, r: d[512 + (r - 1) * 16:512 + r * 16].rstrip(b'\0 ').decode()
    unlabel = lambda d: d[:210] + d[220:232] + d[236:250] + d[256:]
    checks = {
        'the test reached its end': log.endswith('done\n'),
        'only records 6 and 9 changed': [r for r in range(1, 41) if part(a, r) != part(b, r)] == [6, 9],
        'only their names changed': [r for r in range(1, 41) if name(a, r) != name(b, r)] == [6, 9],
        'boot sector unchanged': a[:512] == b[:512],
        'record 6 renamed, contents unchanged': name(a, 6) == 'A game with name' and unlabel(part(a, 6)) == unlabel(part(b, 6)),
        'record 9 holds the new image': 'Record 9 written and verified' in log and name(a, 9) == 'newgame' and unlabel(part(a, 9)) == unlabel(on_card(image)),
        'record 9 was cleared first': 'Record 9 cleared and verified' in log,
        'copy of the whole card identical': open(p('window.hdf'), 'rb').read() == before,
        'progress shown during the copy': log.count('\nprogress ') >= 2,
        'window not closed during the copy': 'Wait for the current operation' in log,
    }
    for n, ok in checks.items():
        print('  %s %s' % ('ok  ' if ok else 'FAIL', n))
    print('Window tests: %d  Failed: %d' % (len(checks), list(checks.values()).count(False)))
    return 0 if all(checks.values()) else 1


if sys.argv[1:2] == ['--samdisk']:
    sys.exit(samdisk(sys.argv[2:]))
sys.exit(main(*sys.argv[1:3]))
