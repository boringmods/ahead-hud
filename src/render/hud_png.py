"""Host only: draw hud_dump's recorded HUDTerminal calls as PNGs (one per Test Ahead HUD step) + a contact sheet.
Approximate HUD layout: street small on top, our picture (6WA box 70,20-170,120) on the left, the distance big beside it.
Usage: python3 -I hud_png.py calls.txt out_dir [--white] [--scale N] [--sheet name.png] [--guides] [--image WxH]
  --image WxH = the picture image the car reports (120x72 HUD, 176x126 cluster; run hud_dump with 'hud' / 'cluster'): only the
              part inside it is drawn (what the car shows), its edge as a thin outline, the texts to the right of it
  --guides  = draw the 6WA box, the cluster's visible part and the HUD's visible part (first car test) as thin outlines
  --white   = the cluster ignores the colours: every painted polygon / text white (the fallback check)
  --scale 1 = real HUD pixels (the 6WA picture box is 100 x 100), default 2 (zoomed for the sheet)"""
import sys, os
from PIL import Image, ImageDraw, ImageFont
args = sys.argv[1:]
src, out = args[0], args[1]
white = '--white' in args
scale = int(args[args.index('--scale') + 1]) if '--scale' in args else 2
sheetname = args[args.index('--sheet') + 1] if '--sheet' in args else 'sheet.png'
os.makedirs(out, exist_ok=True)
IMG = tuple(int(v) for v in args[args.index('--image') + 1].split('x')) if '--image' in args else None
# palette as MEASURED on a real F80 cluster (the parked test's colour check): 2 / 4 / 6 white, 3 dark grey,
# 5 / 8 / 10 orange-red, everything else (0, 1, 9, 12, 13, 16-31) shows nothing (black). cl_navd.h default roles: white 4, grey 3,
# amber 8, red 5, blue 4 (no blue exists). 7, 11, 14, 15 were cut off on the car: unknown (drawn hatched).
OR = (240, 80, 40)
PAL = {2: (255, 255, 255), 4: (255, 255, 255), 6: (255, 255, 255), 3: (90, 90, 90), 5: OR, 8: OR, 10: OR}
NONE = {0, 1, 9, 12, 13} | set(range(16, 32))
AMBER_TXT = OR
steps = {}
for l in open(src):
    p = l.rstrip('\n').split(' ', 2)
    st = steps.setdefault(int(p[0]), {'what': '', 'polys': [], 'fill': 4, 'texts': {}, 'tcol': {}, 'drawn': False})
    if p[1] == 'WHAT': st['what'] = p[2]; continue
    if p[1] == 'BAD': st['what'] += ' [BAD LINE]'; continue
    f, b = p[1], bytes.fromhex(p[2])
    h = b[0] << 8 | b[1]
    if f == '220' and h == 5: st['polys'] = []; st['drawn'] = True
    elif f == '21B' and h == 5: st['fill'] = b[2]
    elif f == '21B' and h in (2, 3, 4): st['tcol'][h] = b[2]
    elif f == '21D' and h == 5:
        n = b[5]; pts = [((b[6 + 4 * i] << 8 | b[7 + 4 * i]), (b[8 + 4 * i] << 8 | b[9 + 4 * i])) for i in range(n)]
        st['polys'].append((st['fill'], pts))
    elif f == '210':
        raw = b[3:]
        s = ''.join(chr(raw[i + 1]) for i in range(0, len(raw) - 1, 2) if raw[i + 1])
        st['texts'][h] = s
S = 4 * scale   # supersampling factor x output scale
def font(name, px):
    try: return ImageFont.truetype('/usr/share/fonts/truetype/dejavu/' + name, px)
    except Exception: return ImageFont.load_default()
