"""When everything happens, in pictures (30 a second). shot.py, join.py and sound.py all read this."""
import math
HIT = 36          # the tape touches the floor
SLOW = 1.4        # the fall up to there is this much slower than from a full metre: as if dropped from lower, so you catch it
HOLD = 142        # the pan up starts
WALK = 178        # the walk's first picture (240 in the film)
LEVEL = 206       # the pan is done
FAR, NEAR = .34, .205      # how far the camera is from the tape, in metres: at the start, and after the slow move in


def fall(k):      # which moment of fall.npy (it touches down at 13.6 there)
    return max(13.6 - (HIT - k) / SLOW, 0) if k < HIT else 13.6 + (k - HIT)


def focus(k):     # metres the focus is off by: caught out by the tape, a little too far, too near, then sharp, and one small doubt later on
    P = ((0, .000), (HIT, .030), (HIT + 10, .046), (HIT + 24, -.016), (HIT + 34, .006), (HIT + 42, 0), (HIT + 58, 0), (HIT + 66, .026), (HIT + 76, -.007), (HIT + 84, 0), (400, 0))
    for (a, x), (b, y) in zip(P, P[1:]):
        if a <= k <= b: t = (k - a) / (b - a); return x + (y - x) * t * t * (3 - 2 * t)
    return 0.
