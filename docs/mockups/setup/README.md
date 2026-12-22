# First setup (being designed, one screen at a time)

The plan is in `TODO.md`, section 6.5. These scripts draw the drafts.

## Screen 1: Welcome aboard

1. Dark forest before sunrise. The logo's three layers fly in between the trees and light them up as they pass.
2. They drop into place one by one: 1.7, 2.0 and 2.3 seconds in. The sun comes up behind them.
3. "Welcome aboard" and two cards, **Recommended** and **Custom**. Everything is on screen by 4 seconds.
4. The logo turns slightly while it waits, so its layers show their depth.
5. Choosing a card flies the camera through the logo and into the next screen.

On the very first start this takes the place of the splash. Low performance mode and "animations off" show the finished picture straight away.

| File | What it does |
|---|---|
| `rays.py` | Works out the moving sunbeams once |
| `ui.html`, `ov.js` | The text, the cards and the logo layers |
| `open.py` | Puts it all together, picture by picture |
| `sound.py` | The sound: birds, three soft notes, one warm chord |
| `go.sh` | Runs it all |

They reuse the forest from `../forest`: its full-quality Library picture and its light code.
