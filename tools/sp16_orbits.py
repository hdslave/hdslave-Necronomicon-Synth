"""Fit the Liquid Light metalwork and thermal apertures to the SP-16. Standard library only."""
from math import atan2, cos, hypot, sin, tau
from pathlib import Path
import sys


def mix(a, b, t):
    t = min(1, max(0, t))
    return tuple(round(i + (j - i) * t) for i, j in zip(a, b))


def stroke(d, width=1):
    return min(1, max(0, (width + 1) / 2 - abs(d)))


ground = (18, 11, 52)
silver = (227, 209, 245)


def sheet(name, height):
    """Bilinear sampler for the original 320-pixel-wide MPC panel artwork."""
    data = (Path(__file__).resolve().parents[1] / 'assets/liquid-light' / name).read_bytes()
    header = f'P6\n320 {height}\n255\n'.encode()
    if not data.startswith(header) or len(data) != len(header) + 960 * height:
        raise ValueError(f'Unexpected sheet dimensions for {name}')
    pixels = data[len(header):]

    def sample(x, y):
        x = min(319, max(0, x))
        y = min(height - 1, max(0, y))
        left, top = min(int(x), 318), min(int(y), height - 2)
        i = 3 * (top * 320 + left)
        u, v = x - left, y - top
        a = mix(pixels[i:i+3], pixels[i+3:i+6], u)
        i += 960
        return mix(a, mix(pixels[i:i+3], pixels[i+3:i+6], u), v)
    return sample


def metal(a, fraction):
    """Lavender and pink reflections along a polished edge."""
    v = .5 + .24*cos(2*a + 1) + .21*cos(5*a - .5) + .09*sin(13*a)
    v += .27*sin(4.4*fraction) + .10*cos(9.9*fraction)
    return mix((47, 32, 71), (255, 236, 253), v)


def dial(thorn, x, y):
    # The silver arches are continuous across four separately repainted wheels.
    # MPC centres are 43,121,199,277. Align them with the 112 px touch columns.
    u = 42.5 + (x - 55.5) * 78 / 112
    dx, dy = x % 112 - 55.5, y - 49.5
    r = hypot(dx, dy)
    # Preserve the full upper arch where the clock rim curves away at the sides.
    crown = 9 + 12 * (dx/56)**2
    if y < crown:
        v = y * 19 / crown
    else:
        v = 19 + (y-crown) * 28.5 / (49.5-crown) if y < 49.5 else 47.5 + dy * 29.5 / 46.5
    color = thorn(u, v)
    if r < 40.5:
        a = atan2(dx, -dy)
        color = mix((30, 19, 48), metal(a, r), .78*stroke(r-36.5, 1))
        # Retain the clock scale just inside the original thorn frame.
        tick = a * 60 / tau
        major = round(tick) % 5 == 0
        mark = stroke(4*(tick-round(tick)), 1.4 if major else .8)
        color = mix(color, silver, mark * stroke(r-38.7, 2.6 if major else 1.1))
    return color


def divider(thorn, x, y, row):
    # Dark, selected and editing plates occupy the last three bands of the sheet.
    return thorn((x+.5)*80/112-.5 + 80, row + y*13/20)


def cartouche(x, y, selected):
    # Engraved legends on smoked glass with pale violet enamel on the current tab.
    u = abs(x - 43)
    d = min(40-u, y-3-.0029*u*u, 37-y)
    c = mix(ground, (53, 37, 72), .65 + .29*cos(y*.1))
    if d >= 0 and selected:
        c = mix((161, 134, 194), (239, 226, 255), .66+.28*cos(y*.12))
    c = mix(c, metal(x*.06, y*.1), stroke(d, 1.5))
    if u >= 39:
        c = mix(c, silver, .75*stroke(abs(u-40)+abs(y-21)-3))
    if y in (0, 40):
        c = metal(x*.05, y)
    return c


