"""Write guide.html from guide-style.html, a generated breadboard drawing, and guide-body.html. Run here: python3 make_guide.py"""
head = '<!DOCTYPE html>\n<meta name="viewport" content="width=device-width, initial-scale=1">\n' + open('guide-style.html').read()
style = ''

def X(c): return 120 + 24 * (c - 1)
ROWS = {'j': 90, 'i': 110, 'h': 130, 'g': 150, 'f': 170, 'e': 200, 'd': 220, 'c': 240, 'b': 260, 'a': 280}
def Y(r): return ROWS[r]
N = 17
o = []
A = o.append
A('<svg viewBox="0 0 760 430" role="img" aria-label="Breadboard wiring, row a at the bottom. The XIAO in columns 1 to 7, pins in rows h and d. A jumper from j3 to the plus rail. PC817 number 1 across the gap at columns 10 and 11, dot at e10. PC817 number 2 at columns 14 and 15, turned round, dot at f15. R1 4.7k from the plus rail to j10, R2 470 from the plus rail to j15, R3 4.7k from the plus rail to j14. Jumpers i2 to i11, b1 to h10, c2 to g14, c11 to c14. Three wires from a10, a11 and a15 to slots 2, 3 and 4 of the 5-pin plug on the controller; slots 1 and 5 stay empty.">')
A('<rect x="92" y="18" width="428" height="278" rx="6" fill="#f3f1ea" stroke="#cfc9bb"/>')
A('<rect x="92" y="182" width="428" height="8" fill="#e2ddd0"/>')
A('<line x1="104" y1="42" x2="508" y2="42" stroke="#c2412f" stroke-width="1.5"/>')
A('<text x="100" y="46" text-anchor="end" font-family="JetBrains Mono, monospace" font-size="11" font-weight="700" fill="#c2412f">+</text>')
for c in range(1, N + 1):
    A(f'<rect x="{X(c)-3}" y="53" width="6" height="6" rx="1" fill="#9d978a"/>')
    A(f'<text x="{X(c)}" y="31" text-anchor="middle" font-family="JetBrains Mono, monospace" font-size="7" fill="#8f8a80">{c}</text>')
    for r, y in ROWS.items():
        A(f'<rect x="{X(c)-3}" y="{y-3}" width="6" height="6" rx="1" fill="#9d978a"/>')
for r, y in ROWS.items():
    A(f'<text x="104" y="{y+3}" text-anchor="middle" font-family="JetBrains Mono, monospace" font-size="8" fill="#8f8a80">{r}</text>')
# XIAO
A('<rect x="68" y="158" width="34" height="34" rx="4" fill="#9aa0a6" stroke="#55595f"/>')
A('<text x="85" y="206" text-anchor="middle" class="s-small">USB</text>')
A(f'<rect x="{X(1)-12}" y="120" width="{X(7)-X(1)+24}" height="110" rx="8" fill="#e9ecef" stroke="#17201b" stroke-width="1.2"/>')
for c in range(1, 8):
    A(f'<circle cx="{X(c)}" cy="130" r="4" fill="#b9963c"/><circle cx="{X(c)}" cy="220" r="4" fill="#b9963c"/>')
def pl(c, y, t, col): A(f'<text x="{X(c)}" y="{y}" text-anchor="middle" font-family="JetBrains Mono, monospace" font-size="9" font-weight="700" fill="{col}">{t}</text>')
pl(1, 146, '5V', '#17201b'); pl(2, 146, 'GND', '#c2412f'); pl(3, 146, '3V3', '#c2412f')
pl(1, 210, 'D0', '#c2412f'); pl(2, 210, 'D1', '#c2412f')
A(f'<text x="{(X(1)+X(7))//2 + 12}" y="180" text-anchor="middle" font-family="JetBrains Mono, monospace" font-size="9" font-weight="700" fill="#17201b">XIAO · shield up</text>')
# chips
def chip(c1, dot_top, name, legs, dot_right=False):
    x0 = X(c1) - 12; w = 48
    for c in (c1, c1 + 1):
        A(f'<rect x="{X(c)-3}" y="167" width="6" height="6" fill="#b9bec4"/><rect x="{X(c)-3}" y="197" width="6" height="6" fill="#b9bec4"/>')
    A(f'<rect x="{x0}" y="174" width="{w}" height="22" rx="3" fill="#1d1f22" stroke="#55595f"/>')
    A(f'<circle cx="{x0+w-7 if dot_right else x0+7}" cy="{179 if dot_top else 191}" r="3" fill="#e9ecef"/>')
    # leg numbers: legs = (top-left, top-right, bottom-left, bottom-right)
    tl, tr, bl, br = legs
    A(f'<text x="{X(c1)+5}" y="{184}" text-anchor="middle" font-family="JetBrains Mono, monospace" font-size="8" font-weight="700" fill="#e9ecef">{tl}</text>')
    A(f'<text x="{X(c1+1) - (5 if dot_right else 0)}" y="{184}" text-anchor="middle" font-family="JetBrains Mono, monospace" font-size="8" font-weight="700" fill="#e9ecef">{tr}</text>')
    A(f'<text x="{X(c1)+5}" y="{194}" text-anchor="middle" font-family="JetBrains Mono, monospace" font-size="8" font-weight="700" fill="#e9ecef">{bl}</text>')
    A(f'<text x="{X(c1+1)}" y="{194}" text-anchor="middle" font-family="JetBrains Mono, monospace" font-size="8" font-weight="700" fill="#e9ecef">{br}</text>')
