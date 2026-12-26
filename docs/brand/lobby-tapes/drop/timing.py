"""When everything happens, in pictures (30 a second). shot.py, join.py and sound.py all read this."""
import math
HIT = 36          # the tape touches the floor
REACT = HIT + 10   # whoever holds the camera only now notices: about a third of a second, like a real person
PUSH = REACT + 24, REACT + 100      # the one slow move in: after a moment to look at the tape
HOLD = 182        # everything stands still. The picture freezes here, behind "Welcome aboard", until Recommended or Custom is chosen
LOOP = 120        # while it waits, light and leaves go round in this many pictures (4 seconds) and end where they began
WALK = HOLD + 46  # after the click: the pan up runs; this is the walk's first picture (240 in the old film)
LEVEL = HOLD + 76 # the pan is done
FAR, NEAR = .33, .232      # how far the camera is from the tape, in metres: at the start, and after the slow move in


def focus(k):     # metres the focus is off by: caught out by the tape, a little too far, too near, then sharp, and one small doubt later on
    R = REACT; P = ((0, 0.), (HIT, 0.), (R, .016), (R + 9, .044), (R + 22, -.016), (R + 31, .006), (R + 39, 0.), (R + 58, 0.), (R + 67, .014), (R + 77, -.004), (R + 85, 0.), (400, 0.))
    for (a, x), (b, y) in zip(P, P[1:]):
        if a <= k <= b: t = (k - a) / (b - a); return x + (y - x) * t * t * (3 - 2 * t)
    return 0.