# Engraved small capitals for the six tab legends. Strokes are expressed in a twelve-pixel cap height.
def capital(ch):
    strokes = []
    def path(weight, *pts):
        for a,b in zip(pts, pts[1:]):
            strokes.append((*a, *b, weight))
    def serif(x, y):
        path(.95, (x-1.7,y), (x+1.7,y))
    def stem(x):
        serif(x, 0)
        serif(x, 12)
        path(2, (x,0), (x,12))
    def oval(start, stop):
        points = [(5+4.35*cos(t/16*tau), 6+6*sin(t/16*tau)) for t in range(start,stop+1)]
        for n,(a,b) in enumerate(zip(points,points[1:])):
            path(1+cos((n+start+.5)/16*tau)**2, a, b)
    if ch=='I':
        stem(2)
    if ch=='H':
        stem(2)
        stem(10)
        path(1,(2,6),(10,6))
    if ch in 'EFL':
        stem(2)
        if ch!='L':
            path(1,(2,0),(8.5,0),(9.2,2))
            path(1,(2,5.6),(7,5.6))
            path(1,(7,4.3),(7,7))
        if ch!='F':
            path(1,(2,12),(8.5,12),(9.4,10))
    if ch in 'PR':
        stem(2)
        path(1,(2,0),(6,0),(8,.7))
        path(1.9,(8,.7),(9,2),(9,4),(7.7,5.5))
        path(1,(7.7,5.5),(6,6),(2,6))
        if ch=='R':
            path(1.9,(5,6),(9,11.6))
            path(1,(9,11.6),(11,12))
    if ch in 'OQC':
        oval(2,14) if ch=='C' else oval(0,16)
        if ch=='Q':
            path(1.4,(5,10),(8,13),(11,14))
        if ch=='C':
            path(1,(8.1,.1),(8.4,3))
    if ch in 'XV':
        path(1.9,(1.6,0),(9,12) if ch=='X' else (5.6,12))
        path(1,(10,0),(1.4,12) if ch=='X' else (5.6,12))
        for x in (1.6,10):
            serif(x,0)
            if ch=='X':
                serif(x,12)
    if ch=='A':
        path(1,(1,12),(5.5,0))
        path(1.9,(5.5,0),(10,12))
        path(1,(2.5,8),(8.5,8))
        serif(1,12)
        serif(10,12)
    if ch=='M':
        path(1,(1.5,12),(1.5,0))
        path(1.8,(1.5,0),(6.7,11))
        path(1,(6.7,11),(11.5,0))
        serif(1.5,0)
        serif(1.5,12)
        stem(11.5)
    if ch=='S':
        path(1,(8,2.5),(7,1),(5,0),(3,0),(1.5,.8),(.8,2.3))
        path(2,(.8,2.3),(1.3,4),(7.4,7.6),(8,9.5))
        path(1,(8,9.5),(7.5,11),(6,12),(3,12),(1,11),(.4,9.5))
    if ch=='T':
        stem(5.5)
        path(1,(.5,2),(.9,0),(10,0),(10.6,2))
    if ch=='Y':
        path(1.9,(1.5,0),(5.5,6.5),(5.5,12))
        path(1,(5.5,6.5),(10,0))
        serif(1.5,0)
        serif(10,0)
        serif(5.5,12)
    if ch=='U':
        path(2,(2,0),(2,8),(2.6,10))
        path(1,(2.6,10),(4,11.6),(6.5,12),(9,11),(10,9),(10,0))
        serif(2,0)
        serif(10,0)
    if ch=='N':
        path(1,(2,12),(2,0))
        path(1.8,(2,0),(10,12))
        path(1,(10,12),(10,0))
        for x,y in ((2,0),(2,12),(10,0)):
            serif(x,y)
    if ch=='K':
        stem(2)
        path(1,(2,6.5),(9,0))
        path(1.9,(4.5,4.5),(10,12))
        serif(9,0)
        serif(10,12)
    if ch=='G':
        oval(2,14)
        path(1,(8.1,.1),(8.4,3))
        path(1.8,(8.5,7),(8.5,11))
        serif(8.5,7)
    if ch=='-':
        path(1,(1,6),(6,6))
    if ch=='1':
        path(1,(1,2),(4,0))
        path(2,(4,0),(4,12))
        path(1,(1,12),(7,12))
    if ch=='2':
        path(1,(1,2),(2,1),(3.5,0),(5.8,0),(7,1))
        path(2,(7,1),(7.5,3),(7,5))
        path(1,(7,5),(1,11.5))
        path(1.8,(1,11.5),(8,11.5))
    if ch=='3':
        path(1,(1,1.5),(3,0),(6,0),(7,1))
        path(2,(7,1),(7,4),(5,5.5))
        path(1,(3,6),(6,6),(7.5,7.5))
        path(2,(7.5,7.5),(7.5,10),(6,11.5))
        path(1,(6,11.5),(3,12),(1,11))
    if ch=='4':
        path(1,(8,0),(1,8),(10,8))
        path(1.9,(7,1.5),(7,12))
        serif(7,12)
    assert strokes, ch
    return strokes