chip(10, False, '#1', ('4', '3', '1', '2'))
chip(14, True, '#2', ('2', '1', '3', '4'), dot_right=True)   # turned round: dot top right, legs counter-clockwise
A(f'<text x="{X(10)+12}" y="318" text-anchor="middle" class="s-small"></text>')
# resistors rail -> j
def res(c, bands):
    x = X(c)
    A(f'<path d="M{x} 56 V90" stroke="#8f7c55" stroke-width="2" fill="none"/>')
    A(f'<rect x="{x-5}" y="66" width="10" height="18" rx="4" fill="#c9b48a" stroke="#8f7c55"/>')
    for i, b in enumerate(bands):
        A(f'<rect x="{x-5}" y="{68+i*4}" width="10" height="2" fill="{b}"/>')
Y4K7 = ['#e2c72a', '#7a3fa0', '#17201b', '#6b4f2a']   # yellow violet black brown
Y470 = ['#e2c72a', '#7a3fa0', '#17201b', '#17201b']   # yellow violet black black
res(10, Y4K7); res(15, Y470); res(14, Y4K7)
A(f'<text x="{X(10)-8}" y="79" text-anchor="end" class="s-hot">R1 4.7k</text>')
A(f'<text x="{X(14)-8}" y="79" text-anchor="end" class="s-hot">R3 4.7k</text>')
A(f'<text x="{X(15)+8}" y="79" text-anchor="start" class="s-hot">R2 470</text>')
# 3V3 to rail
A(f'<path d="M{X(3)} 90 V56" stroke="#c2412f" stroke-width="3" stroke-linecap="round" fill="none"/>')
dot = lambda x, y: A(f'<circle cx="{x}" cy="{y}" r="4" fill="#3b3f44"/>')
dot(X(3), 90); dot(X(3), 56)
def wire(d, col, ends):
    A(f'<path d="{d}" stroke="{col}" stroke-width="3" stroke-linecap="round" stroke-linejoin="round" fill="none"/>')
    for e in ends: dot(*e)
# GND i2 -> i11
wire(f'M{X(2)} 110 Q{(X(2)+X(11))//2} 96 {X(11)} 110', '#8a5cc2', [(X(2), 110), (X(11), 110)])
# D0 b1 -> h10
wire(f'M{X(1)} 260 V306 H{X(9)+12} V130 H{X(10)}', '#3b6fb6', [(X(1), 260), (X(10), 130)])
# D1 c2 -> g15
wire(f'M{X(2)} 240 V314 H{X(13)+12} V150 H{X(14)}', '#1f9aa0', [(X(2), 240), (X(14), 150)])
# COM join c11 -> c15
wire(f'M{X(11)} 240 Q{(X(11)+X(14))//2} 228 {X(14)} 240', '#55595f', [(X(11), 240), (X(14), 240)])
# the 5-pin XH plug on the controller: only slots 2, 3 and 4 have wires
HX = {5: 590, 4: 624, 3: 658, 2: 692, 1: 726}
A('<rect x="572" y="318" width="172" height="26" rx="3" fill="#f2f0ea" stroke="#8f8a80"/>')
A('<text x="658" y="270" text-anchor="middle" class="s-label">5-pin XH plug, on the controller</text>')
A('<text x="658" y="286" text-anchor="middle" class="s-small">three wires, in the middle slots</text>')
for n, x in HX.items():
    A(f'<rect x="{x-5}" y="326" width="10" height="10" rx="1" fill="#0d0e10" stroke="#8f8a80"/>')
    lbl = {5: 'AC', 4: 'RX', 3: 'COM', 2: 'TX', 1: 'AC'}[n]
    A(f'<text x="{x}" y="300" text-anchor="middle" font-family="JetBrains Mono, monospace" font-size="9" font-weight="700" fill="var(--fg)">{lbl}</text>')
    A(f'<text x="{x}" y="312" text-anchor="middle" font-family="JetBrains Mono, monospace" font-size="9" fill="var(--muted)">{n}</text>')
for n in (5, 1):
    A(f'<rect x="{HX[n]-10}" y="321" width="20" height="20" rx="3" class="s-ac"/>')
    if n == 5:
        A(f'<text x="566" y="335" text-anchor="end" class="s-stop">no wire</text>')
    else:
        A(f'<text x="{HX[n]}" y="362" text-anchor="middle" class="s-stop">no wire</text>')
wire(f'M{X(15)} 280 V372 H{HX[4]} V338', '#8a5cc2', [(X(15), 280)])
wire(f'M{X(11)} 280 V388 H{HX[3]} V338', '#2e9a5a', [(X(11), 280)])
wire(f'M{X(10)} 280 V404 H{HX[2]} V338', '#e07a2e', [(X(10), 280)])
A(f'<text x="{X(15)+8}" y="366" class="s-small">a15 → slot 4 (≈3.3 V)</text>')
A(f'<text x="{X(11)+8}" y="384" class="s-small">a11 → slot 3, the middle</text>')
A(f'<text x="{X(10)-4}" y="420" class="s-hot">a10 → slot 2</text>')
A(f'<text x="{X(10)+30}" y="215" class="s-small" text-anchor="start"></text>')
A(f'<text x="530" y="176" class="s-small">#2: dot at f15</text>')
A(f'<text x="530" y="208" class="s-small">#1: dot at e10</text>')
A('</svg>')
svg = '\n    '.join(o)

body = open('guide-body.html').read().replace('@@SVG@@', svg)
open('guide.html', 'w').write(head + style + '\n' + body)
print('ok')
