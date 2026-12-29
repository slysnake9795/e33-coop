# Where the game was when it crashed: python3 -I crash-stack.py CRASH.dmp (ue4ss/crash_*.dmp, copied into the zip by coop-fight.ps1 -Pictos / -Weak)
# Prints the faulty address, the likely return addresses of that thread (module+offset) and the text its stack points to, which
# often names what was being looked up. Reads the file only.
import re, struct, sys
b = open(sys.argv[1], "rb").read()
u32 = lambda o: struct.unpack_from("<I", b, o)[0]
u64 = lambda o: struct.unpack_from("<Q", b, o)[0]
streams = {}
for i in range(u32(8)):
    kind, size, rva = struct.unpack_from("<III", b, u32(12) + 12 * i)
    streams[kind] = rva
mods = []
for i in range(u32(streams[4])):
    m = streams[4] + 4 + 108 * i; n = u32(m + 20)
    mods.append((u64(m), u32(m + 8), b[n + 4:n + 4 + u32(n)].decode("utf-16le").split("\\")[-1]))

def where(a):
    for base, size, name in mods:
        if base <= a < base + size: return "%s+0x%X" % (name, a - base)

def mem(a, size):   # small dumps (stream 5), full dumps (stream 9)
    if 5 in streams:
        for i in range(u32(streams[5])):
            start, n, rva = struct.unpack_from("<QII", b, streams[5] + 4 + 16 * i)
            if start <= a < start + n: return b[rva + a - start:rva + min(n, a - start + size)]
    if 9 in streams:
        at = u64(streams[9] + 8)
        for i in range(u64(streams[9])):
            start, n = struct.unpack_from("<QQ", b, streams[9] + 16 + 16 * i)
            if start <= a < start + n: return b[at + a - start:at + min(n, a - start + size)]
            at += n
    return b""

x = streams[6]; ctx = u32(x + 164)
rsp, rip = u64(ctx + 0x98), u64(ctx + 0xF8)
print("exception 0x%X at %s, address 0x%X" % (u32(x + 8), where(u64(x + 24)) or hex(rip), u64(x + 48)))
stack = mem(rsp, 0x6000)
for o in range(0, len(stack) - 7, 8):
    v = struct.unpack_from("<Q", stack, o)[0]
    if where(v): print("  +0x%X %s" % (o, where(v))); continue
    m = mem(v, 400) if v > 0x10000 else b""
    t = re.match(r"[\x20-\x7e]{6,}", m.decode("utf-16le", "ignore")) or re.match(r"[\x20-\x7e]{6,}", m.decode("latin-1"))
    if t: print("  +0x%X text: %s" % (o, t.group()))
