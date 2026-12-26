# Testing Lobby Tapes on your PC

Every download is named with its build, e.g. `LobbyTapes-0.1.0-build34-win64`.
The client and server from the same GitHub run always have the same build
number. The client shows it on the splash screen, in the tray tooltip, in the
Library title bar and under **About**. Right-click `LobbyTapes.exe` →
Properties → Details shows it too.

## Getting Lobby Tapes

Open the repository on GitHub → **Releases** → the newest one, and download
**Lobby-Tapes-Setup.exe** (under 2 MB). It shows the splash, gets the rest,
installs it for you only and opens it. From then on Lobby Tapes updates itself.

Windows SmartScreen will warn about an unsigned app. Choose **More info → Run anyway**.

A build that isn't released is under **Actions** → its **Build** run →
**LobbyTapes-Setup-…** (the full installer) or **LobbyTapes-…-win64** (unzip it
anywhere, keep the `.dll` files next to `LobbyTapes.exe`).

## 1. Quick check (2 minutes)

Open PowerShell in the unzipped folder:

```powershell
.\LobbyTapes.exe --version
.\LobbyTapes.exe --selftest
Get-Content "$env:LOCALAPPDATA\LobbyTapes\logs\selftest.log"
```

On your RTX PC every line should say `PASS`. The two lines worth checking:

- `video encoder on this machine: h264_nvenc` (NVENC is working)
- `Windows.Graphics.Capture available`

## 2. First start

Double-click `LobbyTapes.exe`.

- [ ] The splash screen shows the logo animation and `V0.2 beta · Build N`
- [ ] After the splash, the Library window opens with a "Lobby Tapes is running" notification
- [ ] A tray icon appears (the logo tile). On Windows 11 it may be hidden under the **^** arrow next to the clock. Hover over it: the tooltip shows the build
- [ ] Closing the Library keeps the app running in the tray. Quit it from the tray menu
- [ ] Right-click the tray icon: the menu opens, and **About** shows the build and FFmpeg
- [ ] Double-click the tray icon: the Library opens with the build in its title

## 3. League of Legends

1. Start League and play a match. Practice Tool counts, and so does a custom game against bots.
- [ ] When the loading screen appears, a "Recording League of Legends" notification shows and the tray icon gets a red dot
- [ ] No yellow border around the game (Windows 11)
- [ ] Press **Ctrl+Alt+M** in game: a "Marked" pill shows at the top of the screen with a chime
- [ ] Get a kill: a "Kill" pill with a slightly higher chime (deaths and assists are saved without a pill)
- [ ] The Library header shows `Recording … · h264_nvenc · 1920x1080 · League events on`
2. Finish or leave the match and close the game.
- [ ] A "Saved League of Legends · length · markers · highlights" notification shows within a few seconds, also after a long match
- [ ] Click that notification: the Library opens on that match, and it plays
- [ ] The Library lists the session with a marker list on the right; double-click it to play
- [ ] Folder `Videos\LobbyTapes\recordings\<date>_lol` has `recording.mp4` and `session.json`, and no `.mkv`

Check in the MP4:

- [ ] Video is smooth at 60 fps and audio is in sync, at the start and at the end
- [ ] It has 6 audio tracks. In VLC: Audio → Audio Track. The tracks are Full mix, Mic, Discord, Game, Rest of system, Everything but your mic
- [ ] If Windows never gave the game its own sound, the log says "making the full mix from the speakers" and saving takes longer
- [ ] The Full mix has the game, Discord and your voice, each once: nothing hollow or echoing. Music played during the match isn't in it
- [ ] The Game track has only game sound; the Discord track has only Discord (if Discord was in a call)

If the video is black, set League's window mode to **Borderless**. Some PCs can't capture true exclusive fullscreen. Tell me if this happens, because it decides which capture fallback to build next.

## 3b. Game packs

1. Press **Game packs** at the top of the Library and search for a game you have. Press **Get**.
2. If it needs a setting in the game, the steps open right away. If it asks for your name in the game, type it in.
3. Play for a few minutes, then close the game. The recording has moments, and the pack's page says when the game last told us something.
4. Record a game that has a pack you didn't get: the Library offers it once, at the bottom. After **No thanks** it never asks again.

