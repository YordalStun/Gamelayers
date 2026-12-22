# Forest transition (Library → Settings)

Status: **draft, waiting for approval.** Nothing in the client has changed yet.

Themes and the list of every screen change are in [SCREENS.md](SCREENS.md).

## What happens

The forest is always there. The Library sits at one spot in it and Settings at another, and only the pages change.

| Time | Opening Settings |
|---|---|
| 0.0 s | Click. A real scanned leaf drops in at the top and casts a soft shadow on the page |
| 0.1–1.5 s | It curves down in three swings without ever stopping. Each swing clears part of the Library page off the forest behind it |
| 1.3–3.3 s | The camera glides right, from shade into the light. A big mossy trunk passes in front, and Settings is already there behind it |

Closing takes 1.25 s: the camera glides back, the trunk covers Settings, and the Library appears on its other side. A few leaves are pulled along.

The header stays on screen the whole time because both pages share it. Only its labels change, while the trunk passes under them.

## How it would fit in the client

- **Leaf:** a small see-through clip of the leaf turning on the spot. The client moves it along the path in `path.py`, in fractions of the window, so it works at any window size.
- **Leaf wipe:** a small mask worked out from the same path, applied to the real, live page (not a screenshot).
- **Trunk:** each camera frame comes with a small mask of the trunk, so the client can draw the live pages behind it.
- **Forest:** one short clip for the camera move (played backwards to close) and two 8-second loops, one behind the Library and one behind Settings, rendered at 16:9 and cropped to fill the window.
- **Library page:** it needs the same see-through treatment as Settings.
- **Settings page:** today it paints a solid background in its own child window (`SettingsWindow::paint`). It needs to draw the forest frame first, then see-through panels on top.
- **Playback:** the client already ships FFmpeg, so it can decode the clips. The window needs a 60 fps timer during the transition and 30 fps for the loop.
- **Staying out of the way:**
  - Any click or key skips straight to Settings.
  - If Windows animations are turned off, Settings opens instantly on a still forest picture.
  - While a game is being recorded, no animation: a still picture only.
  - The loop stops when the window is hidden, minimised or not in front.

## Making it again

Needs Python 3.13, FFmpeg and about 1 GB of downloads. No graphics card needed.

```
python3 -m venv bvenv && bvenv/bin/pip install bpy==5.3.1 numpy pillow scipy numba opencv-python-headless OpenEXR
```

Run everything from one working folder that holds these scripts:

1. `dl.py` downloads the scans, `build.py` builds the scene (`forest.blend`).
2. `render.py shadow 1536` saves where the sun is blocked, which the god rays need.
3. `render.py plate …`, `render.py range …` and `leaf.py …` render the views, the camera move and the leaf. `render_all.sh` has the exact commands.
4. `compose.py` puts it over the client screenshots (`shots/`, from the CI "screenshots" artifact). `final.py` makes the videos.

`fx.py` draws the god rays, mist and colours. The rays use the trees' real shadows, so they line up with the sun patches on the ground, and they add about a second per frame instead of minutes.

## Credits

All scans are CC0 (free to use, no credit required): plants, bark and ground from [Poly Haven](https://polyhaven.com), leaves from [ambientCG](https://ambientcg.com).
