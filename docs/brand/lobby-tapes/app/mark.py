"""The tape as the app's logo, in three drawings, because one can't work at every size.

large   100 x 64   from about 90 px wide: the lettering, stripes, wear
medium   48 x 32   from 24 to 90 px wide: no lettering
small    16 x 16   for 16 to 24 px: every edge sits on a whole pixel
Everything is plain shapes, so the app can draw it itself (Direct2D), like the old mark.   python3 mark.py <out folder> <font folder>
"""
import glob, math, os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from logos import text_path
C = dict(shell="#3b3530", rim="#8a8074", trap="#4a433c", dark="#1b1714", label="#f0e5ca", red="#d1452a", orange="#e27c2e", yellow="#e8b233", ink="#221c18", hub="#efe3c6", pack="#5b3826", play="#f0e5ca")


def hub(x, y, r, cls="", teeth=6):
    t = "".join(f'<rect x="{-r*.13:.2f}" y="{-r*.80:.2f}" width="{r*.26:.2f}" height="{r*.42:.2f}" fill="{C["hub"]}" transform="rotate({i*360/teeth:g})"/>' for i in range(teeth))
    return f'<g transform="translate({x} {y})"><g class="{cls}"><circle r="{r}" fill="{C["hub"]}"/><circle r="{r*.66:.2f}" fill="{C["dark"]}"/>{t}</g></g>'


def large(title, wound=.3, cls="reel", ident="a"):
    """wound: 0 = all of the tape on the left reel, 1 = all of it on the right."""
    L, R = math.sqrt(15.5 ** 2 * (1 - wound) + 7.4 ** 2 * wound), math.sqrt(15.5 ** 2 * wound + 7.4 ** 2 * (1 - wound)); s = []
    a = s.append
    a(f'<defs><clipPath id="l{ident}"><rect x="-45" y="-28" width="90" height="42.5" rx="3"/></clipPath><clipPath id="w{ident}"><rect x="-30" y="-8.8" width="60" height="17.4" rx="1.6"/></clipPath></defs>')
    a(f'<rect x="-49.6" y="-31.6" width="99.2" height="63.2" rx="4.2" fill="{C["shell"]}" stroke="{C["rim"]}" stroke-width=".8"/>')
    a(f'<path d="M-46 -31.1H46" stroke="#b5aa9b" stroke-width=".5" stroke-linecap="round" opacity=".7"/><path d="M-31 19.5H31L35 31.2H-35Z" fill="{C["trap"]}"/><path d="M-31 19.5H31" stroke="#756b60" stroke-width=".5"/>')
    for x, y, r in ((-24, 26.8, 1.7), (24, 26.8, 1.7), (-10, 27.6, 1.3), (10, 27.6, 1.3)): a(f'<circle cx="{x}" cy="{y}" r="{r}" fill="{C["dark"]}"/>')
    for x, y in ((-47, -29), (47, -29), (-47, 28.8), (47, 28.8)): a(f'<circle cx="{x}" cy="{y}" r="1.15" fill="#a89d8e"/><path d="M{x-.7} {y}h1.4M{x} {y-.7}v1.4" stroke="{C["dark"]}" stroke-width=".3"/>')
    a(f'<g clip-path="url(#l{ident})"><rect x="-45" y="-28" width="90" height="42.5" fill="{C["label"]}"/>')
    for y, h, c in ((-10.4, .8, "red"), (-6.6, 1, "red"), (-3.4, 1.6, "red"), (.4, 2.4, "red"), (4.4, 3.4, "orange"), (9.2, 5.4, "yellow")): a(f'<rect x="-45" y="{y}" width="90" height="{h}" fill="{C[c]}"/>')
    a(f'<path d="M-40 -13H40" stroke="#b9ab8f" stroke-width=".3"/><path d="{title}" fill="{C["ink"]}"/>')
    a('<path d="M45 -20L39 -22.4L36.5 -25L31 -28" fill="none" stroke="#c9b993" stroke-width=".35"/><path d="M-45 8L-40.5 10.2L-37 14.5" fill="none" stroke="#fff3d6" stroke-width=".3" opacity=".7"/><path d="M21 -28A16 16 0 0 0 45 -13.6" fill="none" stroke="#b98a4e" stroke-width=".55" opacity=".35"/></g>')
    for x, y, d in ((-45.2, -12, "l.9 .5l-.2 1.6l.5 .9l-1.2 .8Z"), (45.2, 5, "l-1 .7l.3 1.2l-.6 1l1.3 .9Z"), (-30, 14.7, "l1.6 -.8l1.2 .3l1.4 -.4l.8 .9Z"), (28, -28.2, "l1.4 .7l1.8 -.3l1 -.4Z"), (-45.2, 11.4, "l1.3 .4l.6 1.4l1.2 1.7l-3.1 0Z")): a(f'<path d="M{x} {y}{d}" fill="{C["shell"]}"/>')
    a(f'<rect x="-30" y="-8.8" width="60" height="17.4" rx="1.6" fill="{C["dark"]}"/><g clip-path="url(#w{ident})"><circle class="packL" cx="-21" cy=".1" r="{L:.2f}" fill="{C["pack"]}"/><circle class="packR" cx="21" cy=".1" r="{R:.2f}" fill="{C["pack"]}"/>')
    for x, m in ((-21, L), (21, R)): a("".join(f'<circle cx="{x}" cy=".1" r="{q:.1f}" fill="none" stroke="#43281a" stroke-width=".25"/>' for q in (7.6, 9.3, 11, 12.7, 14.2) if q < m - .3))
    a(f'<path d="M-30 -8.8H-8L-19 8.6H-30Z" fill="#fff" opacity=".05"/></g>{hub(-21, .1, 5.6, cls)}{hub(21, .1, 5.6, cls)}')
    return "".join(s)


