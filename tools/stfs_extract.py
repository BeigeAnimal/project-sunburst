# Usage: python -I tools/stfs_extract.py <package> <out dir> [--list]. Checks every block SHA-1.
import hashlib
import os
import struct
import sys

BPH = [170, 170 * 170, 170 ** 3]
_WIN_RESERVED = {
    'CON', 'PRN', 'AUX', 'NUL',
    *(f'COM{i}' for i in range(1, 10)),
    *(f'LPT{i}' for i in range(1, 10)),
}


def _require(cond, msg):
    if not cond:
        raise SystemExit(msg)


def _validate_component(name):
    if not name or name in ('.', '..') or '/' in name or '\\' in name or ':' in name:
        raise SystemExit(f'unsafe entry name in STFS package: {name!r}')
    if name.endswith((' ', '.')) or any(ord(ch) < 32 for ch in name):
        raise SystemExit(f'unsafe entry name in STFS package: {name!r}')
    stem = name.split('.', 1)[0].upper()
    if stem in _WIN_RESERVED:
        raise SystemExit(f'reserved Windows device name in STFS package: {name!r}')


def _safe_dest(root, rel):
    real_root = os.path.realpath(root)
    candidate = os.path.realpath(os.path.join(real_root, *rel.split('/')))
    if os.path.commonpath([real_root, candidate]) != real_root:
        raise SystemExit(f'path escapes output directory: {rel!r}')
    return candidate


