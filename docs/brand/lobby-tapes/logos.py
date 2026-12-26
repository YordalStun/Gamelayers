"""Lobby Tapes logo concepts, drawn as SVG.

One set of numbers drives both the flat logo and the Blender model (tape3d.py).
Units are roughly millimetres on a real cassette: 100 x 64, centre at 0,0, y down.

  python3 logos.py <folder with the .woff2 fonts> <output folder>
"""
import glob, math, os, sys

W, H = 100, 64
REEL_X, REEL_Y = 21, 1.5
LABEL = (-45, -28, 45, 14.5)          # x0, y0, x1, y1
TRAP = [(-31, 19.5), (31, 19.5), (35, 32), (-35, 32)]

CONCEPTS = {
    "mixtape": dict(font="permanent-marker-latin-400", shell="#26221f", trap="#312c28", hub="#f3ead8",
                    pack="#4a2c1c", well="#14100e", window="wide", hubs=("teeth", "teeth"), size=11.2, ink="#1c1815"),
    "layers": dict(font="unbounded-latin-800", shell="#3c1f9e", trap="#4a2ab8", hub="#ffffff",
                   pack="#241058", well="#150a38", window="round", hubs=("teeth", "teeth"), size=7.6, ink="#1b0f45"),
    "play": dict(font="shrikhand-latin-400", shell="#d92b20", trap="#e63a2c", hub="#fff3dc",
                 pack="#5a120d", well="#360a07", window="round", hubs=("teeth", "teeth"), size=12, ink="#d92b20"),
    "player-two": dict(font="rubik-mono-one-latin-400", shell="#c9c7c1", trap="#d6d4ce", hub="#ecebe6",
                       pack="#3a3a44", well="#17171d", window="round", hubs=("dpad", "buttons"), size=7.6, ink="#f4f3ee"),
}
BUTTONS = ["#ffc928", "#e8412f", "#2fa866", "#3a7bff"]   # top, right, bottom, left
HOLE_R = {"layers": 7.6, "play": 8.6, "player-two": 9.6}


def text_path(fontfile, text, size, cx, base, maxw):
    """Text as one outline path, so the logo never depends on an installed font."""
    from fontTools.ttLib import TTFont
    from fontTools.pens.svgPathPen import SVGPathPen
    from fontTools.pens.transformPen import TransformPen
    f = TTFont(fontfile); gs = f.getGlyphSet(); cm = f.getBestCmap(); upm = f["head"].unitsPerEm
    width = sum(gs[cm[ord(c)]].width for c in text) / upm
    s = min(size, maxw / width) / upm
    x = cx - width * s * upm / 2
    pen = SVGPathPen(gs, ntos=lambda v: f"{v:.2f}".rstrip("0").rstrip("."))
    for c in text:
        g = gs[cm[ord(c)]]
        g.draw(TransformPen(pen, (s, 0, 0, -s, x, base)))
        x += g.width * s
    return pen.getCommands()


def rect(x0, y0, x1, y1, fill, r=0):
    return f'<rect x="{x0:g}" y="{y0:g}" width="{x1-x0:g}" height="{y1-y0:g}" rx="{r:g}" fill="{fill}"/>'


