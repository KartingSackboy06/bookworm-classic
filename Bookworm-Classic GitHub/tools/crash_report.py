#!/usr/bin/env python3
"""Reads a Vita .psp2dmp core dump (gzip'd ELF core) and prints where the app crashed.
   python3 tools/crash_report.py DUMP [--elf vita/build/BookwormVita]   (the second form needs Docker for addr2line)
Prints the crashed thread, registers, the app's text base and a list of code addresses found on the stack (a rough backtrace); with --elf each one is
turned into function (file:line) with the vitasdk addr2line."""
import gzip, re, struct, subprocess, sys, os

def load(path):
    d = open(path, 'rb').read()
    if d[:2] == b'\x1f\x8b':
        d = gzip.decompress(d)
    return d

def parse(d):
    phoff = struct.unpack_from('<I', d, 28)[0]
    phnum = struct.unpack_from('<H', d, 44)[0]
    notes, loads = {}, []
    for i in range(phnum):
        t, off, va, pa, fs, ms, fl, al = struct.unpack_from('<8I', d, phoff + i * 32)
        if t == 4:
            o = off
            while o < off + fs:
                nsz, dsz, ty = struct.unpack_from('<3I', d, o)
                o += 12 + ((nsz + 3) & ~3)
                notes[ty] = d[o:o + dsz]
                o += (dsz + 3) & ~3
        elif t == 1:
            loads.append((va, off, fs, ms))
    return notes, loads

def read_mem(d, loads, addr, n):
    for va, off, fs, ms in loads:
        if va <= addr < va + fs:
            n = min(n, va + fs - addr)
            return d[off + addr - va: off + addr - va + n]
    return b''

def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    elf = None
    if '--elf' in sys.argv:
        elf = sys.argv[sys.argv.index('--elf') + 1]
        args = [a for a in args if a != elf]
    d = load(args[0])
    notes, loads = parse(d)
    thr = notes[0x1003]
    reg = notes[0x1004]
    tw = struct.unpack('<%dI' % (len(thr) // 4), thr)
    rw = struct.unpack('<%dI' % (len(reg) // 4), reg)
    nthreads, tsize = tw[0], tw[2]
    rsize = rw[2]
    print('threads:', nthreads)
    # the app's module segments
    m = notes[0x1005]
    i = m.find(b'BookwormVita')
    segs = []
    if i >= 0:
        mw = struct.unpack('<%dI' % ((len(m) - i) // 4), m[i:i + ((len(m) - i) // 4) * 4])
        # after the name (0x1c bytes + padding) the segments are (perm, base, size, align) groups; find the first 0x81xxxxxx base
        for k in range(len(mw) - 3):
            if 0x81000000 <= mw[k + 1] < 0x90000000 and 0 < mw[k + 2] < 0x4000000 and mw[k + 3] in (0x1000, 0x10, 0x4):
                segs.append((mw[k + 1], mw[k + 2]))
    text = segs[0] if segs else (0x81000000, 0x200000)
    print('app text: base 0x%x size 0x%x' % text)
    crashed = []
    nrec = min(nthreads, (len(thr) - 12) // tsize, (len(reg) - 12) // rsize)
    for t in range(nrec):
        rec = tw[3 + t * (tsize // 4):3 + (t + 1) * (tsize // 4)]
        name = struct.pack('<%dI' % 8, *rec[1:9]).split(b'\0')[0].decode('latin1')
        # the registers record of the same thread (same order)
        r = rw[3 + t * (rsize // 4):3 + (t + 1) * (rsize // 4)]
        pc, lr, sp = r[16], r[15], r[14]
        stopreason = None
        print('  thread %-24s pc=0x%08x lr=0x%08x sp=0x%08x' % (name, pc, lr, sp))
        if t == 0:
            crashed = (name, r, pc, lr, sp)
    name, r, pc, lr, sp = crashed
    print('\nCRASHED THREAD (first listed):', name)
    print('  r0-r12:', ' '.join('%08x' % x for x in r[1:14]))
    print('  sp=%08x lr=%08x pc=%08x cpsr=%08x' % (r[14], r[15], r[16], r[17]))
    addrs = [('PC', pc), ('LR', lr)]
    stack = read_mem(d, loads, sp, 0x1000)
    if stack:
        sw = struct.unpack('<%dI' % (len(stack) // 4), stack)
        for k, x in enumerate(sw):
            if text[0] <= (x & ~1) < text[0] + text[1] and (x & 1 or True):
                addrs.append(('stack+%03x' % (k * 4), x))
    else:
        print('  (the stack is not in the dump)')
    out = []
    for lab, a in addrs[:40]:
        off = (a & ~1) - text[0]
        out.append((lab, a, off))
        print('  %-10s 0x%08x  text+0x%x' % (lab, a, off))
    if elf:
        print('\nsymbols (needs Docker + the ELF of the build that crashed):')
        sh = 'b=$(arm-vita-eabi-readelf -lW %s | awk \'$1=="LOAD"{print $3; exit}\'); for o in %s; do a=$(printf "0x%%x" $((b + o))); echo "$a $(arm-vita-eabi-addr2line -e %s -f -C -i $a | paste -sd" | " -)"; done' % (elf, ' '.join(hex(o) for _, _, o in out), elf)
        try:
            res = subprocess.run(['docker', 'run', '--rm', '-v', os.getcwd() + ':/w', '-w', '/w', 'vitasdk/vitasdk:latest', 'sh', '-c', sh], capture_output=True, text=True)
            lines = res.stdout.strip().split('\n')
            for (lab, a, off), l in zip(out, lines):
                print('  %-10s text+0x%-7x %s' % (lab, off, l))
            if res.returncode:
                print(res.stderr)
        except FileNotFoundError:
            print('  docker not found')

main()
