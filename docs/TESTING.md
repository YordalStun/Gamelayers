# Testing Lobby Tapes on your PC

Every download is named with its build, e.g. `LobbyTapes-0.1.0-build34-win64`.
The client and server from the same GitHub run always have the same build
number. The client shows it on the splash screen, in the tray tooltip, in the
Library title bar and under **About**. Right-click `LobbyTapes.exe` →
Properties → Details shows it too.

## Getting the build

1. Open the repository on GitHub → **Actions** → the latest **Build** run on
   branch `claude/hopeful-galileo-z2ffu9`.
2. Download the **LobbyTapes-…-win64** artifact. The server is in
   **LobbyTapesServer-…-win64**.
3. Unzip the app anywhere, for example `C:\LobbyTapes`. Keep the `.dll` files
   next to `LobbyTapes.exe`.

Windows SmartScreen will warn about an unsigned app. Choose **More info → Run anyway**.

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

- [ ] The splash screen shows the logo animation and `Version 0.1.0 · Build N`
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
- [ ] A "Saved League of Legends · length · markers · highlights" notification shows within a minute
- [ ] The Library lists the session with a marker list on the right; double-click it to play
- [ ] Folder `Videos\LobbyTapes\recordings\<date>_lol` has `recording.mp4` and `session.json`, and no `.mkv`

Check in the MP4:

- [ ] Video is smooth at 60 fps and audio is in sync, at the start and at the end
- [ ] It has 5 audio tracks. In VLC: Audio → Audio Track. The tracks are Full mix, Mic, Discord, Game, Rest of system
- [ ] The Game track has only game sound; the Discord track has only Discord (if Discord was in a call)

If the video is black, set League's window mode to **Borderless**. Some PCs can't capture true exclusive fullscreen. Tell me if this happens, because it decides which capture fallback to build next.

## 4. Things that should not break it

- [ ] Alt-Tab out of the game for a minute, then back: the video holds the last frame and the recording continues
- [ ] Change League's resolution mid-game: a `recording_part2.mp4` appears
- [ ] Unplug or replug your headset mid-game: the mic or mix track keeps recording
- [ ] End the `LobbyTapes.exe` process in Task Manager mid-game, then start the app again: the session shows as **Recovered** with an MP4
- [ ] Press **Ctrl+Alt+R** while recording: the recording stops, and League isn't recorded again until it restarts

## 5. Friend server

See `docs/SERVER.md` to start a server and add a user. In the client, choose tray → **Connect to a friend server…** and pick that user's `.gl-cert` file.

- [ ] A sign-in window opens. Sign in with the temporary password, then choose your own
- [ ] The Library header says `Friend server: in sync (both build N)`
- [ ] With an older server build, the header and tray turn gold and say which side to update
- [ ] After a match, the header shows "Making the multi-cam copy: N%", then "Uploading…", then "up to date"
- [ ] Start a new match during the upload: it pauses at once and resumes after the match
- [ ] `gl_server --status` on the server shows the used space growing

## Where to look when something goes wrong

- Logs: `%LOCALAPPDATA%\LobbyTapes\logs\lobbytapes.log`
- Settings: `%LOCALAPPDATA%\LobbyTapes\config.json`. Delete this file to reset to defaults.

Send the log together with the build number.

## Not built yet

- Full-quality range requests in the client (the server side is done), the multi-cam viewer, the timeline player and clip editor, the settings window, archive compression, and the Windows installer.
- The "Rest of system" track currently includes Discord. Windows can exclude only one app's audio per stream, so "everything except the game" is the nearest match.
