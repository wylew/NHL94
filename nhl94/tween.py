"""Makes in-between drawings for player animation, using only the original pixels and colors.

For every pixel of a player we find where it goes in the next drawing. Nearby pixels are pushed to move together, so a
leg moves as a leg. The whole player is then moved part of the way there. Pixels are moved, never blended, and every one
has to land somewhere, so nobody loses a limb and the result stays on the original palette.
"""
import numpy as np

from .stick import Stick, swing, take_off

REACH = 12           # furthest a part may move between two drawings, in pixels
PATCH = 2            # compares (2 * PATCH + 1) squares
SMOOTH = 0.35        # how strongly neighbors must agree
STAY = 0.012         # slight preference for small movements
EMPTY = 1.5          # cost of a player pixel landing on nothing
MEND = 3             # widest gap to bridge when a stick comes apart
LOOSE = 3            # pixels allowed to float free, beyond what the originals have
SHADOW = 15          # palette entry of the shadow on the ice


def _box(v, r):
    """Sum over a (2r+1) square on the first two axes."""
    for axis in (0, 1):
        pad = [(0, 0)] * v.ndim
        pad[axis] = (r + 1, r)
        c = np.cumsum(np.pad(v, pad), axis=axis)
        n = c.shape[axis]
        v = np.take(c, range(2 * r + 1, n), axis) - np.take(c, range(0, n - 2 * r - 1), axis)
    return v


def _spread(m, cost):
    """Cheapest way to reach every movement from a neighbor's, paying `cost` per pixel of difference."""
    n = m.shape[-1]
    for axis in (-2, -1):
        m = np.moveaxis(m, axis, 0)
        for k in range(1, n):
            np.minimum(m[k], m[k - 1] + cost, out=m[k])
        for k in range(n - 2, -1, -1):
            np.minimum(m[k], m[k + 1] + cost, out=m[k])
        m = np.moveaxis(m, 0, axis)
    return m


def _agree(cost):
    """Shares costs along rows and columns in both directions, so neighboring pixels settle on similar movements."""
    total = np.zeros_like(cost)
    for axis in (0, 1):
        c = np.moveaxis(cost, axis, 0)
        for order in (range(c.shape[0]), range(c.shape[0] - 1, -1, -1)):
            out, last = np.empty_like(c), None
            for i in order:
                if last is None:
                    out[i] = c[i]
                else:
                    floor = last.min((-2, -1), keepdims=True)
                    out[i] = c[i] + np.minimum(_spread(last.copy(), SMOOTH), floor + SMOOTH * 6) - floor
                last = out[i]
            total += np.moveaxis(out, 0, axis)
    return total


def _shift(im, dy, dx, fill=0):
    h, w = im.shape[:2]
    out = np.full_like(im, fill)
    ya, yb, xa, xb = max(0, -dy), min(h, h - dy), max(0, -dx), min(w, w - dx)
    if ya < yb and xa < xb:
        out[ya:yb, xa:xb] = im[ya + dy:yb + dy, xa + dx:xb + dx]
    return out


def between(a, b, t, colors):
    """The drawing a fraction t of the way from a to b. Both are palette-index images; 0 is transparent."""
    if t <= 0 or (a == b).all():
        return a
    if t >= 1:
        return b
    used = np.argwhere((a > 0) | (b > 0))
    if not (a > 0).any() or not (b > 0).any():
        return a if t < 0.5 else b
    (y0, x0), (y1, x1) = used.min(0), used.max(0) + 1
    y0, x0 = max(0, y0 - 4), max(0, x0 - 4)
    y1, x1 = min(a.shape[0], y1 + 4), min(a.shape[1], x1 + 4)
    crop = np.s_[y0:y1, x0:x1]
    new = _draw(a, b, t, colors, crop, True)
    if not holds_together(new, a, b):
        other = _draw(a, b, t, colors, crop, False)
        if holds_together(other, a, b):
            return other
    return new


def _draw(a, b, t, colors, crop, swinging):
    out = np.zeros_like(a)
    # start from whichever drawing is closer, so there is always one complete player to move
    bare_a, bare_b = take_off(a), take_off(b)
    stick_a, stick_b = Stick(a, bare_a), Stick(b, bare_b)
    path = swing(stick_a, stick_b, t) if swinging and stick_a.ok and stick_b.ok else None
    if path is None:        # no clear swing: move the stick like any other part
        bare_a, bare_b = a, b
    out[crop] = _move(bare_a[crop], bare_b[crop], t, colors) if t < 0.5 else _move(bare_b[crop], bare_a[crop], 1 - t, colors)
    if path is not None:
        near = stick_a if t < 0.5 else stick_b
        for y, x in path:
            if 0 <= y < out.shape[0] and 0 <= x < out.shape[1]:
                if near.in_front or out[y, x] == 0 or is_shadow(out[y, x]):
                    out[y, x] = near.color
    return out


