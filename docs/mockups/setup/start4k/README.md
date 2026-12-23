# The start of the first setup, in 4K

The logo's three pieces fly in and lock together. Every leaf near them is a real 3D leaf that turns on its own stem. The picture stands still (no zoom), and every video frame is drawn for real.

| Step | File |
|---|---|
| 1. Pick the branches that move | `leafpick.py` |
| 2. Work out how each leaf moves as a piece flies past | `leafsim.py` |
| 3. Draw the forest without those branches, then the leaves for every frame | `leafr4.py plate`, `lkrun.sh fwd` |
| 4. Text and logo in 4K | `ov4.js` |
| 5. Add mist, sunbeams, the logo's light, logo and text | `open4.py run 0 239` |

Sound: `drafts.py <1-5>` makes the five drafts (cinematic, warm analog, heavy bass, clean and modern, forest drums) with the instruments in `synth.py`. `sndcheck.py` measures loudness, hiss, clicks and balance.

Picked: draft 4, clean and modern (`sound/logo-clean-modern.flac`). Button sounds: `uisnd.py`, style A, one soft tap for every button (`sound/button-click.wav`) and a quieter tick when pointing (`sound/button-point.wav`).

Finish: `final4k.sh 4k` (3840 x 2304) and `final4k.sh small` (1800 x 1080). `chk.py <first> <last>` looks for jumps and broken frames.

Status: done, 240 frames, 8 seconds. Waiting for approval. Next, only after a yes: the walk through the setup, every frame drawn for real.
