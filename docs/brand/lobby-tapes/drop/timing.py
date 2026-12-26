"""When everything happens, in pictures (30 a second). shot.py, join.py and sound.py all read this."""
import math
HIT = 36          # the tape touches the floor
SLOW = 1.4        # the fall up to there is this much slower than from a full metre: as if dropped from lower, so you catch it
REACT = HIT + 10   # whoever holds the camera only now notices: about a third of a second, like a real person
HOLD = 152        # the pan up starts
WALK = 188        # the walk's first picture (240 in the film)
LEVEL = 216       # the pan is done
FAR, NEAR = .34, .205      # how far the camera is from the tape, in metres: at the start, and after the slow move in


def fall(k):      # which moment of fall.npy (it touches down at 13.6 there)
    return max(13.6 - (HIT - k) / SLOW, 0) if k < HIT else 13.6 + (k - HIT)


def focus(k):     # metres the focus is off by: caught out by the tape, a little too far, too near, then sharp, and one small doubt later on
    R = REACT; P = ((0, 0.), (HIT, 0.), (R, .016), (R + 9, .044), (R + 22, -.016), (R + 31, .006), (R + 39, 0.), (R + 56, 0.), (R + 64, .026), (R + 74, -.007), (R + 82, 0.), (400, 0.))
    for (a, x), (b, y) in zip(P, P[1:]):
        if a <= k <= b: t = (k - a) / (b - a); return x + (y - x) * t * t * (3 - 2 * t)
    return 0.


def notice(k):    # 1 = still looking where nothing happens, 0 = on the tape. A hand swings over, goes a touch too far and comes back
    t = (k - REACT) / 30
    if t <= 0: return 1.
    z, w = .72, 8.5; d = w * math.sqrt(1 - z * z); return math.exp(-z * w * t) * (math.cos(d * t) + z * w / d * math.sin(d * t))
