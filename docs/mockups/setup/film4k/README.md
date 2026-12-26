# The whole first setup as one film, in 4K

Every frame is really rendered at 3840 x 2304. No frame generation, no zoom: the camera walks.

- `tl.py`: the film on one clock (30 frames a second) and the camera for every frame.
- `mk.py` writes `fin.py`, the renderer: one frame at a time with real motion blur, and the mist inside the render. At a screen that stands still: one clean picture plus the moving leaves on their own.
- `pick.py`, `leafmove.py`: which leaves move at each screen, and how. Each leaf moves by itself.
- `worklist.py`, `go.sh`: the list of everything to render, and working through it. Finished pictures are skipped, so it can stop and go on at any time. `chain.sh` starts it, one queue at a time. A full frame needs about 9 GB of memory: nothing else big next to it. The textures are cut into tiles (`tx/`, made by itself the first time) and only the pieces a frame needs are loaded; without that the scene needs more than 14 GB.
- `comp4.py run <part> <parts>`: puts a frame together (sunbeams, fire, the screens, the mouse, a breath of grain).
- `hut4_from_hut.py`: turns `../hut/hut.py` into the 4K hut: sharper furniture, burnt logs and coals, a stone firebox, books on the shelf. `get4.py` fetches the sharper models (Poly Haven, CC0).
- `platehut.py`, `chain2.sh`: the welcome picture with the hut far back in the trees, so nothing appears out of nowhere when the walk starts. `../start4k/open4.py` puts it together.
- `leafr4h.py`, `chain3.sh`: the welcome's moving leaves for the first moments of the walk, while the logo flies past; then the queue goes on. `shrink.py` makes finished leaf layers small on disk (14.6 GB to 3.3 GB) and checks each one.
- `flick.py <first> <last>`: looks for flicker in finished frames. Only one `comp4.py` runs at a time (it waits by itself): two next to a render need more memory than there is.
- `pn4.js`, `cap5.js`, `cur4.js`: the screens, the app's main screen and the mouse in 4K.
- `bench.py`, `bench.sh`: how long a piece of a frame takes with other settings, and how it compares with a very clean picture. The light tree has to stay on: without it the leaves go soft.
- `hq.sh <frame:samples:x0,x1,y0,y1>`: a quick 4K look at a piece of the hut. `see.py` shows it.

## From the walk that came back to the app's clips (24 December 2026)

The whole walk was rendered on a gaming PC (`../pc`): 2,399 pictures at 3840 x 2304, "finer". It comes back as one video of pure light, without colouring.

- `final.py <clip>`: the walks between the screens (leg2 to leg8, up), coloured and packed. `fastlook.py` is the same colouring as `comp4.py`, three times quicker (0.02 of 255 apart on average).
- `open4k.py`, `join4k.py`: the logo flying in, waiting and flying past, picture by picture, then packed.
- `stand4.py`, `stops4k.py`, `join4k.py`: the standing shots. The film stands still for less time than a clip lasts, so a clip can't just repeat it: the leaves come round every 4 seconds, the sunbeams every 8, the fire every 10. `stand4.py` takes the light off a real picture (it knows the formula and, from `depth.sh`, how far away everything is) and puts on the light of the moment it needs.
- `leaves.sh`: at "folders" and "start with your PC" the film stood still for less than 4 seconds. The few moments of the leaves that were missing (12 and 9 pictures) were rendered here.
- Clips that stand still have one full picture and no more: each new one shows as a tiny pulse.
- The walk itself is `walk-1.mkv` (688 MB, sha256 a8e1c5e2…f406e432) with `walk.json` (here): which picture is where in it. It isn't in the repository; the owner keeps it, and it's in the draft release "4K walk".
- 19 clips, 203 MB, HEVC in 10 bits, level 5.1. They are not in the repository but in the release `media-2`.

They run from the working folder the other setup scripts use; names of pictures and scenes are the ones from there.
The start of the film (logo and welcome) is `../start4k`.
