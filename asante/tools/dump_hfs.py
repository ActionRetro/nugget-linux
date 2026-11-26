"""Extract every file of a DiskCopy 4.2 HFS image: data fork, resource fork, and each resource."""
import sys, os, struct, machfs

def resources(rsrc):
    if len(rsrc) < 16: return
    doff, moff, dlen, mlen = struct.unpack('>4I', rsrc[:16])
    m = rsrc[moff:moff+mlen]
    tl_off, nl_off = struct.unpack('>HH', m[24:28])
    tl = m[tl_off:]
    ntypes = struct.unpack('>H', tl[:2])[0] + 1
    for i in range(ntypes):
        t, n, ref = struct.unpack('>4sHH', tl[2+i*8:10+i*8])
        for j in range(n+1):
            e = tl[ref+j*12: ref+j*12+12]
            rid, noff, attr_off = struct.unpack('>hHI', e[:8])
            off = attr_off & 0xFFFFFF
            name = ''
            if noff != 0xFFFF:
                p = nl_off + noff
                name = m[p+1:p+1+m[p]].decode('mac_roman')
            ln = struct.unpack('>I', rsrc[doff+off:doff+off+4])[0]
            yield t.decode('mac_roman'), rid, name, rsrc[doff+off+4:doff+off+4+ln]

img, out = sys.argv[1], sys.argv[2]
raw = open(img, 'rb').read()
hfs = raw[84:84+struct.unpack('>I', raw[64:68])[0]] if raw[82:84] == b'\x01\x00' else raw
v = machfs.Volume(); v.read(hfs)
def safe(s): return s.replace('/', ':')
for path, dirs, files in v.walk():
    for fname in files:
        f = v[path + (fname,)] if path else v[fname]
        d = os.path.join(out, *[safe(p) for p in path], safe(fname))
        os.makedirs(d, exist_ok=True)
        open(os.path.join(d, 'data'), 'wb').write(f.data)
        open(os.path.join(d, 'rsrc'), 'wb').write(f.rsrc)
        print(f"{'/'.join(path+(fname,))!s:60} {f.type!r} {f.creator!r} data={len(f.data)} rsrc={len(f.rsrc)}")
        try: rl = list(resources(f.rsrc))
        except Exception as e: print("    (bad rsrc map)", e); rl = []
        for t, rid, name, body in rl:
            rd = os.path.join(d, 'res'); os.makedirs(rd, exist_ok=True)
            open(os.path.join(rd, f"{safe(t)}_{rid}.bin"), 'wb').write(body)
            if t in ('DRVR','INIT','CODE','cdev','ADRV','enet','ENET','atlk','STR ','vers') or t.isupper() and t not in ('ICN#','ICON','DITL','DLOG','ALRT','STR#','MENU','BNDL','FREF','WIND','CNTL','PICT'):
                print(f"    {t!r} {rid} {name!r} {len(body)}")
