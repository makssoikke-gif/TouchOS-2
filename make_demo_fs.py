#!/usr/bin/env python3
"""Fill a formatted image (build/fat_test format IMG) with demo documents and photos for the simulator scenario."""
import io, math, random, sys, os
sys.path.insert(0, os.path.dirname(__file__))
from fatimg import Fat
from PIL import Image, ImageDraw

def scene(w, h):
    im = Image.new('RGB', (w, h)); px = im.load()
    for y in range(h):
        for x in range(w):
            px[x, y] = (int(255 * x / w), int(255 * y / h), int(127 + 127 * math.sin(x / 40.0 + y / 55.0)))
    d = ImageDraw.Draw(im)
    d.rectangle([2, 2, w - 3, h - 3], outline=(255, 255, 255), width=4)          # the corners must stay visible on the round screen
    d.ellipse([w // 3, h // 3, 2 * w // 3, 2 * h // 3], fill=(250, 210, 60))
    d.text((w // 3 + 10, h // 2), "TouchOS", fill=(0, 0, 0))
    return im

doc = ('[green]TouchOS 2.0 — Docs\n[white]Привет, мир! Это тест чтения.\nÖö Ää Åå — шведский; Łódź; ñ é ü ß ø\n'
       'Формулы: ½ ¼ ± × ÷ ≤ ≥ ≠ ∞ √ π  → ← ↑ ↓  € £ ¥\nНеизвестный символ: 中 и 😀\n\n'
       '[red]красный [green]зелёный [blue]синий [yellow]жёлтый [white]белый\n[red]Заглавные: АБВГД Ёё ЯЮЭ абвгд\n[white]\n')
doc += ''.join('[%s]Строка %03d: плавная прокрутка длинного текста, line %03d of the scroll test.\n' % (['white', 'cyan', 'yellow'][i % 3], i, i) for i in range(1, 120))
f = Fat(sys.argv[1])
f.add('Docs', 'Тест чтения.txt', doc.encode('utf-8'))
f.add('Docs', 'win1251.txt', '[yellow]Windows-1251: Привет, мир!\n[white]Съешь ещё этих мягких французских булок.\n'.encode('cp1251'))
f.add('Docs', 'utf16.txt', b'\xff\xfe' + '[green]UTF-16 LE: Привет ö ä å\n'.encode('utf-16le'))
for name, size, fmt, kw in (('landscape.jpg', (1600, 1000), 'JPEG', {'quality': 85}), ('portrait.png', (500, 800), 'PNG', {}), ('small.jpg', (120, 80), 'JPEG', {})):
    b = io.BytesIO(); scene(*size).save(b, fmt, **kw); f.add('Media', name, b.getvalue())
full = open(os.path.join(os.path.dirname(__file__), '..', 'build', '_land.jpg'), 'rb').read() if False else None
b = io.BytesIO(); scene(1600, 1000).save(b, 'JPEG', quality=85); data = b.getvalue()
f.add('Media', 'broken.jpg', data[:len(data) * 2 // 5])                     # cut off: shows the top part
b = io.BytesIO(); scene(640, 480).save(b, 'JPEG', progressive=True); f.add('Media', 'progressive.jpg', b.getvalue())   # must be refused politely
f.save(); print('demo files:', f.verify())
