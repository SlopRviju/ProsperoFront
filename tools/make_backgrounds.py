#!/usr/bin/env python3
# license:BSD-3-Clause
"""Make the picture behind each system, and the title's icon.

    make_backgrounds.py <Edge or Chrome> [<work folder>]
    make_backgrounds.py consoles

The second only cuts the consoles out, for the 3D theme (consoles/).

The consoles are photographs (photos/, with where each comes from and its
licence in photos/info.json), cut out and put in a room of the system's colour.
Rooms, star and icon are drawn here.  Needs Pillow.
"""

import concurrent.futures
import json
import math
import pathlib
import subprocess
import sys
import tempfile

from PIL import Image, ImageChops, ImageDraw, ImageEnhance, ImageFilter, ImageOps

HERE = pathlib.Path(__file__).resolve().parent.parent
W, H = 1920, 1080


def mix(a, b, t):
    pa, pb = (tuple(int(c[i:i + 2], 16) for i in (1, 3, 5)) for c in (a, b))
    return "#" + "".join(f"{round(x + (y - x) * t):02x}" for x, y in zip(pa, pb))


def light(c, t): return mix(c, "#ffffff", t)
def dark(c, t): return mix(c, "#000000", t)


class Drawing:
    def __init__(self):
        self.defs, self.parts, self.count = [], [], 0

    def add(self, text): self.parts.append(text)

    def gradient(self, *stops, across=False, radial=False):
        self.count += 1
        name = f"g{self.count}"
        if len(stops) == 1:
            stops = stops * 2
        marks = "".join(f'<stop offset="{i / (len(stops) - 1):.3f}" stop-color="{s[0] if isinstance(s, tuple) else s}" stop-opacity="{s[1] if isinstance(s, tuple) else 1}"/>'
                        for i, s in enumerate(stops))
        kind = "radialGradient" if radial else "linearGradient"
        where = "" if radial else ' x1="0" y1="0" x2="1" y2="0"' if across else ' x1="0" y1="0" x2="0" y2="1"'
        self.defs.append(f'<{kind} id="{name}"{where}>{marks}</{kind}>')
        return f"url(#{name})"

    def rect(self, x, y, w, h, r=0, fill="#fff", more=""):
        self.add(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="{fill}" {more}/>')

    def circle(self, x, y, r, fill="#fff", more=""):
        self.add(f'<circle cx="{x}" cy="{y}" r="{r}" fill="{fill}" {more}/>')

    def ellipse(self, x, y, a, b, fill="#fff", more=""):
        self.add(f'<ellipse cx="{x}" cy="{y}" rx="{a}" ry="{b}" fill="{fill}" {more}/>')

    def path(self, d, fill="none", more=""):
        self.add(f'<path d="{d}" fill="{fill}" {more}/>')

    def line(self, x1, y1, x2, y2, color, width=2, more=""):
        self.add(f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{color}" stroke-width="{width}" stroke-linecap="round" {more}/>')

    def group(self, transform): self.add(f'<g transform="{transform}">')
    def end(self): self.add("</g>")

    # a piece of plastic: shadow under it, light from above
    def body(self, x, y, w, h, r, color, shadow=True, gloss=0.22):
        if shadow:
            self.rect(x + 6, y + 26, w - 12, h, r, "#000", 'opacity=".55" filter="url(#soft)"')
        self.rect(x, y, w, h, r, self.gradient(light(color, gloss), color, dark(color, .32)))
        self.rect(x + 1.5, y + 1.5, w - 3, h - 3, max(r - 1.5, 0), "none", f'stroke="{light(color, .5)}" stroke-opacity=".45" stroke-width="2"')

    def shape(self, d, color, shadow=True, gloss=0.22):
        if shadow:
            self.path(d, "#000", 'opacity=".55" filter="url(#soft)" transform="translate(6 26)"')
        self.path(d, self.gradient(light(color, gloss), color, dark(color, .32)), f'stroke="{light(color, .5)}" stroke-opacity=".5" stroke-width="2.5" stroke-linejoin="round"')

    def button(self, x, y, r, color, ring=True):
        if ring:
            self.circle(x, y, r + 7, "#000", 'opacity=".35"')
        self.circle(x, y + 3, r, dark(color, .55))
        self.circle(x, y, r, self.gradient(light(color, .4), color, dark(color, .25)))
        self.ellipse(x - r * .2, y - r * .42, r * .5, r * .26, "#fff", 'opacity=".32"')

    def pad(self, x, y, size, color="#17181d"):
        a, b = size, size * .36
        d = f"M{x - b} {y - a}h{2 * b}v{a - b}h{a - b}v{2 * b}h{-(a - b)}v{a - b}h{-2 * b}v{-(a - b)}h{-(a - b)}v{-2 * b}h{a - b}z"
        self.path(d, "#000", 'opacity=".5" transform="translate(0 6)" stroke="#000" stroke-width="8" stroke-linejoin="round"')
        self.path(d, self.gradient(light(color, .28), color, dark(color, .3)), f'stroke="{color}" stroke-width="7" stroke-linejoin="round"')
        self.circle(x, y, b * .62, "#000", 'opacity=".25"')

    def finish(self, width=W, height=H):
        return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" viewBox="0 0 {width} {height}"><defs>'
                '<filter id="soft" x="-30%" y="-30%" width="160%" height="160%"><feGaussianBlur stdDeviation="22"/></filter>'
                '<filter id="glow" x="-60%" y="-60%" width="220%" height="220%"><feGaussianBlur stdDeviation="14"/></filter>'
                '<filter id="haze" x="-60%" y="-60%" width="220%" height="220%"><feGaussianBlur stdDeviation="60"/></filter>'
                + "".join(self.defs) + "</defs>" + "".join(self.parts) + "</svg>")


# --- rooms ------------------------------------------------------------------

def room(d, color, pattern):
    d.rect(0, 0, W, H, 0, d.gradient(dark(color, .80), dark(color, .66), dark(color, .90)))
    d.ellipse(1340, 430, 820, 480, d.gradient((light(color, .15), .75), (color, .28), (color, 0), radial=True))
    if pattern == "dots":
        for j in range(16):
            for i in range(30):
                r = 13 * max(0, 1 - math.hypot(i - 24, j - 2) / 16)
                if r > 1:
                    d.circle(i * 66 + (33 if j % 2 else 0), j * 58, round(r, 1), light(color, .3), 'opacity=".20"')
    elif pattern == "rays":
        for i in range(24):
            a, b = math.radians(i * 15), math.radians(i * 15 + 7)
            d.path(f"M1370 450L{1370 + 1700 * math.cos(a):.0f} {450 + 1700 * math.sin(a):.0f}L{1370 + 1700 * math.cos(b):.0f} {450 + 1700 * math.sin(b):.0f}z", light(color, .3), 'opacity=".085"')
    elif pattern == "stripes":
        for i, k in enumerate((.5, .3, .1, -.1, -.3)):
            tint = light(color, k) if k > 0 else dark(color, -k)
            d.path(f"M{700 + i * 95} 1080L{1500 + i * 95} 0h62L{762 + i * 95} 1080z", tint, 'opacity=".22"')
    elif pattern == "waves":
        for i in range(7):
            y = 170 + i * 95
            d.path(f"M600 {y}C900 {y - 150} 1200 {y + 150} 1500 {y}S1900 {y - 110} 2100 {y}", "none", f'stroke="{light(color, .35)}" stroke-opacity=".20" stroke-width="{16 - i * 2}"')
    elif pattern == "blocks":
        for i in range(60):
            a, b = (i * 7 % 26) * 74 + 20, (i * 11 % 15) * 74
            d.rect(a, b, 66, 66, 10, light(color, .3), f'opacity="{.03 + .10 * (i % 5) / 5:.3f}"')
    elif pattern == "grid":
        d.circle(1370, 560, 300, d.gradient("#ffd36b", "#ff5f8f", color), 'opacity=".55"')
        for i in range(6):
            d.rect(1050, 590 + i * 30, 640, 7 + i * 3, 0, dark(color, .72))
    # the floor, and the light on it
    d.rect(0, 780, W, 300, 0, d.gradient(dark(color, .62), dark(color, .93)))
    if pattern == "grid":
        for i in range(-14, 15):
            d.line(1370 + i * 60, 780, 1370 + i * 330, 1080, light(color, .3), 2, 'opacity=".45"')
        for y in (784, 800, 824, 860, 912, 985):
            d.line(0, y, W, y, light(color, .3), 2, 'opacity=".45"')
    d.ellipse(1370, 800, 760, 60, light(color, .25), 'opacity=".30" filter="url(#haze)"')


def favourites(d):
    room(d, "#c99a1c", "rays")

    def star(x, y, r, turn=0):
        points = [(x + (r if i % 2 == 0 else r * .46) * math.sin(math.radians(i * 36 + turn)), y - (r if i % 2 == 0 else r * .46) * math.cos(math.radians(i * 36 + turn))) for i in range(10)]
        return "M" + "L".join(f"{a:.1f} {b:.1f}" for a, b in points) + "z"

    d.path(star(1370, 440, 300), "#ffd84a", 'filter="url(#haze)" opacity=".6"')
    d.path(star(1370, 440, 270), d.gradient("#fff2b0", "#ffcf3a", "#e8901c"), 'stroke="#fff4c4" stroke-width="10" stroke-linejoin="round"')
    d.path(star(1370, 440, 190), "none", 'stroke="#fff" stroke-opacity=".35" stroke-width="6" stroke-linejoin="round"')
    for x, y, r, t in ((1010, 260, 60, -12), (1740, 250, 74, 14), (1030, 640, 46, 10), (1720, 650, 58, -8)):
        d.path(star(x, y, r, t), d.gradient("#fff2b0", "#ffb02e"), 'opacity=".9"')


def icon():
    d = Drawing()
    d.rect(0, 0, 512, 512, 0, d.gradient("#2a1450", "#7a1f6a", "#1a0c34"))
    d.circle(256, 214, 150, d.gradient("#ffe27a", "#ff7a4a", "#ff3f86"))
    for i in range(6):
        d.rect(90, 226 + i * 24, 332, 5 + i * 3, 0, "#5a1a5c")
    d.rect(0, 360, 512, 152, 0, d.gradient("#3a1460", "#12082a"))
    for i in range(-9, 10):
        d.line(256 + i * 26, 360, 256 + i * 110, 512, "#ff5fb0", 2, 'opacity=".55"')
    for y in (362, 374, 394, 426, 470):
        d.line(0, y, 512, y, "#ff5fb0", 2, 'opacity=".55"')
    d.group("translate(46 186) scale(1.0)")
    d.shape("M88 0H332Q410 0 420 90Q430 216 366 226Q322 232 292 178Q280 160 256 160H164Q140 160 128 178Q98 232 54 226Q-10 216 0 90Q10 0 88 0z", "#e9ebf4")
    d.circle(112, 88, 60, "#c9ccda")
    d.pad(112, 88, 44, "#2a2c36")
    d.button(308, 48, 20, "#3f9be0")
    d.button(308, 128, 20, "#ffc42e")
    d.button(268, 88, 20, "#38b26c")
    d.button(348, 88, 20, "#e2463f")
    d.rect(188, 80, 18, 18, 9, "#8a8fa2")
    d.rect(216, 80, 18, 18, 9, "#8a8fa2")
    d.end()
    return d.finish(512, 512)


# --- photographs ------------------------------------------------------------

# system: colour of the room, pattern, photograph
CONSOLES = {
    "megadrive": ("#c3272f", "stripes", "Sega-Genesis-Mod1-Set.png"),
    "segacd": ("#2f62d8", "waves", "Sega-CD-Model2-Set.png"),
    "mastersystem": ("#d0243f", "blocks", "Sega-Master-System-Set.png"),
    "gamegear": ("#1b9ad6", "dots", "Game-Gear-Handheld.jpg"),
    "sg1000": ("#3f73a8", "blocks", "Sega-SG-1000-Console-Set.png"),
    "snes": ("#6a4fc4", "stripes", "SNES-Mod1-Console-Set.png"),
    "nes": ("#b8322c", "blocks", "NES-Console-Set.png"),
    "fds": ("#d8821e", "rays", "Nintendo-Famicom-Disk-System.png"),
    "pcengine": ("#d8552e", "rays", "PC-Engine-Console-Set.png"),
    "pcecd": ("#c92f56", "waves", "NEC-TurboGrafx-16-CD-FL.png"),
    "supergrafx": ("#6d7892", "grid", "SuperGrafx-Console-Set.png"),
    "atari2600": ("#c4641c", "rays", "Atari-2600-Wood-4Sw-Set.png"),
    "atari5200": ("#2c6fb4", "stripes", "Atari-5200-Console-Set.png"),
    "atari7800": ("#7d8494", "waves", "Atari-7800-Console-Set.png"),
    "lynx": ("#c98f14", "dots", "Atari-Lynx-I-Handheld.png"),
    "lcd": ("#6f8f2c", "dots", "Game&watch-donkey-kong-3.jpg"),
    "ps2": ("#2447b8", "grid", "Sony-PlayStation-2-30001-wController-L.jpg"),
    "ps3": ("#5d6474", "waves", "Sony-PlayStation-3-CECHA01-wController-L.png"),
    "neogeo": ("#b3261e", "stripes", "Neo Geo full on.png"),
    "home": ("#5747b8", "blocks", "Commodore-64-Computer-FL.png"),
}

# places rather than objects: the photograph is the whole background.  How far
# across (0 to 1) what matters is, and how far down
PLACES = {
    "arcade": ("Retrovolt Arcade 2017 - Arcade Machines 2.jpg", .5, .45),
    "cps": ("Street Fighter II arcade machine.jpg", .5, .06),
    "naomi": ("Sega F355 Challenge.jpg", .5, .5),
}


def cut_out(name):
    """The object alone.  A photograph on white loses the white around it."""
    image = Image.open(HERE / "photos" / name)
    if image.mode in ("RGBA", "LA", "P") and image.convert("RGBA").getextrema()[3][0] < 255:
        image = image.convert("RGBA")
    else:
        image = image.convert("RGB")
        marked = image.copy()
        key = (255, 0, 255)
        for corner in ((0, 0), (image.width - 1, 0), (0, image.height - 1), (image.width - 1, image.height - 1)):
            ImageDraw.floodfill(marked, corner, key, thresh=46)
        outside = ImageOps.grayscale(ImageChops.difference(marked, Image.new("RGB", image.size, key))).point(lambda v: 255 if v == 0 else 0)
        alpha = ImageOps.invert(outside).filter(ImageFilter.MinFilter(3)).filter(ImageFilter.GaussianBlur(1))
        image.putalpha(alpha)
    if name == "Neo Geo full on.png":
        # its outline still has the dashes of the selection it was cut with
        image.putalpha(ImageChops.darker(image.getchannel("A"), image.getchannel("A").point(lambda v: 255 if v > 128 else 0).filter(ImageFilter.MinFilter(9)).filter(ImageFilter.GaussianBlur(1))))
    box = image.getchannel("A").point(lambda v: 255 if v > 24 else 0).getbbox()
    return image.crop(box)


def place(scene, thing, x, y, width, height, reflection=True):
    """Put it with its middle at x, standing where y says, no larger than asked."""
    scale = min(width / thing.width, height / thing.height)
    thing = thing.resize((round(thing.width * scale), round(thing.height * scale)), Image.LANCZOS)
    left, top = round(x - thing.width / 2), round(y - thing.height)
    if reflection:
        mirror = ImageOps.flip(thing)
        fade = Image.linear_gradient("L").resize(mirror.size).point(lambda v: max(0, 70 - v))
        mirror.putalpha(ImageChops.multiply(mirror.getchannel("A"), fade))
        scene.alpha_composite(mirror.filter(ImageFilter.GaussianBlur(3)), (left, min(top + thing.height - 6, H - 1)))
    shape = Image.new("L", scene.size)
    shape.paste(thing.getchannel("A"), (left, top))
    for down, blur, strength in ((26, 30, .60), (8, 8, .45)):
        shadow = Image.new("RGBA", scene.size)
        shadow.putalpha(ImageChops.offset(shape, 0, down).filter(ImageFilter.GaussianBlur(blur)).point(lambda v: int(v * strength)))
        scene.alpha_composite(shadow)
    scene.alpha_composite(thing, (left, top))


def whole(name, across, down):
    """The photograph over all of the screen, or on its right when it is too narrow."""
    photo = Image.open(HERE / "photos" / name)
    photo = ImageOps.exif_transpose(photo).convert("RGB")
    if photo.width / photo.height >= 1.3:
        return ImageOps.fit(photo, (W, H), Image.LANCZOS, centering=(across, down))
    back = ImageEnhance.Brightness(ImageOps.fit(photo, (W, H), Image.LANCZOS, centering=(.5, down)).filter(ImageFilter.GaussianBlur(40))).enhance(.55)
    wide = 1040
    front = ImageOps.fit(photo, (wide, round(wide * photo.height / photo.width)), Image.LANCZOS)
    top = round((front.height - H) * down)
    front = front.crop((0, top, wide, top + H)) if front.height > H else front
    mask = Image.new("L", front.size, 255)
    for i in range(300):
        ImageDraw.Draw(mask).line([(i, 0), (i, front.height)], fill=round(255 * (i / 300) ** 2 * (3 - 2 * i / 300)))
    back.paste(front, (W - wide, (H - front.height) // 2), mask)
    return back


def compose(name, rooms):
    if name in PLACES:
        return whole(*PLACES[name])
    scene = Image.open(rooms / f"{name}.png").convert("RGBA")
    if name in CONSOLES:
        thing = cut_out(CONSOLES[name][2])
        ratio = thing.width / thing.height
        height, floor = (700, 775) if ratio < .8 else (560, 745) if ratio < 1.75 else (500, 720)
        place(scene, thing, 1390, floor, 940, height)
    elif name == "all":
        for photo, x, y, w, h in (("nes", 1240, 330, 400, 230), ("snes", 1680, 370, 400, 250), ("mastersystem", 1690, 580, 420, 250), ("atari2600", 1140, 590, 420, 270), ("megadrive", 1410, 750, 560, 280)):
            place(scene, cut_out(CONSOLES[photo][2]), x, y, w, h, reflection=photo == "megadrive")
    elif name == "recent":
        for photo, x, y, w, h in (("atari7800", 1180, 420, 460, 270), ("lynx", 1660, 440, 430, 270), ("nes", 1410, 745, 620, 350)):
            place(scene, cut_out(CONSOLES[photo][2]), x, y, w, h, reflection=photo == "nes")
    return scene.convert("RGB")


def credits(info):
    used = sorted({c[2] for c in CONSOLES.values()} | {p[0] for p in PLACES.values()})
    lines = ["ProsperoFront's photographs, from Wikimedia Commons.  They have been cut out,",
             "resized, darkened and put on a coloured background; the pictures made from",
             "CC BY-SA photographs are under the same licence as the photograph.", ""]
    for name in used:
        entry = info[name]
        lines += [name, f"    by {entry['artist']}, {entry['license']}" + (f" ({entry['license_url']})" if entry.get("license_url") else ""), f"    {entry['page']}", ""]
    return "\n".join(lines)


def consoles():
    (HERE / "consoles").mkdir(exist_ok=True)
    for name, (_, _, photo) in CONSOLES.items():
        thing = cut_out(photo)
        thing.thumbnail((760, 600), Image.LANCZOS)
        # nothing is left of colours nobody sees
        clear = Image.new("RGBA", thing.size)
        clear.paste(thing, mask=thing.getchannel("A").point(lambda v: 255 if v else 0))
        clear.save(HERE / "consoles" / f"{name}.png", optimize=True)


def main():
    if sys.argv[1] == "consoles":
        return consoles()
    browser = sys.argv[1]
    work = pathlib.Path(sys.argv[2] if len(sys.argv) > 2 else tempfile.mkdtemp()).resolve()
    work.mkdir(parents=True, exist_ok=True)
    drawings = {"icon0": (icon(), 512, 512)}
    for name, (color, pattern) in {**{k: v[:2] for k, v in CONSOLES.items()}, "all": ("#8a4fb8", "grid"), "recent": ("#b8762c", "waves")}.items():
        d = Drawing()
        room(d, color, pattern)
        drawings[name] = (d.finish(), W, H)
    d = Drawing()
    favourites(d)
    drawings["favourites"] = (d.finish(), W, H)

    def render(name):
        text, width, height = drawings[name]
        page, target = work / f"{name}.html", work / f"{name}.png"
        page.write_text(f'<body style="margin:0;background:#000;overflow:hidden">{text}</body>', encoding="utf-8")
        # now and then the last rows are left black: once more, then
        for _ in range(4):
            with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as profile:
                subprocess.run([browser, "--headless", "--disable-gpu", "--no-first-run", f"--user-data-dir={profile}", "--hide-scrollbars", "--force-device-scale-factor=1",
                                f"--window-size={width},{height}", f"--screenshot={target}", page.as_uri()], check=True, capture_output=True, timeout=60)
            image = Image.open(target).convert("RGB")
            if image.size == (width, height) and image.getpixel((width // 2, height - 1)) != (0, 0, 0):
                return
        raise SystemExit(f"{target} is not whole")

    def finish(name):
        compose(name, work).save(HERE / "backgrounds" / f"{name}.jpg", quality=92, subsampling=0)

    (HERE / "backgrounds").mkdir(exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        list(pool.map(render, drawings))
        list(pool.map(finish, [*CONSOLES, *PLACES, "all", "recent", "favourites"]))
    (HERE / "sce_sys" / "icon0.png").write_bytes((work / "icon0.png").read_bytes())
    (HERE / "CREDITS.txt").write_text(credits(json.loads((HERE / "photos" / "info.json").read_text(encoding="utf-8"))), encoding="utf-8", newline="\n")
    print(f"{len(CONSOLES) + len(PLACES) + 3} backgrounds")


if __name__ == "__main__":
    main()