def field(a, b, colors):
    """How far each pixel of a moves to reach b, as (dy, dx)."""
    look = colors.astype(np.float32) / 255 * np.array([0.9, 1.1, 0.8], np.float32)
    n = 2 * REACH + 1
    solid = a > 0
    ca, cb = look[a], look[b]
    cost = np.empty(a.shape + (n, n), np.float32)
    for i in range(n):
        for j in range(n):
            pb = _shift(b, i - REACH, j - REACH)
            diff = np.abs(ca - _shift(cb, i - REACH, j - REACH)).sum(-1)
            cost[:, :, i, j] = np.where(solid, np.where(pb == 0, EMPTY, diff), np.where(pb == 0, 0, EMPTY * 0.35))
    near = _box(cost, PATCH) / (2 * PATCH + 1) ** 2
    cost = np.where(solid[..., None, None], near + cost * 0.5, 0)
    d = np.abs(np.arange(n) - REACH)
    cost += np.where(solid[..., None, None], STAY * (d[:, None] + d[None]), 0)
    best = _agree(cost.astype(np.float32)).reshape(a.shape + (-1,)).argmin(-1)
    return best // n - REACH, best % n - REACH


def is_shadow(im):
    return (im > 0) & (im % 16 == SHADOW)


def _move(a, b, t, colors):
    shadow_a, shadow_b = is_shadow(a), is_shadow(b)
    body, target = np.where(shadow_a, 0, a), np.where(shadow_b, 0, b)
    dy, dx = field(body, target, colors)
    out, order = np.zeros_like(a), np.full(a.shape, 1e9)
    h, w = a.shape
    for y, x in np.argwhere(body > 0):
        fy, fx = t * dy[y, x], t * dx[y, x]
        v, u = int(np.floor(y + fy + 0.5)), int(np.floor(x + fx + 0.5))
        if 0 <= v < h and 0 <= u < w:
            far = abs(fy) + abs(fx)          # where two parts meet, keep the one that moved less
            if far < order[v, u]:
                order[v, u], out[v, u] = far, body[y, x]
    out = mend(tidy(tidy(out)))
    return np.where(out > 0, out, np.where(shadow_a, a, 0))


def tidy(im):
    """Drops lone specks and fills one-pixel holes, which read as flicker once the drawing moves."""
    p = np.pad(im, 1)
    around = np.stack([p[1 + y:p.shape[0] - 1 + y, 1 + x:p.shape[1] - 1 + x]
                       for y in (-1, 0, 1) for x in (-1, 0, 1) if y or x])
    count = (around > 0).sum(0)
    out = im.copy()
    out[(im > 0) & (count <= 1)] = 0
    hole = (im == 0) & (count >= 6)
    for y, x in np.argwhere(hole):
        v = around[:, y, x]
        out[y, x] = np.bincount(v[v > 0]).argmax()
    return out


def parts(im):
    """The separate pieces of a player, largest first, ignoring the shadow. Touching corners count as joined."""
    todo = {tuple(p) for p in np.argwhere((im > 0) & ~is_shadow(im))}
    found = []
    while todo:
        stack, piece = [todo.pop()], []
        while stack:
            y, x = stack.pop()
            piece.append((y, x))
            for q in [(y + i, x + j) for i in (-1, 0, 1) for j in (-1, 0, 1)]:
                if q in todo:
                    todo.remove(q)
                    stack.append(q)
        found.append(piece)
    return sorted(found, key=len, reverse=True)


def mend(im):
    """Joins a piece that has drifted a pixel or two off, in its own color."""
    pieces = parts(im)
    if len(pieces) < 2:
        return im
    out, joined = im.copy(), np.array(pieces[0])
    for piece in pieces[1:]:
        p = np.array(piece)
        gap = np.abs(p[:, None] - joined[None]).max(-1)
        i, j = np.unravel_index(gap.argmin(), gap.shape)
        if gap[i, j] <= MEND:
            n = gap[i, j]
            for k in range(1, n):
                y, x = np.rint(p[i] + (joined[j] - p[i]) * k / n).astype(int)
                out[y, x] = im[tuple(p[i])]
            joined = np.vstack([joined, p])
    return out


def holds_together(new, a, b):
    """Whether a new drawing is as solid as the two originals around it."""
    def loose(im):
        found = parts(im)
        return sum(map(len, found[1:])), sum(map(len, found))
    (free, size), (free_a, size_a), (free_b, size_b) = loose(new), loose(a), loose(b)
    return free <= max(free_a, free_b) + LOOSE and size >= 0.85 * min(size_a, size_b)
