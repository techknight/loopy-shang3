#!/usr/bin/env python3
"""One 256-colour palette per scene (RE notes assets, deviation 5).

The Saturn draws the game screen from several palettes at once: VDP1
sprites converted to 15-bit RGB (the tile sheets, the 8x8 cells), 16-colour
sprite palettes (the HUD), and a 256-colour VDP2 palette per layer (the
stage photograph on RBG0, the frame strips on NBG0, the cells on NBG2).
The Loopy's framebuffer is 8bpp into ONE 256-entry RGB555 palette, index
0 transparent for sprites (platform/lp_video.h).  This module builds that
palette and remaps every surface into it, deterministically, so the
goldens are stable:

    entry 0                    transparent / black
    [1, 1+F)                   the FIXED colours: every distinct colour any
                               HUD sprite, cursor frame, NBG2 frame cell or
                               stage banner uses, exactly (sorted census)
    [1+F, 1+F+T)               the tile style's colours (the A and B sheets
                               of that style, minus the fixed ones), T = the
                               widest style; the same slots in every stage
    [1+F+T, 256)               the photograph, quantised to what is left

The sprites and tiles keep every colour exactly (they are few: the census
is done first); only the photograph loses colours, and its error is
measured per stage (mean and maximum distance in 5-bit RGB units).  So
the sprite blobs are remapped once and shared by every stage, the tile
blobs once per style, and the photo blobs once per stage; a stage's
palette is fixed + style + photo.

Quantiser: weighted median cut over the photo's used colours (at most 256:
the picture is already indexed) for all but OUTLIER_ENTRIES of the budget;
then the remaining entries go one at a time to the colour farthest from
every entry so far (the rare colours a weighted cut would strand); then a
few Lloyd iterations; then nearest-colour remap over the photo entries
only -- never a fixed or style slot, because the game tints the picture's
CRAM bank by itself during play (RE notes gfx_engine "The picture tint")
and the port tints the photo region of the palette the same way, so a
photo pixel on a shared entry would escape the tint. One photo blob
serves every style. Ties always go to the lower index / the smaller
colour.

    python3 tools/sh_pal.py --selftest      # synthetic data, no disc
"""
import sys

LLOYD_ITERATIONS = 8
OUTLIER_ENTRIES = 10


def sat_rgb(word):
    """Saturn 0BBBBBGGGGGRRRRR -> (r, g, b), 0..31 each."""
    return (word & 31, (word >> 5) & 31, (word >> 10) & 31)


def loopy_word(rgb):
    """(r, g, b) -> Loopy RGB555, red high."""
    r, g, b = rgb
    return (r << 10) | (g << 5) | b


