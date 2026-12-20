# Game Layers: Feature TODO

Game Layers is a lightweight automatic game recorder for Windows. It detects games, records them, marks the big moments, compresses old footage, keeps audio per source, and lets friends sync recordings into multi-cam sessions.

Each feature below is written so that an AI or developer can build it without asking more questions. Items marked **Decision** are settled; items marked **Open** still need an answer before building.

## Tech stack (settled)

- **Language:** C++ (C++20 or later).
- **UI:** Win32 / WinUI. Native Windows look, lowest overhead.
- **Target:** Windows 10 and 11, 64-bit.
- **Build/test from Linux:** cross-compile the Windows binary here and run it under Wine. Native Windows testing on the user's PC is also needed for capture, audio and GPU work, which Wine cannot fully emulate.
- **Priorities:** lightweight, fast startup, low idle CPU and RAM, no heavy runtime dependencies.

---

## 1. Core recording

### 1.1 Automatic game detection
- Detect when a game starts and stops (process and window based).
- Start recording automatically when a game is detected; stop when it exits.
- Allow the user to add or remove games from a list, and to ignore processes.
- **Acceptance:** launching a listed game starts a recording within a few seconds, and closing it finalizes the file.

### 1.2 Recording pipeline
- Capture the game window or screen using Windows graphics capture (WGC or DXGI Desktop Duplication).
- Hardware-encode with the GPU encoder where available (NVENC, AMF, QuickSync), with a software fallback.
- Save each session as **one MKV file**, written in small chunks (about every 2 s) so a crash loses only the last few seconds.
- When the game closes, convert (remux) the MKV to MP4 with no quality loss and all five audio tracks. The MKV is deleted only after the MP4 is checked.
- A new file is started only if the game changes resolution mid-session.
- **Acceptance:** a 1-hour session survives an app crash with at most the last 5 seconds lost, and the recovered MKV is converted to MP4 on the next start.

### 1.3 Audio capture (per-source layers)
Each recording stores separate audio tracks:

| Layer | Source | Method |
|---|---|---|
| 1 | All tracks | Normal full mix of all sources, one track. |
| 2 | User mic | Default capture device (WASAPI capture). |
| 3 | Discord | Discord process audio only (per-process loopback, WASAPI). |
| 4 | Game | The game's process audio only (per-process loopback). |
| 5 | Rest of system | Everything not in Layers 2–4 (system loopback minus the above). |

- Each layer is its own audio track in the saved file.
- **Acceptance:** playing a game with Discord open produces separate tracks for game, Discord, mic and the rest.

---

## 2. Big moments and timeline

### 2.1 Marker sources
Every marker has a source, and the timeline shows each source in a different colour:

1. **Game API / events** (first choice): if the game exposes events (kills, deaths, round results), use them.
2. **Template matching** (fallback): if the game has no API, match on-screen icons (kill-feed icons, round banners) against reference images from the game pack. No OCR (text reading) in v1.
3. **Manual markers:** the user can always add a marker, either from the app or by pressing a hotkey in-game.

- Colours are set per source and are user-changeable.
- Markers are stored in a sidecar file next to the recording, so they can be edited later.
- **Acceptance:** a game with an API and a game without one both produce markers, and each marker shows its source colour on the timeline.

### 2.2 Timeline scrubbing
- A timeline per recording with all markers.
- Click or drag to scrub; jump marker-to-marker with keys.
- Filter the timeline by marker source.
- **Acceptance:** jumping to any marker lands within one second of its timestamp.

### 2.3 Highlight keeper
- Automatically keeps the footage around important markers (e.g. 30 s before to 10 s after) as highlight clips.
- Lets the user keep or delete footage without losing the original.
- **Acceptance:** highlights are created automatically at the end of a session, and deleting the source footage does not delete a kept highlight.

---

## 3. Compress later (archive)

### 3.1 Background compression
- When the PC is under light load, compress recordings and move them to the archive.
- Run only when **both** are true (see 3.2): the PC is idle, and the user's chosen schedule window is active.
- Pause immediately when the user starts something heavy (e.g. a game launch).
- **Acceptance:** compression stops within 5 seconds of a game starting.

### 3.2 Trigger rules (both are used)
- **Idle threshold:** run only when CPU and GPU load are below user-set limits (defaults: CPU < 25%, GPU < 25%).
- **Schedule window:** run only in a user-chosen time range (e.g. 01:00–07:00).
- Both must be satisfied for compression to run.

