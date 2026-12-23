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

They run from the working folder the other setup scripts use; names of pictures and scenes are the ones from there.
The start of the film (logo and welcome) is `../start4k`.