def dist2(a, b):
    return (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 + (a[2] - b[2]) ** 2


def census(surfaces):
    """Sorted distinct colours of the non-zero pixels of `surfaces`
    (objects with .pix bytes and .pal of Saturn words)."""
    seen = set()
    for s in surfaces:
        used = set(s.pix)
        used.discard(0)
        for i in used:
            seen.add(sat_rgb(s.pal[i]))
    return sorted(seen)


def weighted_census(surfaces):
    """{colour: pixel count} over the non-zero pixels of `surfaces`."""
    hist = {}
    for s in surfaces:
        counts = {}
        for v in s.pix:
            counts[v] = counts.get(v, 0) + 1
        for i, n in counts.items():
            if i:
                c = sat_rgb(s.pal[i])
                hist[c] = hist.get(c, 0) + n
    return hist


def histogram(pix, pal):
    """{(r,g,b): pixel count} of an indexed surface (index 0 included --
    a photograph has no transparency)."""
    counts = [0] * 256
    for b in pix:
        counts[b] += 1
    out = {}
    for i, n in enumerate(counts):
        if n:
            c = sat_rgb(pal[i])
            out[c] = out.get(c, 0) + n
    return out


def _centroid(items):
    tw = sum(w for _, w in items)
    return tuple(int((sum(c[a] * w for c, w in items) * 2 + tw) // (2 * tw)) for a in range(3))


def median_cut(items, n):
    """Weighted median cut: items = [((r,g,b), weight)], sorted; -> up to n
    centroids.  The heaviest splittable box is split on its widest axis
    at the weighted median."""
    boxes = [sorted(items)]
    while len(boxes) < n:
        cand = [(sum(w for _, w in b), -k) for k, b in enumerate(boxes) if len(b) > 1]
        if not cand:
            break
        k = -max(cand)[1]
        b = boxes[k]
        rng = [max(c[a] for c, _ in b) - min(c[a] for c, _ in b) for a in range(3)]
        axis = rng.index(max(rng))
        b = sorted(b, key=lambda it: (it[0][axis], it[0]))
        total = sum(w for _, w in b)
        acc, cut = 0, 1
        for j, (_, w) in enumerate(b):
            acc += w
            if acc * 2 >= total:
                cut = j + 1
                break
        cut = min(max(cut, 1), len(b) - 1)
        boxes[k:k + 1] = [b[:cut], b[cut:]]
    return [_centroid(b) for b in boxes]


def nearest(colour, entries):
    """Index into `entries` (list of (r,g,b) or None) of the nearest colour;
    the lowest index on a tie."""
    best, bi = None, -1
    for i, e in enumerate(entries):
        if e is None:
            continue
        d = dist2(colour, e)
        if best is None or d < best:
            best, bi = d, i
    return bi


def quantise(hist, budget, fixed):
    """-> sorted list of up to `budget` photo colours for a histogram,
    given the fixed colours (free, immovable)."""
    fixed_set = set(fixed)
    items = sorted((c, w) for c, w in hist.items() if c not in fixed_set)
    if not items or budget <= 0:
        return []
    fixed_list = list(fixed)
    # The median cut spends its boxes by weight, so a rare colour far from
    # everything (a few pixels of spray in a sky) lands on a distant entry
    # and shows as a speckle -- worst under the game's play-time tint,
    # which flattens the common colours together. The last OUTLIER_ENTRIES
    # go to the colours farthest from every entry, one at a time.
    cents = median_cut(items, max(budget - OUTLIER_ENTRIES, 1))
    while len(cents) < budget:
        entries = fixed_list + cents
        worst = max(items, key=lambda it: (dist2(it[0], entries[nearest(it[0], entries)]), it[0]))
        if dist2(worst[0], entries[nearest(worst[0], entries)]) == 0:
            break
        cents.append(worst[0])
    for _ in range(LLOYD_ITERATIONS):
        entries = fixed_list + cents
        groups = [[] for _ in cents]
        for c, w in items:
            j = nearest(c, entries) - len(fixed_list)
            if j >= 0:
                groups[j].append((c, w))
        new = [(_centroid(g) if g else cents[j]) for j, g in enumerate(groups)]
        if new == cents:
            break
        cents = new
    return sorted(set(cents))


def remap_lut(pal, cmap, entries=None, pix=None):
    """256-byte translation table for an indexed surface: index -> merged
    index.  Exact through `cmap` (colour -> index); with `entries` (the
    palette as (r,g,b)/None list) a colour not in cmap goes to the nearest
    entry, otherwise it is an error.  With `pix` only the indices the
    surface uses are mapped (the others go to 0).  Index 0 stays 0."""
    lut = bytearray(256)
    used = set(pix) if pix is not None else None
    for i in range(1, len(pal)):
        if used is not None and i not in used:
            continue
        c = sat_rgb(pal[i])
        j = cmap.get(c)
        if j is None:
            if entries is None:
                raise KeyError(f'colour {c} (palette index {i}) is not in the merged palette')
            j = nearest(c, entries)
        lut[i] = j
    return bytes(lut)


class Layout:
    """The merged palette's structure for a scene: see the module doc."""

    def __init__(self, fixed, tiles, reserve=0):
        self.fixed = list(fixed)                  # [(r,g,b)] at 1..
        self.tiles = [list(t) for t in tiles]     # per style, at 1+F..
        self.tile_slots = max(len(t) for t in tiles) if tiles else 0
        self.tile_base = 1 + len(self.fixed)
        # `reserve` entries the platform sets at run time (the selection
        # tint's copies of a face's colours, RE notes gfx), then the photo.
        self.tint_base = self.tile_base + self.tile_slots
        self.tint_slots = reserve
        self.photo_base = self.tint_base + reserve
        self.photo_budget = 256 - self.photo_base
        self._fixed_map = {c: 1 + i for i, c in enumerate(self.fixed)}

    def cmap(self, style, photo=()):
        """colour -> index for a style (and a stage's photo colours)."""
        m = dict(self._fixed_map)
        for i, c in enumerate(self.tiles[style]):
            m.setdefault(c, self.tile_base + i)
        for i, c in enumerate(photo):
            m.setdefault(c, self.photo_base + i)
        return m

    def entries(self, style, photo=()):
        e = [None] * 256
        e[0] = (0, 0, 0)
        for i, c in enumerate(self.fixed):
            e[1 + i] = c
        if style is not None:
            for i, c in enumerate(self.tiles[style]):
                e[self.tile_base + i] = c
        for i, c in enumerate(photo):
            e[self.photo_base + i] = c
        return e

    def words(self, style, photo=()):
        """The 256 Loopy RGB555 words (unused slots black)."""
        return [loopy_word(c) if c else 0 for c in self.entries(style, photo)]

    def photo_entries(self, photo):
        """fixed + photo only (no style slots)."""
        return self.entries(None, photo)

    def photo_only_entries(self, photo):
        """The photo slots alone: what a photo pixel may map to."""
        e = [None] * 256
        for i, c in enumerate(photo):
            e[self.photo_base + i] = c
        return e

    def fixed_entries(self):
        """The fixed region only, index 0 excluded: the nearest-colour
        fallback for a surface that must look the same in every palette."""
        e = self.entries(None)
        e[0] = None
        return e


def photo_remap(layout, pix, pal):
    """Quantise one photograph into the layout -> (photo colours, remapped
    pixels, {'mean', 'max', 'rms', 'colours', 'used'})."""
    hist = histogram(pix, pal)
    # The photo maps onto its own entries only: the game tints the
    # picture's CRAM bank on its own (the AutoColRamOffsetSet ramp,
    # RE notes gfx_engine), and the port tints [photo_base, 256) the same
    # way, so a photo pixel on a fixed entry would escape the tint (seen
    # as white speckles in a tinted sky, 2026-09-08).
    photo = quantise(hist, layout.photo_budget, [])
    entries = layout.photo_only_entries(photo)
    cmap = {}
    for i, c in enumerate(entries):
        if c is not None and c not in cmap:
            cmap[c] = i
    lut = bytearray(256)
    err_sum = err_sq = 0
    err_max = 0
    total = 0
    for i in range(len(pal)):
        c = sat_rgb(pal[i])
        j = cmap.get(c)
        if j is None:
            j = nearest(c, entries)
        lut[i] = j
    # error over the pixels actually present (histogram counts per colour)
    for c, n in hist.items():
        j = cmap.get(c)
        if j is None:
            j = nearest(c, entries)
        d2 = dist2(c, entries[j])
        d = d2 ** 0.5
        err_sum += d * n
        err_sq += d2 * n
        err_max = max(err_max, d)
        total += n
    out = pix.translate(bytes(lut))
    stats = {'mean': err_sum / total, 'rms': (err_sq / total) ** 0.5, 'max': err_max,
             'colours': len(hist), 'used': len(photo)}
    return photo, out, stats


TINT_ENTRIES = 16   # the game screen's run-time tint reserve (RE notes gfx)
FIXED_ENTRIES = 96  # the fixed region: the HUD art of every context, quantised


def game_layout(scene, reserve=TINT_ENTRIES, fixed_budget=FIXED_ENTRIES):
    """The game scene's layout from sh_sprites.Store.game_scene(): fixed =
    CG_GAME sprites, the cursor frames (NBG0), the Classic NBG2 cells, the
    21 banners and the stage game's CG_GARC HUD, quantised to
    `fixed_budget` entries (their 150 distinct colours are 16-colour sets
    full of near-duplicates: RE notes gfx measures the loss); a style's
    tiles = its A and B sheets, exact; `reserve` entries for the
    platform's selection tint; the photo takes the rest."""
    fixed_surfaces = list(scene['game32']) + list(scene['game16']) + list(scene['nbg0']) + list(scene['nbg2'])
    fixed_surfaces += list(scene.get('garc', []))
    for k in sorted(scene):
        if k.startswith('st'):
            fixed_surfaces += scene[k]
    hist = weighted_census(fixed_surfaces)
    fixed = sorted(quantise(hist, fixed_budget, [])) if len(hist) > fixed_budget else sorted(hist)
    fixed_set = set(fixed)
    tiles = []
    for s in range(3):
        t = census(list(scene[f'paia{s + 1}']) + list(scene[f'paib{s + 1}']))
        tiles.append([c for c in t if c not in fixed_set])
    return Layout(fixed, tiles, reserve)


# --- selftest on synthetic data ---------------------------------------------------

def selftest():
    class S:
        def __init__(self, pix, pal):
            self.pix, self.pal = bytes(pix), pal
    ok = True
    a = S([0, 1, 2, 2, 3, 4], [0, 0x001F, 0x03E0, 0x7C00, 0x7FFF])        # red, green, blue, white
    b = S([1, 1, 2], [0, 0x001F, 0x7C1F])                                 # red again, magenta
    fixed = census([a, b])
    ok &= fixed == sorted({(31, 0, 0), (0, 31, 0), (0, 0, 31), (31, 31, 31), (31, 0, 31)})
    lay = Layout(fixed, [[(1, 1, 1), (2, 2, 2)], [(3, 3, 3)]])
    ok &= lay.tile_slots == 2 and lay.photo_base == 8 and lay.photo_budget == 248
    m = lay.cmap(1)
    ok &= m[(3, 3, 3)] == 6 and m[(31, 0, 0)] == fixed.index((31, 0, 0)) + 1
    lut = remap_lut(a.pal, lay.cmap(0))
    ok &= bytes(a.pix).translate(lut)[0] == 0 and lut[4] == m[(31, 31, 31)]
    # a photo with 300 distinct-ish colours into a small budget
    import random
    rnd = random.Random(1)
    pal = [0] * 256
    for i in range(256):
        pal[i] = rnd.randrange(32) | (rnd.randrange(32) << 5) | (rnd.randrange(32) << 10)
    pix = bytes(rnd.randrange(256) for _ in range(5000))
    small = Layout(fixed, [[(1, 1, 1)] * 200])
    photo, out, st = photo_remap(small, pix, pal)
    ok &= len(photo) <= small.photo_budget and len(out) == len(pix)
    ok &= all(small.photo_base <= v or v <= len(fixed) for v in set(out))
    photo2, out2, st2 = photo_remap(small, pix, pal)
    ok &= photo2 == photo and out2 == out          # deterministic
    # a photo that fits exactly loses nothing, and keeps its own entries
    # even for colours the fixed region has (red and green)
    pal2 = [0x001F, 0x03E0, 0x0842, 0x1084, 0x2108] + [0] * 251
    pix2 = bytes([0, 1, 2, 3, 4] * 100)
    p3, o3, st3 = photo_remap(lay, pix2, pal2)
    ok &= st3['max'] == 0 and len(p3) == 5
    ok &= all(v >= lay.photo_base for v in set(o3))
    print('sh_pal selftest:', 'ok' if ok else 'FAILED')
    return bool(ok)


if __name__ == '__main__':
    if '--selftest' in sys.argv:
        sys.exit(0 if selftest() else 1)
    sys.exit(__doc__)
