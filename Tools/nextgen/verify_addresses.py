#!/usr/bin/env python3
"""Check the documented Next-Gen addresses against a metro_mem dump (offset == RVA).

Sources: DR = docs/NEXTGEN_EXPERIMENT_2026-10-24.md (2033 Next-Gen), GK = log of the
GopnyKam mod on 2033 Next-Gen. Usage: verify_addresses.py <dump.bin> [metro.exe on disk]
"""
import bisect, re, struct, sys

FUNCS = {  # function starts
 0x6C3200:'render_view set_camera (GK)', 0x4D7B0:'player resolver (DR)', 0x275D90:'look update (DR)',
 0x953480:'angular update (DR)', 0x284360:'input slot A (DR)', 0x283B90:'input slot B (DR)',
 0x6C2A80:'manager predicate (DR)', 0x208A50:'front-end slot 128 (DR)', 0x875EB0:'viewport setter (DR)',
 0x828970:'native size selector (DR)', 0x86E760:'temporal parameters (DR)', 0x81F1E0:'previous-matrix upload (DR)',
 0xF5120:'previous-view recording (DR)', 0xEFB90:'view command emitter (DR)', 0x278F40:'firearm spread (DR)',
 0x3C3990:'projectile creation (DR+GK)', 0x3C23D0:'projectile constructor (DR)', 0x4E0720:'fire wrapper (DR)',
 0x286180:'hud inertion apply (GK)', 0x94BD20:'pad poll (GK)', 0x948F20:'keyboard poll (GK)', 0x521200:'crosshair state (GK)',
}
INSIDE = {0x948DE7:'input frame (GK)', 0x281DD7:'hud weapon read (GK)', 0x6C366A:'screen aspect read (GK)',
 0x87D700:'base fov reader (GK)', 0x2A9330:'pre-fire input (DR)', 0x9532DD:'yaw return (DR)', 0x95345D:'pitch return (DR)'}
CALLS = [  # (return address, expected callee or None, meaning)
 (0x877A44,0x875EB0,'full scene viewport'), (0x86312D,0x875EB0,'full scene viewport 2'), (0x8630C8,0x875EB0,'quarter viewport'),
 (0x8789B3,0x875EB0,'menu viewport'), (0x83C0EC,0xF5120,'main world previous view'), (0x842FA5,None,'previous matrices replay, virtual'),
 (0x2A991D,0x278F40,'firearm spread caller'), (0x6C3893,None,'view builder A frustum'), (0x6C4FEF,None,'view builder B frustum'),
 (0x82743A,None,'size selector caller A'), (0x826DDF,None,'size selector caller B'), (0x842F1E,None,'camera replay setter')]
GLOBALS = {0xFBD7A8:'front-end manager', 0xFBD820:'player', 0xFBDF30:'full width', 0xFBDF34:'full height', 0xFBDF38:'base width',
 0xFBDF3C:'base height', 0xFD7CC0:'viewport width', 0xFD6DD0:'main view source', 0xFC1170:'camera record', 0xFBDF4C:'screen aspect'}
SET_CAMERA = bytes.fromhex('48895C2410488974241848897C242041564881ECA0000000807974')
TEXT, TEXT_END = 0x1000, 0xA2063C

def main(dump, disk=None):
    d = open(dump, 'rb').read(); bad = 0
    def report(ok, text):
        nonlocal bad; bad += not ok; print(('ok   ' if ok else 'FAIL ') + text)
    pe = struct.unpack_from('<I', d, 0x3C)[0]
    report(struct.unpack_from('<I', d, pe+8)[0] == 0x6ADB4A67 and len(d) == 0x15A9000, 'executable identity and dump size')
    pd = {}
    for o in range(0xFF3000, 0xFF3000+0x91098, 12):
        a, b, _ = struct.unpack_from('<III', d, o)
        if a: pd[a] = b
    st = sorted(pd)
    def owner(x):
        i = bisect.bisect(st, x)-1
        return st[i] if i >= 0 and x < pd[st[i]] else None
    def call(ret):  # near call ending at ret
        return ret + struct.unpack_from('<i', d, ret-4)[0] if d[ret-5] == 0xE8 else None
    def indirect(ret):  # FF /2 forms: 2..7 bytes
        return any(d[ret-n] == 0xFF and (d[ret-n+1] >> 3) & 7 == 2 for n in range(2, 8))
    good = sum(1 for a in st if TEXT <= a < TEXT_END and d[a-1] in (0xCC, 0xC3, 0x90, 0x00))
    text_fns = sum(1 for a in st if TEXT <= a < TEXT_END)
    report(good > text_fns*.5, f'code is decrypted: {good}/{text_fns} functions follow padding or return')
    report(d[0x6C3200:0x6C3200+len(SET_CAMERA)] == SET_CAMERA, 'set_camera bytes known from 2033 Next-Gen')
    callees = {}; refs = {}
    for m in re.finditer(rb'[\xE8\xE9]', d[TEXT:TEXT_END-4]):
        o = TEXT+m.start(); t = o+5+struct.unpack_from('<i', d, o+1)[0]
        if t in FUNCS: callees[t] = callees.get(t, 0)+1
    for m in re.finditer(rb'[\x05\x0D\x15\x1D\x25\x2D\x35\x3D]', d[TEXT:TEXT_END-4]):
        o = TEXT+m.start(); t = o+5+struct.unpack_from('<i', d, o+1)[0]
        if t in GLOBALS: refs[t] = refs.get(t, 0)+1
    # .rdata is not encrypted on disk, where function pointers use the preferred image base
    rdata = open(disk, 'rb').read()[0xA1FC00:0xA1FC00+0x50B1CA] if disk else b''
    for a, n in FUNCS.items():
        ptr = struct.pack('<Q', 0x140000000+a) in rdata
        report(a in pd or callees.get(a, 0) > 0 or ptr, f'{a:7X} function  {n}: unwind start={a in pd} calls/jumps={callees.get(a,0)} in table={ptr}')
    for a, n in INSIDE.items(): report(owner(a) is not None, f'{a:7X} inside    {n}: function {owner(a) or 0:X}')
    for r, t, n in CALLS:
        c = call(r); report(c == t if t else (c is not None or indirect(r)), f'{r:7X} return    {n}: calls ' + (f'{c:X}' if c is not None else 'indirect' if indirect(r) else 'nothing'))
    for a, n in GLOBALS.items(): report(refs.get(a, 0) > 0, f'{a:7X} global    {n}: {refs.get(a,0)} code references')
    if disk:
        f = open(disk, 'rb').read()
        for name, va, raw, size in (('.pdata', 0xFF3000, 0xF5A600, 0x91098), ('_RDATA', 0x1085000, 0xFEB800, 0x13410)):
            report(d[va:va+size] == f[raw:raw+size], f'{name} equal to the file on disk')
    print(f'\n{bad} failed'); return 1 if bad else 0

if __name__ == '__main__':
    if len(sys.argv) < 2: sys.exit(__doc__)
    sys.exit(main(*sys.argv[1:3]))
