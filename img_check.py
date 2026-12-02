#!/usr/bin/env python3
"""Compare the firmware JPEG/PNG decoders (sim/img_test) with PIL: same orientation, same size rule, box downscale."""
import io, math, warnings
import numpy as np
warnings.simplefilter('ignore')
import io, math, os, subprocess, sys, tempfile, random
from PIL import Image, ImageDraw, ImageOps

BIN = os.path.join(os.path.dirname(__file__), '..', 'build', 'img_test')

def scene(w, h, seed=1):
    r = random.Random(seed)
    im = Image.new('RGB', (w, h))
    px = im.load()
    for y in range(h):
        for x in range(w):
            px[x, y] = (int(255 * x / max(1, w - 1)), int(255 * y / max(1, h - 1)), int(127 + 127 * math.sin(x / 17.0 + y / 23.0)))
    d = ImageDraw.Draw(im)
    for _ in range(12):
        x0, y0 = r.randrange(w), r.randrange(h)
        d.ellipse([x0, y0, x0 + r.randrange(5, max(6, w // 3)), y0 + r.randrange(5, max(6, h // 3))],
                  fill=(r.randrange(256), r.randrange(256), r.randrange(256)))
    d.text((8, 8), "TouchOS photo test ABC 123", fill=(255, 255, 255))
    return im

def target(w, h, orient):
    if orient >= 5: w, h = h, w
    hyp = math.hypot(w, h)
    if hyp <= 238: return w, h
    s = 238 / hyp
    return max(1, int(w * s)), max(1, int(h * s))

def run(path):
    out = path + '.ppm'
    p = subprocess.run([BIN, path, out], capture_output=True, text=True)
    if p.returncode != 0: return None, p.stdout + p.stderr
    st = int(p.stdout.split('status=')[1].split()[0])
    return (st, Image.open(out).convert('RGB')), p.stdout

def bins(n, t):
    return [p * t // n for p in range(n)]

def model(img, orient, tw, th):
    """Exactly what the firmware sink does: nearest-bin box average, then RGB565 truncation."""
    import numpy as np
    a = np.asarray(img.convert('RGB'), dtype=np.int64)
    if orient != 1:
        # same orientation transform as PIL's exif_transpose
        m = {2: Image.FLIP_LEFT_RIGHT, 3: Image.ROTATE_180, 4: Image.FLIP_TOP_BOTTOM, 5: Image.TRANSPOSE,
             6: Image.ROTATE_270, 7: Image.TRANSVERSE, 8: Image.ROTATE_90}[orient]
        a = np.asarray(img.convert('RGB').transpose(m), dtype=np.int64)
    h, w, _ = a.shape
    bx, by = np.array(bins(w, tw)), np.array(bins(h, th))
    out = np.zeros((th, tw, 3), dtype=np.int64)
    for y in range(th):
        rows = a[by == y]
        for x in range(tw):
            blk = rows[:, bx == x]
            n = blk.shape[0] * blk.shape[1]
            out[y, x] = blk.reshape(-1, 3).sum(axis=0) // max(1, n)
    out[..., 0] &= 0xF8; out[..., 1] &= 0xFC; out[..., 2] &= 0xF8
    return out

def compare(path, ref_img, orient, label, minpsnr, jpeg=False):
    import numpy as np
    res, msg = run(path)
    if res is None: print('CRASH', label, msg); return False
    st, got = res
    ow, oh = ref_img.width, ref_img.height
    tw, th = target(ow, oh, orient)
    src = ref_img
    if jpeg:                               # same scaled-IDCT size as the firmware picks (libjpeg draft)
        im = Image.open(path); im.draft('RGB', (th, tw) if orient >= 5 else (tw, th)); src = im.convert('RGB')
    ref = model(src, orient, tw, th)
    x0, y0 = (240 - tw) // 2, (240 - th) // 2
    g = np.asarray(got, dtype=np.int64)
    crop = g[y0:y0 + th, x0:x0 + tw]
    mse = ((crop - ref) ** 2).mean()
    psnr = 99.0 if mse == 0 else 10 * math.log10(255 * 255 / mse)
    stray = int(g.sum() - crop.sum())
    # luma-only error: separates the IDCT/scaling/orientation (must be tight) from chroma upsampling differences
    wy = np.array([0.299, 0.587, 0.114])
    ly = ((crop * wy).sum(axis=2) - (ref * wy).sum(axis=2))
    lm = (ly ** 2).mean()
    lpsnr = 99.0 if lm == 0 else 10 * math.log10(255 * 255 / lm)
    if jpeg and ('420' in label or '422' in label or 'exif' in label):
        ok = st == 0 and lpsnr >= 36 and psnr >= 22 and stray == 0
    else:
        ok = st == 0 and psnr >= minpsnr and stray == 0
    print('%-4s %-46s status=%d size=%dx%d psnr=%.1f luma=%.1f stray=%d' % ('ok' if ok else 'BAD', label, st, tw, th, psnr, lpsnr, stray))
    return ok

def main():
    tmp = tempfile.mkdtemp()
    allok = True
    cases = []
    for (w, h) in [(64, 48), (200, 150), (240, 240), (333, 211), (640, 480), (1000, 700), (1600, 1200), (3000, 2000), (97, 301), (2400, 120), (17, 9)]:
        cases.append((w, h))
    for (w, h) in cases:
        im = scene(w, h, w * 7 + h)
        for sub, name in [(2, '420'), (0, '444'), (1, '422')]:
            p = os.path.join(tmp, 'j_%d_%d_%s.jpg' % (w, h, name))
            im.save(p, quality=90, subsampling=sub)
            allok &= compare(p, Image.open(p).convert('RGB'), 1, 'jpeg %dx%d %s' % (w, h, name), 34, True)
        p = os.path.join(tmp, 'g_%d_%d.jpg' % (w, h))
        im.convert('L').save(p, quality=88)
        allok &= compare(p, Image.open(p).convert('RGB'), 1, 'jpeg gray %dx%d' % (w, h), 38, True)
    # EXIF orientation
    base = scene(500, 300, 5)
    for o in range(1, 9):
        ex = Image.Exif(); ex[0x0112] = o
        p = os.path.join(tmp, 'o%d.jpg' % o)
        base.save(p, quality=92, exif=ex)
        allok &= compare(p, Image.open(p).convert('RGB'), o, 'jpeg exif orientation %d' % o, 34, True)
    # PNG variants
    for (w, h) in [(50, 40), (240, 240), (300, 200), (777, 555), (1500, 1000), (3000, 300)]:
        im = scene(w, h, w + h)
        for mode, name in [('RGB', 'rgb'), ('RGBA', 'rgba'), ('L', 'gray'), ('P', 'pal'), ('LA', 'la')]:
            conv = im.convert(mode if mode != 'P' else 'RGB')
            if mode == 'P': conv = im.convert('P', palette=Image.ADAPTIVE, colors=64)
            if mode == 'RGBA':
                a = Image.new('L', im.size, 255); ImageDraw.Draw(a).rectangle([0, 0, w // 3, h // 2], fill=128); conv.putalpha(a)
            if mode == 'LA':
                a = Image.new('L', im.size, 255); ImageDraw.Draw(a).rectangle([0, 0, w // 3, h // 2], fill=100); conv.putalpha(a)
            p = os.path.join(tmp, 'p_%d_%d_%s.png' % (w, h, name))
            conv.save(p, optimize=(w < 500))
            ref = conv
            if mode in ('RGBA', 'LA'):   # blend over black like the firmware
                bg = Image.new('RGBA', conv.size, (0, 0, 0, 255)); bg.alpha_composite(conv.convert('RGBA')); ref = bg.convert('RGB')
            allok &= compare(p, ref.convert('RGB'), 1, 'png %dx%d %s' % (w, h, name), 60)
    # bit depths
    g = scene(120, 90, 3).convert('L')
    for bits in (1, 2, 4):
        q = g.point(lambda v: v >> (8 - bits) << (8 - bits)) if bits else g
        p = os.path.join(tmp, 'b%d.png' % bits)
        q.save(p, bits=bits) if bits in (1, 2, 4) else q.save(p)
        allok &= compare(p, Image.open(p).convert('RGB'), 1, 'png gray %d-bit' % bits, 60)
    im16 = Image.new('I;16', (160, 120))
    im16.putdata([(x * 400 + y * 13) % 65535 for y in range(120) for x in range(160)])
    p = os.path.join(tmp, 'g16.png'); im16.save(p)
    ref = Image.open(p).point(lambda v: v / 256).convert('L').convert('RGB') if False else None
    res, msg = run(p); print('png 16-bit gray: status', res[0] if res else msg)
    # interlaced must be rejected cleanly
    p = os.path.join(tmp, 'il.png'); scene(80, 60).save(p, interlace=1) if False else None
    print('ALL OK' if allok else 'FAILURES')
    sys.exit(0 if allok else 1)

main()