def label_art(name, title):
    """Everything printed on the paper label. The label shape itself clips it."""
    c = CONCEPTS[name]; x0, y0, x1, y1 = LABEL; o = []
    if name == "mixtape":
        o.append(rect(x0, y0, x1, y1, "#f6ecd6"))
        for a, b, col in [(-10.4, -9.6, "#e2492a"), (-6.6, -5.6, "#e2492a"), (-3.4, -1.8, "#e2492a"), (.4, 2.8, "#e2492a"),
                          (4.4, 7.8, "#ef7d2b"), (9.2, y1, "#f2b134")]:
            o.append(rect(x0, a, x1, b, col))
        o.append(rect(-40, -13, 40, -12.7, "#b9ab8f"))
    if name == "layers":
        o.append(rect(x0, y0, x1, y1, "#f5f1ff"))
        rows = [("#ff4f9a", [(-45, -8), (-6, 26), (28, 45)]), ("#ffb020", [(-45, 1), (3, 45)]),
                ("#19c3e6", [(-45, -36), (-34, 45)]), ("#7b4dff", [(-45, 2), (4, 34), (36, 45)])]
        for i, (col, clips) in enumerate(rows):
            y = -10.5 + i * 6.2
            for a, b in clips:
                o.append(rect(a, y, b, y + 5, col, 0 if a == x0 or b == x1 else 1))
    if name == "play":
        o.append(rect(x0, y0, x1, y1, "#fff3dc"))
        for dx, col in [(-4.4, "#ffc53a"), (-1.2, "#f6862a"), (2, "#d92b20")]:
            o.append(f'<path d="M{dx-4.2:g} -5.7L{dx+6.4:g} 1.5L{dx-4.2:g} 8.7Z" fill="{col}" stroke="{col}" stroke-width="1.6" stroke-linejoin="round"/>')
    if name == "player-two":
        o.append(rect(x0, y0, x1, y1, "#2a2a33"))
        o.append(rect(x0, -13.4, x1, -12.4, "#e8412f"))
        for x in (-6.4, .8):
            o.append(f'<rect x="{x}" y="0" width="5.6" height="2.4" rx="1.2" fill="#8d8d98" transform="rotate(-24 {x+2.8} 1.2)"/>')
    o.append(f'<path d="{title}" fill="{c["ink"]}"/>')
    return "".join(o)


def holes(name):
    """Openings through the label and shell: ('rect', x0,y0,x1,y1,r) or ('circle', cx,cy,r)."""
    if CONCEPTS[name]["window"] == "wide":
        return [("rect", -30, -8.8, 30, 7.6 + 1.4, 1.6)]
    r = HOLE_R[name]
    out = [("circle", -REEL_X, REEL_Y, r), ("circle", REEL_X, REEL_Y, r)]
    return out


def hub_svg(kind, x, y, c, r=5.6):
    o = []
    if kind == "teeth":
        o.append(f'<circle cx="{x}" cy="{y}" r="{r}" fill="{c["hub"]}"/><circle cx="{x}" cy="{y}" r="{r*.68:.2f}" fill="{c["well"]}"/>')
        for i in range(6):
            o.append(f'<rect x="{x-.7}" y="{y-r*.8:.2f}" width="1.4" height="{r*.42:.2f}" fill="{c["hub"]}" transform="rotate({i*60} {x} {y})"/>')
    if kind == "dpad":
        a, t = 6.6, 2.2
        o.append(f'<path d="M{x-t} {y-a}h{2*t}v{a-t}h{a-t}v{2*t}h{t-a}v{a-t}h{-2*t}v{t-a}h{t-a}v{-2*t}h{a-t}Z" fill="{c["hub"]}" stroke="{c["hub"]}" stroke-width="1" stroke-linejoin="round"/>')
    if kind == "buttons":
        for i, col in enumerate(BUTTONS):
            a = math.radians(i * 90 - 90)
            o.append(f'<circle cx="{x+4.7*math.cos(a):.2f}" cy="{y+4.7*math.sin(a):.2f}" r="2.5" fill="{col}"/>')
    return "".join(o)


def hole_svg(h, fill):
    if h[0] == "rect":
        return rect(*h[1:5], fill, h[5])
    return f'<circle cx="{h[1]}" cy="{h[2]}" r="{h[3]}" fill="{fill}"/>'


def full_svg(name, title):
    c = CONCEPTS[name]; x0, y0, x1, y1 = LABEL
    pts = " ".join(f"{a},{b}" for a, b in TRAP)
    o = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="-50 -32 100 64"><defs><clipPath id="s"><rect x="-50" y="-32" width="100" height="64" rx="4"/></clipPath>'
         f'<clipPath id="l"><rect x="{x0}" y="{y0}" width="{x1-x0}" height="{y1-y0}" rx="3"/></clipPath>'
         f'<clipPath id="w">{"".join(hole_svg(h, "#000") for h in holes(name))}</clipPath></defs>'
         f'<g clip-path="url(#s)">', rect(-50, -32, 50, 32, c["shell"]), f'<polygon points="{pts}" fill="{c["trap"]}"/>']
    for x, y, r in [(-24, 27, 1.7), (24, 27, 1.7), (-10, 28, 1.3), (10, 28, 1.3)]:
        o.append(f'<circle cx="{x}" cy="{y}" r="{r}" fill="{c["well"]}"/>')
    o.append(f'<g clip-path="url(#l)">{label_art(name, title)}</g>')
    o += [hole_svg(h, c["well"]) for h in holes(name)]
    if c["window"] == "wide":
        o.append(f'<g clip-path="url(#w)"><circle cx="{-REEL_X}" cy="{REEL_Y-1.4}" r="15" fill="{c["pack"]}"/><circle cx="{REEL_X}" cy="{REEL_Y-1.4}" r="9" fill="{c["pack"]}"/></g>')
    for side, k in zip((-1, 1), c["hubs"]):
        o.append(hub_svg(k, side * REEL_X, REEL_Y - (1.4 if c["window"] == "wide" else 0), c))
    return "".join(o) + "</g></svg>"