def lettering(text, limit=64):
    tile = [[0]*87 for _ in range(17)]
    widths = dict(M=15, H=14, I=6, Y=12, S=11, C=11, L=11, E=11, F=11)
    widths.update({'1':10, '2':10, '3':10, '4':11, '-':8, ' ':4})
    advance = [widths.get(ch, 13) for ch in text]
    # Fit RHYTHM and FILTER inside the frame, clear of the corner ornaments.
    scale = min(1, limit/sum(advance))
    left = (87-sum(advance)*scale+1)/2
    for ch,width in zip(text,advance):
        if ch==' ':
            left += width*scale
            continue
        for ax,ay,bx,by,weight in capital(ch):
            ax, bx = left+scale*ax, left+scale*bx
            dx, dy = bx-ax, by-ay
            for j in range(17):
                for i in range(int(left)-1, int(left+scale*width)+2):
                    x,y = i-ax,j-1-ay
                    t = min(1,max(0,(x*dx+y*dy)/(dx*dx+dy*dy)))
                    alpha = round(255*stroke(hypot(x-dx*t, y-dy*t), weight))
                    tile[j][i] = max(tile[j][i], alpha)
        left += width*scale
    return [v for row in tile for v in row]


def mount(controls, x, y):
    # Use the sequencer frame's original corner points without stretching
    # the narrow border. Its central spike separates the label from the steps.
    if x < 10:
        u = x
    elif x > 293:
        u = 158 - (303-x)
    else:
        u = 10 + (x-10)*36/58 if x <= 68 else 46 + (x-68)*102/225
    # Extend only the quiet area below the point, clear of pitch and level text.
    v = min(y*.8, 16) if y < 44 else max(16, 26-(88-y)*.8)
    return controls(u, 42+v)


def strip(controls, x, y):
    # Keep the forked ends of the MPC knob surround. The legend belongs to DriftOS.
    u = x*105/129
    v = 15 + y*26/28
    return mix((34, 25, 47), controls(u, v), .69)


def socket(x, y, lit):
    # A raised silver ferrule. The centre is painted with the sequencer's enamel.
    x,y=x-12,y-12
    r=hypot(x,y)
    if r>12:
        return ground
    a = atan2(x, -y)
    if r>9:
        return mix(ground, metal(a,r), .91 if lit else .6)
    return mix(ground, (113,86,140), .8*stroke(r-8.5))


def key(controls, x, y, active):
    # Match the MPC clock readout and the lilac selection plate.
    u, v = x*72/107, y*35/29
    c = controls(212+u, v)
    border = min(x, 107-x, y, 29-y, (min(x,107-x) + min(y,29-y) - 5)*.71)
    if border < 0:
        return ground
    if border <= 1.5:
        return metal(x*.06, border)
    if active:
        return mix((157,128,188), (248,236,255), .71+.2*cos(y*.14)+.06*sin(x*.07))
    return mix(c, (35,24,47), .64)


