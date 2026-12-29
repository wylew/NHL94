"""Swings a stick between two drawings. A stick is stiff, so it turns about the hands instead of stretching."""
import numpy as np

STICK = 14           # palette entry used only for sticks
POINTS = 14          # samples along the stick, hands to blade
TOO_FAR = np.radians(130)   # beyond this we can't tell which way it swung


def is_stick(im):
    return (im > 0) & (im % 16 == STICK)


def take_off(im):
    """The player without his stick, with the gap it leaves across the body filled in."""
    out = np.where(is_stick(im), 0, im)
    gaps = [tuple(p) for p in np.argwhere(is_stick(im))]
    for _ in range(3):
        fill = {}
        for y, x in gaps:
            around = out[max(0, y - 1):y + 2, max(0, x - 1):x + 2]
            solid = around[(around > 0) & (around % 16 != 15)]
            if len(solid) >= 5:
                fill[y, x] = np.bincount(solid).argmax()
        for p, v in fill.items():
            out[p] = v
        gaps = [p for p in gaps if p not in fill]
        if not fill:
            break
    return out


class Stick:
    def __init__(self, im, body):
        p = np.argwhere(is_stick(im)).astype(float)
        self.ok = len(p) >= 6
        if not self.ok:
            return
        self.color = int(im[tuple(p[0].astype(int))])
        self.in_front = (body[tuple(p.astype(int).T)] > 0).sum() >= 3
        solid = np.argwhere((body > 0) & (body % 16 != 15))
        middle = solid.mean(0)
        gap = np.hypot(*(p[:, None] - p[None]).transpose(2, 0, 1))
        i, j = np.unravel_index(gap.argmax(), gap.shape)

        def like_blade(k):          # the blade is the thick end, and the end away from the body
            return (gap[k] < 5).sum() * 1.2 + np.hypot(*(p[k] - middle)) * 0.6
        if like_blade(i) > like_blade(j):
            i, j = j, i
        self.hands = p[i]
        away = p - self.hands
        reach = np.hypot(*away.T)
        self.length = reach.max()
        at = np.linspace(0, 1, POINTS)[1:]
        order = np.argsort(reach)
        path = []
        for s in at:
            near = np.exp(-((reach / self.length - s) * POINTS / 1.2) ** 2) + 1e-9
            path.append((away * near[:, None]).sum(0) / near.sum())
        path = np.array(path)
        self.angle = np.arctan2(*(path[-1]))
        self.bend = wrap(np.arctan2(path[:, 0], path[:, 1]) - self.angle)
        self.bend[:3] = np.clip(self.bend[:3], -0.6, 0.6)
        self.reach = np.hypot(*path.T)
        steps = np.histogram(reach[order], bins=POINTS - 1, range=(0, self.length + 0.01))[0]
        self.thick = steps / max(1, self.length / (POINTS - 1)) > 1.45


def wrap(a):
    return (a + np.pi) % (2 * np.pi) - np.pi


def swing(a, b, t):
    """Pixels of the stick a fraction t of the way from Stick a to Stick b, or None if it can't be judged."""
    turn = wrap(b.angle - a.angle)
    if abs(turn) > TOO_FAR:
        return None
    hands = a.hands + (b.hands - a.hands) * t
    angle = a.angle + turn * t + a.bend + wrap(b.bend - a.bend) * t
    reach = a.reach + (b.reach - a.reach) * t
    points = np.vstack([hands, hands + np.stack([np.sin(angle), np.cos(angle)], 1) * reach[:, None]])
    thick = (a if t < 0.5 else b).thick
    out = []
    for k in range(len(points) - 1):
        p, q = points[k], points[k + 1]
        n = max(1, int(np.ceil(np.abs(q - p).max())))
        flat = abs(q[1] - p[1]) >= abs(q[0] - p[0])
        for i in range(n + 1):
            y, x = np.rint(p + (q - p) * i / n).astype(int)
            out.append((y, x))
            if thick[k]:
                out.append((y + 1, x) if flat else (y, x + 1))
    return list(dict.fromkeys(out))
