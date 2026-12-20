# Usage: python -I tools/xiso_extract.py <image.iso> <out dir> [--list]
# Extracts the XDVDFS game partition of an Xbox 360 disc image (full ISO or trimmed XISO).
import os, struct, sys

SECTOR = 2048
MAGIC = b'MICROSOFT*XBOX*MEDIA'
# game partition offsets: trimmed XISO, XGD2, XGD3, XGD1
PARTITIONS = (0, 0xFD90000, 0x2080000, 0x18300000)
MAX_DIR_DEPTH = 64
_WIN_RESERVED = {
    'CON', 'PRN', 'AUX', 'NUL',
    *(f'COM{i}' for i in range(1, 10)),
    *(f'LPT{i}' for i in range(1, 10)),
}


def _validate_name(name):
    if name in ('', '.', '..') or '/' in name or '\\' in name or ':' in name:
        raise SystemExit(f'unsafe name in image: {name!r}')
    if name.endswith((' ', '.')) or any(ord(ch) < 32 for ch in name):
        raise SystemExit(f'unsafe name in image: {name!r}')
    if name.split('.', 1)[0].upper() in _WIN_RESERVED:
        raise SystemExit(f'reserved Windows device name in image: {name!r}')


def find_partition(f, length):
    for base in PARTITIONS:
        if base + 0x10000 + SECTOR > length:
            continue
        f.seek(base + 0x10000)
        d = f.read(SECTOR)
        if len(d) == SECTOR and d.startswith(MAGIC) and d[-20:] == MAGIC:
            root_sector, root_size = struct.unpack('<II', d[20:28])
            return base, root_sector, root_size
    raise SystemExit('no XDVDFS game partition found')


def walk(f, iso_len, base, sector, size, prefix, out, seen_dirs, depth=0):
    if not size:
        return
    if depth > MAX_DIR_DEPTH:
        raise SystemExit(f'directory nesting too deep at {prefix!r}')
    dir_key = (sector, size)
    if dir_key in seen_dirs:
        raise SystemExit(f'directory cycle detected at {prefix!r}')
    seen_dirs.add(dir_key)
    dir_off = base + sector * SECTOR
    if dir_off + size > iso_len:
        raise SystemExit(f'directory table out of range at {prefix!r}')
    f.seek(dir_off)
    data = f.read(size)
    if len(data) != size:
        raise SystemExit(f'truncated directory table at {prefix!r}')
    stack, seen = [0], set()
    while stack:
        off = stack.pop()
        if off in seen or off + 14 > len(data):
            continue
        seen.add(off)
        left, right, start, length, attr, n = struct.unpack('<HHIIBB', data[off:off + 14])
        if left == 0xFFFF:  # padding
            continue
        if off + 14 + n > len(data):
            raise SystemExit(f'truncated directory entry in {prefix!r}')
        name = data[off + 14:off + 14 + n].decode('ascii')
        _validate_name(name)
        rel = prefix + name
        if attr & 0x10:
            walk(f, iso_len, base, start, length, rel + '/', out, seen_dirs, depth + 1)
        else:
            file_off = base + start * SECTOR
            if file_off + length > iso_len:
                raise SystemExit(f'file extent out of range: {rel!r}')
            out.append((rel, file_off, length))
        for child in (left, right):
            if child:
                child_off = child * 4
                if child_off + 14 <= len(data):
                    stack.append(child_off)


def main(iso, dest, list_only=False):
    length = os.path.getsize(iso)
    with open(iso, 'rb') as f:
        base, root_sector, root_size = find_partition(f, length)
        print(f'partition at 0x{base:X}')
        files = []
        walk(f, length, base, root_sector, root_size, '', files, set())
        files.sort(key=lambda e: e[0].lower())
        total = sum(e[2] for e in files)
        print(f'{len(files)} files, {total / 2**30:.2f} GiB')
        if list_only:
            for rel, _, size in files:
                print(f'{size:12d}  {rel}')
            return
        real_dest = os.path.realpath(dest)
        os.makedirs(real_dest, exist_ok=True)
        for rel, off, size in files:
            path = os.path.realpath(os.path.join(real_dest, *rel.split('/')))
            if os.path.commonpath([real_dest, path]) != real_dest:
                raise SystemExit(f'path escapes output directory: {rel!r}')
            os.makedirs(os.path.dirname(path), exist_ok=True)
            f.seek(off)
            with open(path, 'wb') as o:
                left = size
                while left:
                    chunk = f.read(min(left, 8 << 20))
                    if not chunk:
                        raise SystemExit(f'image truncated in {rel}')
                    o.write(chunk)
                    left -= len(chunk)
        print('done')


if __name__ == '__main__':
    if len(sys.argv) < 3:
        raise SystemExit(__doc__ or 'usage: xiso_extract.py <iso> <out> [--list]')
    main(sys.argv[1], sys.argv[2], '--list' in sys.argv[3:])