def main(path, out, list_only=False):
    with open(path, 'rb') as f:
        d = f.read()
    _require(len(d) >= 0x3AD, f'{path}: truncated STFS header')
    _require(d[:4] in (b'LIVE', b'PIRS', b'CON '), f'{path}: not an STFS package')
    header_size = struct.unpack('>I', d[0x340:0x344])[0]
    vd = d[0x379:0x379 + 0x24]
    flags = vd[2]
    ro = flags & 1
    root_active = (flags >> 1) & 1
    ft_count = struct.unpack('<H', vd[3:5])[0]
    ft_block = int.from_bytes(vd[5:8], 'little')
    total = struct.unpack('>I', vd[0x1C:0x20])[0]
    vol_type = struct.unpack('>I', d[0x3A9:0x3AD])[0]
    print(f'header_size=0x{header_size:X} flags=0x{flags:X} ro={ro} vol_type={vol_type} ft={ft_count}@{ft_block} total_blocks={total}')
    _require(vol_type == 0, 'SVOD not handled')
    bpht = 1 if ro else 2
    base_off = (header_size + 0xFFF) & ~0xFFF
    _require(base_off < len(d), f'{path}: header_size 0x{header_size:X} exceeds file size')
    step0 = BPH[0] + bpht
    step1 = BPH[1] + (BPH[0] + 1) * bpht

    def b2o(bi):
        base = BPH[0]
        blk = bi
        for _ in range(3):
            blk += ((bi + base) // base) * bpht
            if bi < base:
                break
            base *= BPH[0]
        return base_off + (blk << 12)

    def hashblk(bi, lvl):
        if lvl == 0:
            if bi < BPH[0]:
                return 0
            blk = (bi // BPH[0]) * step0 + ((bi // BPH[1]) + 1) * bpht
            return blk if bi < BPH[1] else blk + bpht
        if lvl == 1:
            if bi < BPH[1]:
                return step0
            return (bi // BPH[1]) * step1 + bpht
        return step1

    def hoff(bi, lvl):
        return base_off + (hashblk(bi, lvl) << 12)

    def active_offset(bi):
        # pick primary/secondary table for non-read-only packages
        if ro:
            return 0
        sec = 0x1000 if root_active else 0
        if total > BPH[0]:
            # level-1 entry for this level-0 table carries its active flag
            o1 = hoff(bi, 1) + sec + ((bi // BPH[0]) % BPH[0]) * 0x18
            _require(o1 + 0x18 <= len(d), f'{path}: level-1 hash entry out of range for block {bi}')
            e = d[o1:o1 + 0x18]
            sec = 0x1000 if (e[0x14] & 0x40) else 0
        return sec

    def hentry(bi):
        o = hoff(bi, 0) + active_offset(bi) + (bi % BPH[0]) * 0x18
        _require(0 <= o and o + 0x18 <= len(d), f'{path}: hash entry out of range for block {bi}')
        e = d[o:o + 0x18]
        return e[:0x14], e[0x14], int.from_bytes(e[0x15:0x18], 'big')

    entries = []
    seen_ft = set()
    bi = ft_block
    bad = 0
    for _ in range(ft_count):
        _require(bi != 0xFFFFFF, f'{path}: file table ended early')
        _require(bi not in seen_ft, f'{path}: cycle in file table at block {bi}')
        seen_ft.add(bi)
        ft_off = b2o(bi)
        _require(0 <= ft_off and ft_off + 0x1000 <= len(d), f'{path}: file table block {bi} out of range')
        blk = d[ft_off:ft_off + 0x1000]
        for m in range(0x40):
            e = blk[m * 0x40:(m + 1) * 0x40]
            if e[0] == 0:
                break
            nl = e[0x28] & 0x3F
            _require(1 <= nl <= 0x28, f'{path}: invalid entry name length {nl}')
            name = e[:nl].decode('latin1')
            _validate_component(name)
            is_dir = bool(e[0x28] & 0x80)
            start = int.from_bytes(e[0x2F:0x32], 'little')
            alloc = int.from_bytes(e[0x2C:0x2F], 'little')
            parent = struct.unpack('>H', e[0x32:0x34])[0]
            length = struct.unpack('>I', e[0x34:0x38])[0]
            entries.append((name, is_dir, start, alloc, parent, length))
        bi = hentry(bi)[2]
        if bi == 0xFFFFFF:
            break

    paths = []
    for idx, (name, is_dir, start, alloc, parent, length) in enumerate(entries):
        if parent == 0xFFFF:
            p = name
        else:
            _require(parent < idx and entries[parent][1], f'{path}: invalid parent index {parent} for {name!r}')
            p = paths[parent] + '/' + name
        paths.append(p)

    nfiles = 0
    nbytes = 0
    for (name, is_dir, start, alloc, parent, length), p in zip(entries, paths):
        if is_dir:
            if not list_only:
                os.makedirs(_safe_dest(out, p), exist_ok=True)
            continue
        data = bytearray()
        seen_blocks = set()
        bi = start
        rem = length
        while rem and bi != 0xFFFFFF:
            _require(bi not in seen_blocks, f'{p}: cycle in block chain at block {bi}')
            seen_blocks.add(bi)
            o = b2o(bi)
            _require(0 <= o and o + 0x1000 <= len(d), f'{p}: block {bi} out of range')
            chunk = d[o:o + 0x1000]
            h, st, nxt = hentry(bi)
            if len(chunk) != 0x1000 or hashlib.sha1(chunk).digest() != h:
                bad += 1
            take = min(0x1000, rem)
            data += chunk[:take]
            rem -= take
            bi = nxt
        _require(rem == 0, f'{p}: short by {rem}')
        nfiles += 1
        nbytes += length
        print(f'{length:10d}  {p}')
        if not list_only:
            fp = _safe_dest(out, p)
            os.makedirs(os.path.dirname(fp) or out, exist_ok=True)
            with open(fp, 'wb') as wf:
                wf.write(data)
    print(f'{nfiles} files, {nbytes} bytes, {bad} blocks failed SHA-1')
    return bad


if __name__ == '__main__':
    lo = '--list' in sys.argv[1:]
    a = [x for x in sys.argv[1:] if x != '--list']
    if not a:
        raise SystemExit('Usage: python -I tools/stfs_extract.py <package> [<out dir>] [--list]')
    sys.exit(1 if main(a[0], a[1] if len(a) > 1 else '.', lo) else 0)