### 3.3 Codec options (user-selectable)
The user picks the archive codec in settings:
- **AV1** (strong compression, reasonable encode speed on modern GPUs).
- **H.265 / HEVC** (good compression, wide hardware support).
- **H.264** (quality-based settings, fastest, largest files).
- **H.266 / VVC** (maximum compression, very slow, not widely supported; offered as an option with a warning).
- Each codec has a quality setting (CRF-style) the user can adjust.

- **Acceptance:** each codec option can be selected, produces a playable archive file, and the original is kept until the archive file is verified.

---

## 4. Friend sync and multi-cam

### 4.1 Friend groups
- Friends join a group with an **invite code**.
- Group membership is managed by the hosted server.
- **Acceptance:** two users with the same invite code appear in the same group.

### 4.2 Game-presence detection
- The app detects when two or more group members are in the **same game** at the same time.
- A "multi-cam available" notice appears in the group.

### 4.3 Multi-cam timeline
- All group members' recordings for the same session are aligned in time.
- The user can view any member's camera, and switch between views while the timeline stays in sync.
- Scrubbing moves all views together.
- **Acceptance:** two synced recordings stay within 100 ms of each other while scrubbing and switching views.

### 4.4 Friend mic control
- Each friend's mic track can be turned up or down.
- **Local playback only:** this changes what the user hears, and does not change anyone's recording.
- Requires the friend's mic track to be shared to the group (see 4.5).

### 4.5 Sharing and privacy
- Each user chooses which of their tracks (mic, game, Discord, system) are shared with the group.
- Shared tracks are only seen by group members. Shared media is kept 7 days; downloads need owner consent.
- Password reset is done by the group owner. No email is stored.
- Group admin sets a weekly upload cap per friend. The client warns before it is reached.
- Leaving a group keeps the friend's footage until the 7-day retention ends.

### 4.6 Networking and media
- The **hosted server** (own VPS, C++) handles group membership, presence, sync metadata, and video storage.
- Video is **server-stored**, not peer-to-peer. After each game, a 720p multi-cam copy is uploaded in the background.
- Uploads and re-encoding run only while the player is in queue or idle. Never while in game.

### 4.7 Full-quality requests
- A friend can request full quality for a time range (e.g. when exporting a clip or using multi-cam on part of a session).
- Each request shows its time range, requester, estimated size and status to the whole group.
- The upload starts automatically. The owner then confirms; if declined, the server deletes it.

---

## 5. Settings and general app

- Start with Windows (optional).
- Hotkeys: manual marker, start/stop recording, open timeline.
- Storage: choose a recording folder and an archive folder; show free space.
- Low-resource mode: lower frame rate or resolution when the PC is busy.
- Minimal dark UI theme (light theme later).

---

## Decisions (from Q&A)

- **Default quality:** match the game's output resolution.
- **Capture target:** the game window/process, not whole monitors. Supports windowed, borderless and fullscreen.
- **Recording while idle in game:** record everything (no pausing for menus).
- **Storage:** user sets a total size cap; when full, oldest footage is compressed or removed.
- **Originals after compression:** deleted only after the archive is verified **and** older than the user's retention period.
- **Retention period:** user-configurable.
- **Timeline default:** marker list plus a scrub bar with thumbnails.
- **Game APIs (first wave):** League of Legends (live client data), Valorant (no public API, so template matching/manual), Counter-Strike 2 (Game State Integration).
- **Friend groups:** auto-share a session when group members are in the same game.

- **Accounts:** username and password.
- **Media path:** server-stored (see 4.6). No peer-to-peer video.
- **Shared media:** kept 7 days; downloads only with owner consent.
- **Marker detection:** game APIs where available, template matching for icons, manual markers. No OCR in v1.
- **Game support:** game packs (data), updated without an app update.
- **Test GPU:** NVIDIA (NVENC) first.
- **Recording file:** one MKV per session (crash-safe), converted to MP4 when the game closes. No 60 s segment files.
- **Server OS:** probably Windows, but kept open. The server must build and run on both Windows and Linux.
- **Server budget:** under $10/month (the 2 vCPU, 2 GB RAM, 100 GB VPS in `DESIGN.md` 8.1).
- **Group size:** one group of 5 on 100 GB. Weekly upload cap 9 GB per friend (about 6 hours of play), plus a 10 GB reserve for full-quality requests.
- **Admin login:** certificate plus a one-time code from an authenticator app.
- **Pack release bar:** at least 5 test clips per game, 95% of expected markers found, at most 1 false marker per clip.

## Open questions

See the "Open" section of `DESIGN.md`, section 11.