**Most wanted:** any pack that stays silent or marks the wrong thing. Send the log (Settings, About, Open logs) and say what happened when.

## 4. Things that should not break it

- [ ] Alt-Tab out of the game for a minute, then back: the video holds the last frame and the recording continues
- [ ] Change League's resolution mid-game: a `recording_part2.mp4` appears
- [ ] Unplug or replug your headset mid-game: the mic or mix track keeps recording
- [ ] End the `LobbyTapes.exe` process in Task Manager mid-game, then start the app again: the session shows as **Recovered** with an MP4
- [ ] Press **Ctrl+Alt+R** while recording: the recording stops, and League isn't recorded again until it restarts

## 5. Your crew's server

`docs/SERVER.md` shows how to start it. For a first try, run it on the same PC.

**Connect**
- [ ] Start `gl_server.exe`. It shows one line. In the app: **Crew**, paste it under **Self-hosted**, press **Continue**
- [ ] Pick a name, user name, password and crew name. The Crew page opens, and **Admin** is there
- [ ] The Library header says `Crew Clips: in sync (both build N)`
- [ ] Open a match a friend was in too: they're next to the video with their score, and their kills are under the timeline
- [ ] **Start multicam**: the friend's view joins in when it's here, both show the same moment, clicking the small one makes it the big one
- [ ] **Full quality**, "Ask for this minute": the friend gets the question on their Crew page

**With a friend (or a second PC)**
- [ ] Admin › Speed & address: set the address friends use. On the Crew page, **Copy invite** and send it
- [ ] They paste it, pick a name, and show up on your Crew page as online within half a minute
- [ ] They don't see **Admin**
- [ ] Start a game: the other PC shows which one within half a minute
- [ ] Change your name under **You**: the other PC shows the new one

**Sending**
- [ ] After a match, Crew › Transfers shows the copy being made, then sent
- [ ] Start a new match during that: it pauses at once and goes on after the match
- [ ] Press **Share** on a saved clip: it shows up under Clips on the other PC, and can be watched and saved there
- [ ] **Clip with both of you:** open a match you played together, start Multicam, press Make a clip and click your friend's view. The clip cuts to them, and Preview shows it with the cuts
- [ ] Save it with **Get … in full quality first** on. Your friend is asked, and the clip shows up by itself once they said yes
- [ ] **Ask for a clip** from your friend's match. They pick a clip or say no, and you see which

**Encoding**
- [ ] Admin › Encoding: run the speed test, switch it on, set the quiet hours to now, and see the copies get smaller
- [ ] Start a game: it says it's waiting

## Setup and updates

- [ ] The small setup shows the splash with how much it has, then the first setup opens by itself. It should feel like one thing
- [ ] First setup: the film runs smoothly, the steps and the door sound right on time, and it goes quiet when you click another window
- [ ] Recommended: the test starts only after a yes, and the forest stands still while it runs
- [ ] Custom: your choices are the ones in Settings afterwards
- [ ] With two drives: the archive is suggested on the one with the most room. Old matches in it still show in the Library and still play
- [ ] **Settings › About › First setup** opens it again
- [ ] Turn the internet off and open it: it says so, with **Try again**
- [ ] When a newer release is out: **Restart to update** shows at the top of the Library within a few hours, or at once after **Settings › About › Look now**
- [ ] Press it: the splash says "Updating to build N" and the new version opens
- [ ] Leave it: it's updated by itself the next time you open it, or while you're away with the window closed. Never while a game is open

## Where to look when something goes wrong

- Logs: `%LOCALAPPDATA%\LobbyTapes\logs\lobbytapes.log`, and `%LOCALAPPDATA%\LobbyTapes\updates\setup.log` for the setup
- Settings: `%LOCALAPPDATA%\LobbyTapes\config.json`. Delete this file to reset to defaults.

Send the log together with the build number.

## Not built yet

- Cloud. Connecting to your own server is what works now.
- The hut and the other first-setup screens.
- The "Rest of system" track currently includes Discord. Windows can exclude only one app's audio per stream, so "everything except the game" is the nearest match.