def medium(cls="reel"):
    return (f'<rect x=".6" y=".6" width="46.8" height="30.8" rx="3.4" fill="{C["shell"]}" stroke="{C["rim"]}" stroke-width="1.2"/><path d="M13.5 24H34.5L36.8 30.6H11.2Z" fill="{C["trap"]}"/>'
            f'<rect x="3.4" y="3.2" width="41.2" height="18.8" rx="1.8" fill="{C["label"]}"/><rect x="3.4" y="12.6" width="41.2" height="3" fill="{C["red"]}"/><rect x="3.4" y="15.6" width="41.2" height="2.9" fill="{C["orange"]}"/><path d="M3.4 18.5H44.6V20.2A1.8 1.8 0 0 1 42.8 22H5.2A1.8 1.8 0 0 1 3.4 20.2Z" fill="{C["yellow"]}"/>'
            f'<path d="M9 6.6C12 5.2 13 8 16 6.8S20.5 5.4 23 6.8S28 7.6 30.5 6.4S36 7.4 39 6.2" fill="none" stroke="{C["ink"]}" stroke-width="1.5" stroke-linecap="round"/>'
            f'<rect x="8.6" y="10" width="30.8" height="8.9" rx="4.45" fill="{C["dark"]}"/>{hub(14.2, 14.45, 3.3, cls, 3)}{hub(33.8, 14.45, 3.3, cls, 3)}')


def small():
    r = lambda x, y, w, h, c, q=0: f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{q}" fill="{C[c]}"/>'
    return r(0, 2, 16, 12, "rim", 1.6) + r(1, 3, 14, 10, "shell", .8) + r(2, 4, 12, 6, "label", .5) + r(2, 7, 12, 1, "red") + r(2, 8, 12, 1, "orange") + r(2, 9, 12, 1, "yellow") + r(3, 5, 10, 4, "dark", 2) + r(4, 6, 2, 2, "hub", .6) + r(10, 6, 2, 2, "hub", .6) + r(5, 11, 6, 2, "rim", .3)


def play(): return f'<path d="M7 4.6L19.4 12L7 19.4Z" fill="{C["play"]}" stroke="{C["play"]}" stroke-width="2.4" stroke-linejoin="round"/>'


def tangled(title):                                # for "couldn't get it": some tape has come out
    return ('<path d="M-12 31C-16 43 -34 36 -30 47S-6 52 -3 41S-18 38 -12 50S14 55 17 43S4 37 6 48S30 53 33 42S24 38 27 31" fill="none" stroke="#6b4430" stroke-width="2.3" stroke-linecap="round" stroke-linejoin="round"/>'
            '<path d="M-12 31C-16 43 -34 36 -30 47S-6 52 -3 41S-18 38 -12 50S14 55 17 43S4 37 6 48S30 53 33 42S24 38 27 31" fill="none" stroke="#9a6a4d" stroke-width=".6" stroke-linecap="round" opacity=".7"/>' + large(title, .55, "", "t"))


if __name__ == "__main__":
    out, fonts = sys.argv[1:3]; os.makedirs(out, exist_ok=True); ff = glob.glob(f"{fonts}/**/permanent-marker-latin-400-normal.woff2", recursive=True)[0]; T = text_path(ff, "Lobby Tapes", 11.2, 0, -16, 78)
    save = lambda n, box, body: open(f"{out}/{n}.svg", "w").write(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{box}">{body}</svg>')
    save("tape-large", "-50 -32 100 64", large(T)); save("tape-medium", "0 0 48 32", medium()); save("tape-small", "0 0 16 16", small()); save("play", "0 0 24 24", play()); save("tape-tangled", "-50 -32 100 90", tangled(T))
    w = text_path(ff, "Lobby Tapes", 21, 62, 22, 122); save("name", "0 0 124 30", f'<path d="{w}" fill="#f0e5ca"/>'); open(f"{out}/title.txt", "w").write(T)
