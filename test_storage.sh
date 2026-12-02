#!/bin/sh
# FAT driver + block cache + decoders on the host: C firmware code vs. independent Python tools (tools/fatimg.py, PIL).
set -e
cd "$(dirname "$0")/.."
mkdir -p build
CF="-std=c11 -Wall -Wextra -Wno-unused-parameter -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined"
gcc $CF sim/fat_test.c src/fat.c src/blockdev.c sim/hal_sim.c -o build/fat_test
gcc $CF sim/img_test.c src/jpeg.c src/png.c src/imgsink.c src/gfx.c src/font_data.c sim/hal_sim.c -o build/img_test -lm
I=build/t.img
rm -f $I
./build/fat_test format $I
python3 tools/fatimg.py check $I
python3 - <<PY
import sys, os, random; sys.path.insert(0,'tools')
from fatimg import Fat
r = random.Random(5)
f = Fat("$I")
f.add('Docs','Кириллица и ö ä å — длинное имя файла для теста.txt', bytes(r.randrange(256) for _ in range(5000)))
for i in range(40): f.add('Docs','заметка_%02d.TXT' % i, b'x' * (i * 300))
f.add('Docs','picture.jpg', b'abc')
f.add('Media','Фото 1.JPG', bytes(r.randrange(256) for _ in range(20000)))
f.add('Media','a.png', bytes(r.randrange(256) for _ in range(70000)))
f.save(); print('python added files:', f.verify())
PY
./build/fat_test write $I
python3 tools/fatimg.py check $I
./build/fat_test check $I > build/fat_check.txt
python3 - <<PY
import sys; sys.path.insert(0,'tools')
from fatimg import Fat
f = Fat("$I")
def trunc(n):          # too long for the list: shorten the stem, keep ".ext" (at most 63 UTF-8 bytes in total)
    full = n.encode()
    if len(full) < 64: return n
    dot = full.rfind(b'.')
    ext = full[dot:] if dot > 0 else b''
    keep = 63 - len(ext)
    while keep > 0 and (full[keep] & 0xC0) == 0x80: keep -= 1
    return (full[:keep] + ext).decode()
want = {}
for e in f.entries(f.find('Docs')['cl']):
    if e['name'].lower().endswith('.txt') and not (e['attr'] & 0x10):
        s = 0
        for b in f.read(e): s = (s * 31 + b) & 0xFFFFFFFFFFFFFFFF
        want[trunc(e['name'])] = (e['size'], s)
got = {}
for l in open('build/fat_check.txt'):
    l = l.strip()
    if l.startswith('Docs:'): continue
    if l.startswith('Media:'): break
    n, size, s = l.rsplit(' ', 2)
    got[n] = (int(size.split('=')[1]), int(s.split('=')[1]))
assert set(want) == set(got), (set(want) ^ set(got))
for n, v in got.items():
    assert want.get(n) == v, (n, want.get(n), v)
print('C listing/contents agree with the Python reader for', len(got), 'files')
PY
if python3 -c "import PIL, numpy" 2>/dev/null; then
  python3 tools/img_check.py > build/img_check.txt || { grep -v "^ok" build/img_check.txt; exit 1; }
  tail -1 build/img_check.txt
else
  echo "(PIL/numpy missing: decoder comparison skipped)"
fi
echo "storage tests ok"