small, unitf = font('DejaVuSans.ttf', 13 * S), font('DejaVuSans.ttf', 18 * S)
big = font('DejaVuSans-Bold.ttf', 34 * S)
files = []
prev_texts = {}; prev_polys = []; tcol = {}
for k in sorted(steps):
    st = steps[k]; t = dict(prev_texts); t.update(st['texts']); prev_texts = t; tcol.update(st['tcol'])
    textonly = 'texts only' in st['what']
    if not st['drawn'] and not textonly: st['polys'] = prev_polys   # an unchanged picture stays up
    if textonly: st['polys'] = []
    prev_polys = st['polys']
    W, H = (IMG[0] + 170, max(IMG[1], 100) + 4) if IMG else (330, 140)
    im = Image.new('RGB', (W * S, H * S), (8, 10, 14)); d = ImageDraw.Draw(im)
    # guides (not on the car): the 6WA box (grey), the part the F80 cluster shows (x <= 155, blue) and the part the HUD showed
    # in the first car test (~ (70,20)-(112,65), orange): the default SAFE region (70,20)-(110,60) sits inside both
    if '--guides' in args:
        d.rectangle([70 * S, 20 * S, 170 * S, 120 * S], outline=(45, 45, 45), width=S)
        d.rectangle([70 * S, 20 * S, 155 * S, 120 * S], outline=(30, 60, 110), width=S)
        d.rectangle([70 * S, 20 * S, 112 * S, 65 * S], outline=(110, 60, 20), width=S)
    for col, pts in st['polys']:
        if col in NONE and not white: continue   # shows nothing on the car
        c = (255, 255, 255) if white else PAL.get(col)
        if c is None:   # a palette index we do not know (colour check): a hatched square with its number
            xs = [x for x, _ in pts]; ys = [y for _, y in pts]
            d.polygon([(x * S, y * S) for x, y in pts], outline=(160, 160, 160), width=S)
            d.text(((min(xs) + 3) * S, (min(ys) + 3) * S), str(col), font=small, fill=(200, 200, 200)); continue
        d.polygon([(x * S, y * S) for x, y in pts], fill=c)
    if IMG:   # only the image shows on the car: blank what lies outside it, outline its edge
        d.rectangle([IMG[0] * S, 0, W * S, H * S], fill=(8, 10, 14)); d.rectangle([0, IMG[1] * S, W * S, H * S], fill=(8, 10, 14))
        d.rectangle([0, 0, IMG[0] * S - 1, IMG[1] * S - 1], outline=(50, 50, 60), width=max(1, S // 2))
    def tc(h, dflt):
        if white or h not in tcol: return dflt
        return AMBER_TXT if tcol[h] in (5, 8, 10) else PAL.get(tcol[h], dflt)
    tx = 70 if textonly else 188
    if IMG: tx = IMG[0] + 8
    d.text(((IMG[0] + 8 if IMG else 70) * S, 1 * S), t.get(2, ''), font=small, fill=tc(2, (235, 235, 235)))
    dist = t.get(3, ''); unit = t.get(4, '')
    dy = 40 if not textonly else 34
    d.text((tx * S, dy * S), dist, font=big, fill=tc(3, (255, 255, 255)))
    bw = d.textlength(dist, font=big)
    d.text((tx * S + bw + 6 * S, (dy + 14) * S), unit, font=unitf, fill=tc(4, (200, 200, 200)))
    im = im.resize((W * scale, H * scale), Image.LANCZOS)
    capf = font('DejaVuSans.ttf', 11 if scale <= 1 else 14)
    cap = Image.new('RGB', (W * scale, H * scale + 22), (0, 0, 0)); cap.paste(im, (0, 0))
    ImageDraw.Draw(cap).text((6, H * scale + 3), '%d/%d  %s' % (k + 1, len(steps), st['what']), font=capf, fill=(255, 210, 80))
    fn = os.path.join(out, 'step%02d.png' % (k + 1)); cap.save(fn); files.append(fn)
cols = 4
tw, th = (W * scale, H * scale + 22)
if scale > 1: tw, th = tw // 2, th // 2 + 6
rows = (len(files) + cols - 1) // cols
sheet = Image.new('RGB', (cols * tw, rows * th), (40, 40, 40))
for i, fn in enumerate(files):
    im = Image.open(fn)
    if im.size != (tw - 4, th - 4): im = im.resize((tw - 4, th - 4), Image.LANCZOS)
    sheet.paste(im, ((i % cols) * tw + 2, (i // cols) * th + 2))
sheet.save(os.path.join(out, sheetname))
print(len(files), 'shots ->', os.path.join(out, sheetname))