def icon_svg(name):
    """Small mark: 32 x 32 grid, only shapes that survive at 16 px."""
    p = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32">'
    trap = lambda col: f'<path d="M9 23h14l2 4H7Z" fill="{col}"/>'
    dot = lambda x, y, r, col: f'<circle cx="{x}" cy="{y}" r="{r}" fill="{col}"/>'
    R = rect
    if name == "mixtape":
        p += R(1, 5, 31, 27, "#26221f", 3) + R(3, 7, 29, 21, "#f6ecd6", 1.5) + R(3, 15, 29, 18, "#e2492a") + R(3, 18, 29, 21, "#f2b134", 0)
        p += R(6, 10, 26, 18, "#26221f", 4) + dot(10, 14, 2.4, "#f6ecd6") + dot(22, 14, 2.4, "#f6ecd6") + trap("#f6ecd6")
    if name == "layers":
        p += R(1, 5, 31, 27, "#3c1f9e", 3)
        for i, col in enumerate(["#ff4f9a", "#ffb020", "#19c3e6"]):
            p += R(3, 8 + i * 4, 29, 12 + i * 4, col)
        p += dot(10, 14, 4, "#1b0f45") + dot(22, 14, 4, "#1b0f45") + dot(10, 14, 1.8, "#fff") + dot(22, 14, 1.8, "#fff") + trap("#f5f1ff")
    if name == "play":
        p += R(1, 5, 31, 27, "#d92b20", 3) + R(3, 7, 29, 21, "#fff3dc", 1.5) + dot(8, 14, 3, "#360a07") + dot(24, 14, 3, "#360a07")
        p += '<path d="M13 9.5L20 14L13 18.5Z" fill="#d92b20" stroke="#d92b20" stroke-linejoin="round"/>' + trap("#fff3dc")
    if name == "player-two":
        p += R(1, 5, 31, 27, "#c9c7c1", 3) + R(3, 7, 29, 21, "#2a2a33", 1.5) + R(8.5, 9, 11.5, 19, "#f4f3ee", .5) + R(5, 12.5, 15, 15.5, "#f4f3ee", .5)
        for (x, y), col in zip([(22, 10.4), (25.6, 14), (22, 17.6), (18.4, 14)], BUTTONS):
            p += dot(x, y, 1.9, col)
        p += trap("#2a2a33")
    return p + "</svg>"


def main(fonts, out):
    os.makedirs(out, exist_ok=True)
    for name, c in CONCEPTS.items():
        ff = glob.glob(f"{fonts}/**/{c['font']}-normal.woff2", recursive=True)[0]
        words = {"mixtape": "Lobby Tapes", "layers": "lobby tapes", "play": "Lobby Tapes", "player-two": "LOBBY TAPES"}[name]
        base = {"mixtape": -16, "layers": -16.8, "play": -15.8, "player-two": -17.6}[name]
        t = text_path(ff, words, c["size"], 0, base, 78)
        write = lambda s, body: open(f"{out}/{name}{s}.svg", "w").write(body)
        write("", full_svg(name, t)); write("-icon", icon_svg(name))
        write("-label", f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="-50 -32 100 64">{label_art(name, t)}</svg>')
        w = text_path(ff, words, 20, 100, 24, 196)
        write("-wordmark", f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 200 32"><path d="{w}" fill="currentColor"/></svg>')


if __name__ == "__main__":
    main(*sys.argv[1:3])
