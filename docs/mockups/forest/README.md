# Forest transition (Library → Settings)

Status: **draft, waiting for approval.** Nothing in the client has changed yet.

## What happens

| Time | Opening Settings |
|---|---|
| 0.0 s | Click. A real scanned leaf drops in at the top and casts a soft shadow on the page |
| 0.1–1.75 s | It curves down in three swings without ever stopping. The forest appears along the leaf's own path, so the edge of the wipe always follows the leaf |
| 1.5–3.5 s | The camera glides right, past a mossy trunk, from shade into the light. It overlaps the end of the fall, so there is no dead gap |
| 2.8–3.4 s | Settings settles in over the forest: sidebar first, then the page |

Closing takes 0.95 s: Settings fades, and a gust of leaves blows the forest away from right to left.

The header stays on screen the whole time because both pages share it. Its background turns to glass over the forest.

## How it would fit in the client

- **Leaf:** a small see-through clip of the leaf turning on the spot. The client moves it along the path in `path.py`, in fractions of the window, so it works at any window size.
- **Wipe:** a small mask worked out from the same path, drawn over the real, live page (not a screenshot).
- **Forest:** one short clip for the camera move and one 8-second loop behind Settings, rendered at 16:9 and cropped to fill the window.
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
