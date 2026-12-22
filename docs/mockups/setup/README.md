# First setup (being designed, one screen at a time)

The plan is in `TODO.md`, section 6.5. These scripts draw the drafts.

## Screen 1: Welcome aboard

1. Dark forest before sunrise. The logo's three layers fly in between the trees and light them up as they pass.
2. They drop into place one by one: 1.7, 2.0 and 2.3 seconds in. The sun comes up behind them.
3. "Welcome aboard" and two cards, **Recommended** and **Custom**. Everything is on screen by 4 seconds.
4. The logo turns slightly while it waits, so its layers show their depth.
5. The leaves swing as each layer passes, then settle. A light breeze keeps them moving.
6. Choosing a card starts the walk. The logo comes apart, and its three pieces fly past on the left, on the right and overhead.

On the very first start this takes the place of the splash. Low performance mode and "animations off" show the finished picture straight away.

| File | What it does |
|---|---|
| `rays.py` | Works out the moving sunbeams once |
| `ui.html`, `ov.js` | The text, the cards and the logo layers |
| `open.py` | Puts it all together, picture by picture |
| `sound.py` | The sound: birds, three soft notes, one warm chord |
| `go.sh` | Runs it all |

They reuse the forest from `../forest`: its full-quality Library picture and its light code.

## The Recommended route: one walk through the forest

The camera walks 20 metres along a path: forward between the trees, turning a little with the path, and out into a sunny glade. It is a real move through the 3D forest, so near trees pass by and far ones barely move. No zoom and no sliding sideways.

| Stop | Screen | Then |
|---|---|---|
| 4 m | **Can we test your PC?** Yes, or safe settings | The test runs right here. The forest should stand still while it does, so it can't spoil the result |
| 8 m | **Here's what we suggest:** quality, format for old matches, look, drive | "Use these settings", or change something |
| 12 m | **Where should matches go?** Main recordings, then the archive | |
| 16 m | **How much space can we use?** One slider for each folder, in GB and hours | |
| 20 m | **You're all set,** in the glade | Opens the app |

Each screen stands in the forest a couple of metres past its stop. It comes into view as you walk up to it and fades as you walk through. A walk takes about 3 seconds.

| File in `route` | What it does |
|---|---|
| `hole.py` | Makes the glade: which trees and plants go |
| `walk.py` | Finds the path, clear of trunks and branches |
| `walkr.py`, `still.sh` | Draws the forest every 15 cm along it |
| `walkc.py` | Makes every picture in between, with its own mist and sunbeams |
| `panels.html`, `pn2.js`, `cur.js` | The screens and the mouse pointer |
| `film.py` | Timing, and putting it all together |
| `sound2.py` | Birds, a soft low breath for each walk, warm notes on arrival |
| `chain.sh` | Runs it all |
| `jumps.py` | Finds sudden jumps between two pictures |

In the app this becomes one short video per walk plus a still picture per stop, with the real buttons on top.