def emit(f, name, data):
    f.write('inline constexpr unsigned char ' + name + '[] = {\n')
    for i in range(0, len(data), 32):
        f.write(','.join(map(str, data[i:i+32])) + ',\n')
    f.write('};\n')


def main(dest):
    thorn = sheet('silver-thorn.ppm', 138)
    controls = sheet('controls.ppm', 238)
    with Path(dest).open('w') as f:
        f.write('// Generated by tools/sp16_orbits.py\n#pragma once\nnamespace necronomicon::sp16::orbits {\n')
        emit(f, 'strip', [v for y in range(29) for x in range(130) for v in strip(controls, x, y)])
        for active in (False, True):
            emit(f, 'selectedTab' if active else 'tab', [v for y in range(42) for x in range(87)
                                                       for v in cartouche(x, y, active)])
        emit(f, 'legends', [a for word in ('RHYTHM', 'SEQ', 'VCO', 'MIX', 'FILTER', 'AMP')
                            for a in lettering(word)])
        # The permanent markings for the control modules, centred in independent masks.
        for name,word in [('seqOne','SEQ 1'), ('seqTwo','SEQ 2'), ('vcoOne','VCO 1'), ('vcoTwo','VCO 2'),
                          ('run','RUN'), ('stop','STOP'), ('trigger','TRIGGER')]:
            emit(f, name, lettering(word, 48 if word[-1].isdigit() else 70))
        emit(f, 'banks', [a for word in ('R1-R2','R3-R4','CLOCK','SEQ 1','SEQ 2','ROUTE',
                                          'VCO 1','VCO 2','TUNE','MIX','FILTER','AMP')
                          for a in lettering(word, 66)])
        emit(f, 'casework', [v for y in range(89) for x in range(304) for v in mount(controls, x, y)])
        for active in (False, True):
            emit(f, 'socketOn' if active else 'socket', [v for y in range(25) for x in range(25)
                                                         for v in socket(x,y,active)])
            emit(f, 'litKey' if active else 'key', [v for y in range(30) for x in range(108)
                                                    for v in key(controls, x, y, active)])
        emit(f, 'dial', [v for y in range(97) for x in range(448) for v in dial(thorn, x, y)])
        for name, row in [('divisor', 78), ('selectedDivisor', 110), ('editDivisor', 124)]:
            emit(f, name, [v for y in range(21) for x in range(112) for v in divider(thorn, x, y, row)])
        # Sample the engine's one-shot envelope from the peak outwards, both ways.
        emit(f, 'rise', [round(37 * 1.25 * (1 - 5**(i/256-1))) for i in range(257)])
        emit(f, 'fall', [round(37 * .001**(i/256)) for i in range(257)])
        # Bend the thermal palette towards its narrow reflection at the crest
        # and away again in the wake. Keep cool glass and hot cores on their own
        # sides of the reflection, and never sample the transparent entry.
        emit(f, 'crest', [max(1, i + max(-28, min(32, round(.55*(136-i))))) for i in range(256)])
        emit(f, 'wake', [max(1, min(255, i + max(-24, min(23, round(.45*(i-136))))))
                         for i in range(256)])
        # Quarter-pixel distance from the leg at twelve, fixed as the glass turns.
        # Values outside the circular aperture are unused.
        emit(f, 'radius', [min(255, round(4*hypot(x-35.5, y-14.5)))
                           for y in range(72) for x in range(72)])
        emit(f, 'inset', [next(x for x in range(36) if hypot(x-35.5, y-35.5) <= 36) for y in range(72)])
        f.write('}\n')


if __name__ == '__main__':
    main(sys.argv[1])
