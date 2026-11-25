"""Bounded-memory census of original shader containers in the player's assets.

No game data enters the repository: outputs must be under ignored out/.
Scans arbitrary byte alignments and overlaps chunks by the maximum supported
container length, so a header near a chunk boundary is not lost.
"""
import argparse
import csv
from pathlib import Path
import struct
import renut_shader_dump as shaders


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', type=Path, required=True)
    ap.add_argument('--out', type=Path, default=Path('out/renut_shader_dump'))
    args = ap.parse_args()
    root = Path(__file__).resolve().parents[1]
    out = args.out.resolve()
    if not out.is_relative_to(root / 'out'):
        ap.error('shader data output must be under this port\'s ignored out/')
    out.mkdir(parents=True, exist_ok=True)
    stride, overlap = 8 * 1024 * 1024, 0x110024
    rows, files, total = [], 0, 0
    for path in sorted(args.game.rglob('*')):
        if not path.is_file() or path.suffix.lower() == '.xex':
            continue  # executable must be scanned as the decrypted generator image
        files += 1
        size = path.stat().st_size
        total += size
        with path.open('rb') as stream:
            offset = 0
            while offset < size:
                stream.seek(offset)
                data = stream.read(stride + overlap)
                for h in shaders.find_shader_headers(data, aligned=False):
                    if h >= stride:
                        continue
                    virt, phys = struct.unpack_from('>II', data, h + 4)
                    blob = data[h:h + virt + phys]
                    if len(blob) != virt + phys:
                        continue
                    kind = 'vs' if data[h + 3] & 1 else 'ps'
                    key = shaders.xxhash.xxh3_64_hexdigest(blob)
                    dest = out / f'{kind}_{key}.bin'
                    if not dest.exists():
                        dest.write_bytes(blob)
                    rows.append((path.relative_to(args.game).as_posix(), hex(offset + h),
                                 kind, f'{data[h + 2]:02x}', key, len(blob)))
                offset += stride
    report = root / 'out/burnout-shader-assets.csv'
    with report.open('w', newline='', encoding='utf-8') as stream:
        writer = csv.writer(stream)
        writer.writerow(('file', 'offset', 'kind', 'version', 'xxh3', 'bytes'))
        writer.writerows(rows)
    print(f'Scanned {files} external files / {total} bytes: {len(rows)} container occurrences, '
          f'{len({(r[2], r[4]) for r in rows})} unique asset containers; '
          f'{len(list(out.glob("*.bin")))} unique containers including executable dump.')


if __name__ == '__main__':
    main()
