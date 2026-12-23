# Lobby Tapes: Design

This document turns the features in `TODO.md` into a technical design. It is written so an AI or developer can start building from it. Items marked **Open** still need an answer.

---

## 1. Goals and constraints

- **Lightweight:** under 30 MB installed, idle CPU under 1%, idle RAM under 80 MB, fast startup (under 1 s to tray).
- **Native:** C++20, Win32 / WinUI, no bundled browser or heavy runtime.
- **Non-blocking capture:** the recorder must never stall the game. All encoding and disk writes happen off the render path.
- **Crash-safe:** each session is one MKV file written in small chunks, so a crash loses only the last few seconds.

---

## 2. Architecture

The app is one process with separate subsystems, each on its own thread(s), talking through typed message queues.

```
                  +-----------------------+
                  |        UI (Win32)     |  settings, timeline, friends
                  +----------+------------+
                             | commands / state events
+-----------+   +-----------v------------+   +------------------+
| Game      |-->|     Core controller    |<--| Friend sync      |
| detector  |   | (state machine, queues)|   | client (network) |
+-----------+   +--+-----+-----+-----+---+   +------------------+
                   |     |     |     |
          +--------v-+ +-v---+ | +---v-----------+
          | Capture  | |Audio| | | Marker engine |
          | + encode | |5 trk| | | API / icons / |
          +----+-----+ +--+--+ | | manual        |
               |          |    | +-------+-------+
               +----+-----+    |         |
                    v          |         v
              +-----+----------v--+  +---+-----------+
              | Session writer     |  | Sidecar index |
              | (MKV, then MP4)    |  | (markers JSON)|
              +---------+----------+  +---+-----------+
                        |                 |
              +---------v-----------------v---+
              | Storage: recordings + archive |
              +---------+---------------------+
                        |
              +---------v---------+
              | Archive compressor|  (idle + schedule gated)
              +-------------------+
```

### 2.1 Subsystems

| Subsystem | Responsibility | Threads |
|---|---|---|
| **Core controller** | Owns the app state machine (Idle, Recording, Compressing, Syncing). Routes messages. | Main UI thread + one controller thread |
| **Game detector** | Watches processes and windows, reports game start and stop, matches configured game list. | 1 low-priority poll thread (every 1 s) |
| **Capture** | Captures the game window using WGC; falls back to DXGI duplication for window-less cases. Passes frames to the encoder. | 1 capture thread |
| **Encoder** | Hardware encode (NVENC, AMF, QuickSync) via Media Foundation; software x264 fallback. | 1 encode thread |
| **Audio** | Five WASAPI streams: mic (capture), Discord and game (per-process loopback), system (loopback minus those two), and the full mix. | 1 audio thread per stream |
| **Session writer** | Writes encoded video and audio tracks into one MKV per session, flushing a cluster about every 2 s. Remuxes to MP4 when the session ends. | 1 I/O thread |
| **Marker engine** | Receives markers from game packs (API, template matching), and manual input. Writes them to the sidecar index with a source tag. | 1 marker thread; template matching runs on a worker pool |
| **Game pack loader** | Loads per-game packs (data files plus recognition rules). Packs can be updated without a full app update. See 4.4. | Runs on the controller thread at startup and on update |
| **Highlight keeper** | After a session, cuts clips around markers (default -30 s to +10 s) and records them as highlight entries. | Runs on the controller thread, after stop |
| **Archive compressor** | Re-encodes old recordings into the chosen archive codec when idle and in the schedule window. Verifies output before deleting originals. | 1 background worker, paused on game start |
| **Friend sync client** | Connects to the hosted server. Handles groups, presence and sync metadata. Streams shared tracks. | 1 network thread (async I/O) |

---

## 3. Recording pipeline

### 3.1 Flow

1. Detector sees a configured game process start.
2. Controller moves to **Recording** and opens a new session folder.
3. Capture attaches to the game window. Window-to-process matching uses the process ID.
4. Encoder and audio streams start. Frames and samples are queued.
5. Session writer writes one **MKV** file (`recording.mkv`). It closes a Matroska cluster and flushes it to disk about every **2 s**, so the file is playable up to the last flush if the app or PC crashes.
6. Game exits: capture stops, streams flush, the MKV is closed.
7. The MKV is remuxed (stream copy, no re-encode) to `recording.mp4`. The MP4 is checked with the audio integrity rule (section 3.3) and for matching duration. Only then is the MKV deleted. If the remux or check fails, the MKV is kept and the session still plays from it.
8. The session is marked complete. Highlight keeper runs and the session is ready for timeline review.

**Crash recovery:** on start, any session with an MKV and no `complete` flag is marked *recovered*, and steps 7 and 8 run on it.

**Why MKV first:** a normal MP4 is only playable once its index is written at the end, so a crash would lose the whole session. MKV stays playable while it is written. Media Foundation has no MKV writer, so a Matroska muxer is needed (libavformat, or a small in-house writer). Decision recorded in section 11.

### 3.2 Capture and encoding (decided)

**Capture: game window only, never the monitor.**
- API: **Windows Graphics Capture (WGC)**. The capture item is created from the game's window handle (`CreateForWindow`), not from a monitor (`CreateForMonitor`). Only that window's pixels are captured.
- Works for windowed, borderless and fullscreen games. Windows 11 can hide the capture border (`IsBorderRequired = false`); we use that on the Windows 11 test PC.
- Not used: DXGI Desktop Duplication, because it captures whole monitors.
- If the game window is closed or moved to another monitor, the session continues on the new window. If the window disappears, recording pauses (the MKV stays open) and resumes when it returns.
- Anti-cheat or protected games that block WGC: the session records audio, shows a clear notice, and the failure is logged (see section 9).

**Hardware encoding: NVIDIA NVENC (first target).**
- Captured frames stay on the GPU as D3D11 textures and are passed straight to the hardware encoder. No CPU copy in the normal path.
- Encoder access: Media Foundation hardware transform (the NVIDIA hardware MFT) via D3D11 device sharing. The NVIDIA Video Codec SDK is the fallback if the MFT path can't reach a needed setting.
- Live recording codec: **H.264** by default (most compatible). **AV1** is offered on RTX 40-series and newer cards, which have AV1 hardware encode. **HEVC** is also available under Advanced.

### 3.2a Settings window (decided)

- Simple view first: quality **templates** (Light, Balanced, High) set resolution, frame rate and bitrate. Balanced is the default.
- Audio devices are on the simple view: default microphone (with a level meter), output device, and Discord track toggle.
- **Advanced** is a collapsed dropdown with every detailed option (resolution, frame rate, live codec, encoder, bitrate, archive codec, archive timing, idle limits, retention, hotkeys).
- Unsupported options (e.g. AV1 on an older card) are shown but disabled with a reason.
- Mockup: `docs/mockups/settings-simple.html`.

### 3.2b Brand (decided)

- Logo: **A4, play button built from layers**. Shape from `docs/mockups/brand.html`; final colours, logo kit and animation in `docs/mockups/client.html`.
- **Logo colours (decided):** outer layer cyan #22D3EE to violet #A855F7, inner layer pink #F472B6 to gold #F59E0B, on night #0D0B1C. The original blue and amber versions in `brand.html` are retired.
- **Logo animation (decided):** full intro (2.3 s, then an idle glow), splash (0.6 s), recording (inner layer red, pulsing) and highlight (inner layer gold burst). Turned off when Windows animations are off.
- App opens with a **short splash** (about 1 s), then the Library window.
- Rate control: constant-quality (VBR with a target and cap) at the game's resolution, default 60 fps. Target bitrate set by the user (default chosen from resolution).
- Software fallback (x264 or x265) only when no hardware encoder is available. It is CPU-heavy and shows a warning in the UI.

**Archive encoding (compress later).**
- On the test PC (RTX), archive jobs use NVENC for **AV1** or **HEVC** when idle. This is fast and uses little CPU.
- The "best compression" option (**H.266 / VVC**) has no hardware encoder on consumer GPUs. It runs in software only, is very slow, and runs only in the schedule window. It is shown with a warning in settings.
- Archive quality is set as a CRF-style value for software codecs, and as a constant-quality target for NVENC.

**Capture details**

- The game window is captured with WGC (see above).
- If the game window changes size, the encoder reinitialises at the new resolution and the session continues in a new part file (`recording_part2.mkv`, and so on). This is the only case where a session has more than one file. The default is "match the game's resolution".
- Frame pacing: the capture callback writes into a fixed ring buffer of 4 frames. If the encoder falls behind, the oldest frame is dropped and the drop count is logged. This prevents stalls in the game.

### 3.3 Audio layers

Each session file contains these tracks, in this order:

| Track | Source | How captured |
|---|---|---|
| 0 | Full mix | Loopback of the default render device |
| 1 | Mic | Default capture device |
| 2 | Discord | Per-process loopback (Discord PID tree) |
| 3 | Game | Per-process loopback (game PID tree) |
| 4 | Rest of system | Full mix minus tracks 2 and 3 (computed in software) |

- Tracks are encoded separately as AAC (default 160 kb/s), and Opus is an option later.

**Audio integrity rule (decided, applies to the client and the server)**
- Audio layers are never changed, merged, dropped or re-encoded by any re-encode, archive or server job. Video is the only thing re-encoded.
- Every audio track is copied bit for bit (stream copy) into the new file.
- After each re-encode or archive job, the file is checked: track count, track order, codec and duration of each audio track must match the source. If any check fails, the job is rejected, the source is kept, and the owner is alerted.
- The client's Discord, mic, game and system layers stay as five separate tracks in every file the client makes, live or archived.
- Server copies keep the same five tracks, so multi-cam playback still has every layer.
- Track 4 is derived, so the sum of tracks 1 to 4 approximates track 0 within a small tolerance. The tolerance is tested.

---

## 4. Markers and timeline

### 4.0 Marker sources (decided)

1. **Game API / events** where the game offers one (League of Legends live client data, Counter-Strike 2 Game State Integration).
2. **Template matching** for icons and symbols (kill-feed icons, round markers, ace banners). Pixel-matching of cropped reference images, run on a fixed region of the screen.
3. **Manual markers** (app button or in-game hotkey).

- **No OCR in v1.** Text such as scores is not read. If needed later, it can be added as a separate pack rule type.
- Valorant has no public API, so it uses template matching (through its game pack) plus manual markers.

### 4.4 Game packs (decided)

Each game is supported by a **game pack**, a versioned folder shipped as data:

```
packs/
  valorant/
    pack.json          // id, name, version, process names, window titles, min app version
    regions.json       // screen regions as fractions of the frame, per resolution
    templates/         // PNG icons to match (kill feed, banners)
    rules.json         // what each template means, colour, threshold, cooldown
  league-of-legends/
    pack.json
    api.json           // API adapter settings (endpoint, poll rate, event mapping)
```

- Packs are updated by download from the server. A new pack goes live without an app update.
- A pack declares the minimum app version it needs. Older apps skip packs they cannot run.
- Adding a game means adding a pack folder. No code change is needed for template-only games.
- Each pack ships with at least 5 test clips and expected markers, used to check a pack before release (see `GAME_PACKS.md` section 8).
- The pack contract (file formats) is part of the design and must be versioned.

**Decided:** only the project owner makes packs. Packs use a SHA-256 checksum manifest, not signatures (see `GAME_PACKS.md`).

### 4.1 Marker model

```json
{
  "id": "m_0001",
  "time_ms": 734210,
  "source": "api | template | manual",
  "label": "Kill",
  "detail": { "game": "lol", "event": "ChampionKill" },
  "color": "#E5484D"
}
```

- Colours by source (default, user-changeable): API = blue, template = amber, manual = green.
- Manual markers can be added from the app or by a global hotkey while in game.

### 4.2 Sidecar file

Each session has a `session.json` sidecar next to its recording. It contains:
- session metadata (game, start time, end time, resolution, track layout, state: recording, complete or recovered),
- the file list (file name, start time, duration). Usually one file; more only after a resolution change,
- markers,
- highlight entries (start and end times, source markers, kept or not).

The sidecar is the only source of truth for markers. The UI reads and writes it through the controller, so concurrent writes are serialised.

### 4.3 Timeline UI behaviour

- Top: thumbnail strip with a scrub bar.
- Below: a marker list, colour-coded by source, with filters.
- Keys: left/right to step 5 s, `[` and `]` to jump marker to marker.
- Scrubbing seeks by keyframe, then decodes to exact time.

---

## 5. Compress later (archive)

### 5.1 Scheduling

The compressor runs only when **all** of these are true:
- the controller is not recording,
- CPU load < 25% and GPU load < 25% (averaged over 10 s),
- current local time is inside the user's schedule window.

It pauses immediately if a game starts, and resumes when the conditions are met again. Progress is stored per file, so pausing never loses work.

### 5.2 Process

1. Pick the oldest recording that is past the retention period and not yet archived.
2. Re-encode in the chosen codec (AV1, H.265, H.264, or H.266/VVC) at the user's quality setting, with the same track layout. All five audio tracks are copied, not re-encoded.
3. Verify the archive: duration matches within 1 s, all tracks present, a decode of the first and last 10 s succeeds.
4. Only if verification passes **and** the original is older than the retention period, delete the original. The sidecar is updated to point at the archive file.

### 5.3 Storage cap

- A total size cap is set by the user.
- When the cap is reached, the system first compresses eligible old footage, then removes archived footage that is past retention, oldest first.
- Highlights and sessions marked "keep" are never removed automatically.

---

## 6. Friend sync and multi-cam

### 6.1 Groups

- A group is created on the server and shared with an **invite code**.
- The server stores membership, group settings, and presence (which game each member is in).
- Accounts use **username and password**. Passwords are stored as salted hashes (Argon2id). Sessions use short-lived tokens with refresh.

### 6.2 Same-game detection

- Each client reports its current game (or none) to the server every 5 s.
- The server emits a "same game" event when two or more members are in the same game.
- Default behaviour: auto-share a session when the group is in the same game.

### 6.3 Sharing

- Each user picks which tracks are shared with the group (mic, game, Discord, system, and video).
- Shared tracks are streamed during the session.
- **Shared media retention:** the server keeps shared tracks for **7 days**, then deletes them.
- **Downloads:** group members can download a shared track only if the owner consents for that file.

### 6.3a Media path (decided: server-stored, not peer-to-peer)

Peer-to-peer video was dropped: friends are often mid-game, and sending a 20 GB file from their PC during play is not acceptable. The server stores and serves the multi-cam video.

**Upload**
- After a game ends, the client uploads a **low-quality multi-cam copy** (default 720p, 30 fps) in the background, when the player is in queue or idle (not in game).
- **No background encoding or upload while the player is in a game.** The live recording encoder is the only encoder active during play. The multi-cam copy is encoded after the game closes.
- **Allowed states:** the client may upload and re-encode when the player is **in queue** (matchmaking, champion select, lobby) or **idle** (no game running). It is blocked only while the player is **in game**.
- Upload is resumable, in chunks, so a dropped connection does not restart it.

**Full-quality clips on request**
- When a friend exports a clip from the timeline, or switches on multi-cam for a part of a session, the client can request the **full-quality version of just that time range**.
- Only that range is uploaded in full quality. The rest of the session stays as the low-quality multi-cam copy.
- Requests are queued and uploaded when the PC is idle, unless the friend is exporting now.

**Request system (decided: visible to the group)**
- A request is a record on the server with: session ID, **time range** (start and end), **requester**, **requested at**, **estimated size**, and **status** (pending, uploading, ready, expired).
- Every group member can see all open requests for a session, with the same details, so the group knows what is being asked for and by whom.
- The size is estimated from the bitrate and length of the time range, and shown before upload starts.
- The owner's PC sees the request in its client, and uploads the range when idle.
- A request expires after the 7-day retention, the same as the footage.
- Each request shows a progress bar while uploading, and changes to "ready" when the server has the full-quality range.

**Approval (decided):** the upload starts automatically when the player is in queue or idle. The owner must still confirm the request. If the owner says no after the upload, the server deletes the uploaded range. The request status moves to "declined" and the requester sees that.

**Storage and retention**
- The server keeps uploaded multi-cam copies and any requested full-quality ranges for **7 days**, then deletes them.
- Full-quality originals stay on the owner's PC under the normal retention rules (see section 5.2).

**Playback**
- Multi-cam views stream from the server, so every friend in the group sees the same synced copy.
- The server does not transcode on demand; the uploaded copies are used as they are.

**Infrastructure**
- The server runs on the project owner's own VPS. Written in C++.
- Media is stored on disk with a size cap, and the cap is part of the server's cost planning (see section 11, open items).

**Interpretation to confirm:** "no encoding when the client detects in game" is read as: no background or archive encoding while a game is running. Live recording still encodes, because it has to.

### 6.4 Multi-cam alignment

- Each client stamps its recording with a shared wall-clock reference, synced to the server (NTP-style, round-trip correction).
- Alignment target: within 100 ms across members.
- The multi-cam timeline has one main scrub bar. Each member's video is a panel, and switching panels keeps the same playhead time.

### 6.5 Friend mic control

- Each shared mic track is a separate channel in the local mixer.
- Volume changes apply only to local playback, and never to the recording on another member's machine.

---

## 7. UI design

### 7.0 Mockups and UI decisions

- Clickable mockups live in `docs/mockups/index.html` (main window, timeline, multi-cam, settings).
- Client brand and startup: `docs/mockups/client.html` (logo kit, logo animation, app and tray icons, splash screen and variants, first run, Library, tray and toasts, in-game badge, About). Friend screens: `docs/mockups/friend.html`. Admin: `docs/mockups/admin.html`.
- Defaults: storage cap 100 GB, originals kept 14 days, app opens to the Library window (not tray-only).

### 7.1 Style

- **Dark with a brand gradient:** deep navy-violet background, cyan-to-violet gradient for primary buttons, the selected item and progress bars, pink and gold as secondary accents. Compact controls, flat panels. Status colours: green ok, gold warning, red error and recording. Matches `client.html`, `friend.html` and `admin.html`.
- Win32/WinUI controls with a custom dark theme. Font: Segoe UI Variable.
- Light theme is out of scope for v1.

### 7.2 Main window (sketch)

```
+--------------------------------------------------------------+
| Lobby Tapes                                    [ _ ] [ X ]   |
+------------+-------------------------------------------------+
| Library    |  Session: League of Legends  12 Dec 21:14       |
|  * Today   |  +-------------------------------------------+  |
|  * Games   |  |            video preview                  |  |
|  * Archive |  +-------------------------------------------+  |
| Groups     |  [thumbnail scrub bar ----------o----------]    |
|  * Crew    |  [ Layers: 0 Mix  1 Mic  2 Discord  3 Game 4 ]  |
|            |  Markers:  [blue] 3:12 Kill  [amber] 7:40 Ace   |
|  Settings  |            [green] 9:02 Manual                  |
+------------+-------------------------------------------------+
| Recording: idle   Storage: 42 GB / 100 GB   Archive: 2 jobs  |
+--------------------------------------------------------------+
```

### 7.3 Multi-cam view (sketch)

```
+--------------------------------------------------------------+
| Multi-cam: LoL, Crew (3 members)                    [ Sync ] |
+----------------------------+---------------------------------+
|  Main: Alex (POV)          |  Sam                            |
|                            |                                 |
+----------------------------+----------------------+----------+
|  Jamie                     |  Mic mix             |          |
|                            |  Alex  [=====]       |          |
+----------------------------+  Sam   [===]         +          |
| [thumb scrub bar, synced] o|  Jamie [=======]     |          |
+--------------------------------------------------------------+
```

### 7.4 Settings

- General: start with Windows, hotkeys, theme.
- Recording: quality (match game by default), game list.
- Storage: recording folder, archive folder, size cap, retention period.
- Archive: schedule window, idle thresholds, codec (AV1, H.265, H.264, H.266/VVC), quality.
- Friends: groups, shared tracks, mic defaults.

---

## 8. Data layout on disk

```
%USERPROFILE%\Videos\LobbyTapes\
  recordings\
    2026-12-20_2114_lol\
      recording.mp4        # recording.mkv while recording, or if the remux failed
      session.json
  archive\
    2026-12-20_2114_lol.<codec>.mkv
  highlights\
    2026-12-20_2114_lol_ace_0730.mp4
  config.json
```

- Recordings are written as MKV and kept as MP4, with all five audio tracks. Archive files use MKV for more codec options (e.g. VVC).
- `config.json` stores user settings (per-game list, hotkeys, paths, caps, schedule).

---

### 8.1 Server hosting profile (decided)

- **Host:** the owner's own VPS, probably running **Windows IoT Enterprise (LTSC)**. The host OS is not final: the server must build and run on **both Windows and Linux** (portable C++, no Windows-only APIs outside a small platform layer).
- **Budget:** under **$10/month**, so the profile below is the target.
- **Specs:** 2 vCPU, 2 GB RAM, 100 GB disk.
- **Goal:** run the friend server on this profile, with no paid add-ons.

**Capacity check**

| Resource | Budget | Plan |
|---|---|---|
| Disk | 100 GB total. Windows IoT takes about 25 GB, and a 10% headroom is kept free. About 60 GB is usable for media. | Global media cap of **55 GB**. Oldest footage is removed first when the cap is reached. |
| RAM | Windows idle uses about 0.8 to 1 GB, leaving about 1 GB. | Server process target under **400 MB**. Media is read from disk in streams, never loaded whole. |
| CPU | 2 vCPU. The server never encodes or transcodes video. | Only auth, presence, metadata and file I/O. |
| Bandwidth | **100 Mbps** upload and download (confirmed by owner). Estimated 150 to 200 GB a month per group, an average of under 1 Mbps. | Full-quality range of 1 hour at 10 Mbps (about 4.5 GB) transfers in about 6 minutes at full speed. Fine for this plan. Keep a monthly traffic counter in the admin panel. |

**Target (decided): one group of 5 friends on the 100 GB disk**

| Item | Size |
|---|---|
| Windows IoT, server, SQLite, logs | about 25 GB |
| Free-space headroom (10%) | 10 GB |
| Buffer for uploads in progress | about 10 GB |
| **Media cap** | **55 GB** |
| Multi-cam copies: 5 friends × **9 GB weekly cap** | 45 GB |
| Reserve for full-quality requests | 10 GB (about 2 hours at 10 Mbps) |

- **Multi-cam copy format:** 720p, 30 fps, H.264 at about 2.5 Mbps, plus the shared audio tracks copied bit for bit (AAC, 160 kb/s each). With all five tracks shared that is about 3.3 Mbps, or **about 1.5 GB per hour** of play.
- **What 9 GB buys:** about **6 hours of play per friend per week** with every track shared, or about 7 hours if only mic and game audio are shared.
- The weekly cap and the 7-day retention line up, so the cap is also the most a friend can have on the server at once. 5 × 9 GB can never pass the 45 GB share.
- The admin can move cap between friends (for example 11 GB for the owner, 8.5 GB for the others), but the panel refuses a total above 45 GB.
- Full-quality uploads use the 10 GB reserve, oldest removed first, and are not counted against the weekly cap.
- **If 6 hours a week is too little:** drop the copy to 2 Mbps (about 7 hours, 8 with fewer tracks) or 540p. Lowering audio quality is not an option: the audio integrity rule forbids it.

**Design rules for this profile**
- Use **SQLite** for accounts, groups and requests. Do not run SQL Server Express, which needs more memory than this box can spare.
- Run the server as a **Windows service** with automatic restart after a crash.
- Use **HTTPS** with a Let's Encrypt certificate. Store the certificate on disk, not in code.
- Cap concurrent connections (for example 50), and reject new uploads when the disk is nearly full.
- Keep Windows Update reboots out of the group's play hours. Schedule them at night.
- Alert the owner when disk free space drops below 10 GB.

**Confirmed by owner:** bandwidth is 100 Mbps up and down, and the Windows IoT Enterprise licence is already owned. No licence cost is in the plan.

### 8.2 Admin panel (requested, not yet designed)

A small program that connects to the server and lets the owner:
- see usage: disk used against the 55 GB cap, per group and per friend, monthly traffic, active uploads and requests;
- change settings: retention, media cap, per-friend weekly upload cap, copy quality, and quiet hours;
- approve or remove requests and footage;
- trigger or schedule **re-encoding** of stored copies into lower settings or better codecs, during quiet hours.

**Conflict to resolve:** section 8.1 and the encoding rules say the server never encodes. Server-side re-encoding is now requested for quiet hours. The VPS has **2 CPU cores and no GPU**, so software encoding will be slow. Quiet-hours re-encoding may only be able to handle a few hours of footage a night. This needs a test on the VPS before it is promised.

**Decided:**
- **Panel form:** a desktop app on the owner's PC. It connects to the VPS over HTTPS with an admin login.
- **Quiet hours:** set in the panel. Default window is 01:00 to 07:00.
- **Server re-encoding:** only the server's stored multi-cam copies, never friends' originals or requested full-quality clips.
- **CPU encoding:** test on the VPS first, then set the limits from the measured speed. Re-encoding runs only in quiet hours, one job at a time, and pauses if a friend starts an upload.
- **Re-encode targets (video only):** codec (H.264, **H.265/HEVC**, AV1, **H.266/VVC**), resolution, frame rate, bitrate or quality target (CRF/CQ), and encoder (software or hardware, if the VPS has one). All are set in the panel. VVC and AV1 are very slow on the VPS CPU and are enabled only if the speed test passes.
- **Audio is never re-encoded on the server.** See the audio rule below.
- **Speed caps:** separate upload and download caps on the server, set in the panel. They must stay at or below the 100 Mbps link. The default is 100 Mbps each way, so caps are only needed to keep the link free for other use. Caps apply to the whole server, and can also be set per friend.

### 8.3 Security model (decided: certificates, not passwords alone)

Passwords alone are not enough for an admin panel on the open internet. Every connection needs a certificate as well (mutual TLS).

**Setup on server install**
1. The server creates its own **certificate authority (CA)**, stored in a protected folder on the VPS. Only the server can sign device certificates.
2. The **admin certificate** is issued to the owner's PC. It is stored in the Windows certificate store, protected by the Windows login. The admin panel does not connect without it.
3. The admin creates each user in the panel. Each user gets a **device certificate** that names their username. The server checks the certificate on every connection, so one friend cannot act as another.
4. A friend's certificate works on one PC. The admin can revoke it at any time, and the revoked certificate is refused straight away.

**Admin pairing (decided)**
1. On install, the server generates the **admin key file**. The owner copies it to their PC and imports it into the Windows certificate store.
2. The first connection from the admin panel is held as **pending**. The server refuses everything else until pairing is complete.
3. The owner remotes into the Windows VPS and clicks **Accept** on the pending admin. The server pins that admin key.
4. Only the pinned admin key can approve friends or change server settings.

**Rules for pairing**
- Remote desktop to the VPS is limited to a VPN or an allow-listed address, with network-level authentication on and a strong password.
- The admin key file is treated like a password, and is never shared or copied to other machines.
- Re-pairing (new admin key) is done only from the VPS console, and invalidates the old key.
- The admin can revoke the admin key from the VPS console if the PC is lost.

**Rules**
- Both the admin panel and the friend API require a valid certificate. A password is needed as well for user accounts.
- Connections without a certificate are refused and logged.
- After 5 failed attempts, the source is locked out for 15 minutes.
- **No home-IP lock** (most home connections have no static IP). The admin panel uses certificate only.
- **Friend certificates** are stored in the **Windows certificate store**, protected by the friend's Windows login.
- **Second factor (decided):** the admin panel needs the admin certificate **and** a 6-digit one-time code from an authenticator app (TOTP, RFC 6238). The TOTP secret is created at admin pairing, shown once as a QR code, and stored on the server encrypted at rest. One-time recovery codes are given at pairing; resetting TOTP is done from the VPS console only.
- Certificate lifetime: **2 years** for the admin, **1 year** for friends. Renewal is done from the panel.
- Lost or stolen devices are revoked from the panel.

**Mockup:** `docs/mockups/admin.html` (Security tab, and Users &amp; groups for issuing certificates).

## 9. Error handling

- **Capture fails** (game blocks capture): show a notice, keep recording audio, and log the reason.
- **Encoder fails:** fall back to software encoding, continue in a new part file, and mark the session with the switch.
- **Disk full:** pause recording with a warning, never silently drop data.
- **Network drop (sync):** local recording continues. The client queues sync metadata and resends it on reconnect.
- **Archive verification fails:** keep the original and mark the archive as failed.

---

## 10. Testing approach

- **Linux here:** cross-compile with MinGW-w64 and run unit tests under Wine. Covers the state machine, marker model, sidecar read and write, schedule logic, storage cap maths, and sync message format.
- **Windows PC:** capture, encoder, WASAPI per-process loopback, template matching, and game-API adapters. Each game adapter needs a recorded test fixture.
- **Measured budgets:** idle CPU, recording CPU and RAM, and frame drops per minute, logged to a benchmark file.

---

## 11. Decisions and open questions

### Decided
- **Auth:** username and password.
- **Media path:** server-stored. Low-quality multi-cam copy uploaded after each game; full-quality clips uploaded only on request, for the requested time range.
- **Server:** own VPS, written in C++, storing minimum user data (username, password hash, group membership).
- **No background encoding or upload while the player is in a game. Allowed in queue or idle.**
- **Shared media:** kept 7 days; downloads only with owner consent.
- **Marker detection:** template matching for icons, plus game APIs where available. No OCR in v1.
- **Game support:** game packs, updated separately from the app.
- **Test GPU:** NVIDIA (NVENC) first.
- **Recording file:** one MKV per session, flushed about every 2 s, remuxed to MP4 at session end (section 3.1). No 60 s segments.
- **Server platform:** probably Windows, kept open; the server builds for Windows and Linux.
- **Server budget:** under $10/month. Sized for **one group of 5** on 100 GB: 9 GB weekly upload cap per friend, 10 GB full-quality reserve (section 8.1).
- **Admin second factor:** TOTP one-time code (section 8.3).
- **Pack release bar:** at least 5 test clips per game, 95% of expected markers found, at most 1 false marker per clip.
- **Discord:** desktop app only (see `GAME_PACKS.md`).
- **Multi-game overlap:** the focused game is recorded (see `GAME_PACKS.md`).

### Open
0. **Full-quality bandwidth:** the disk plan is decided (one group of 5, 9 GB weekly cap each, section 8.1). Speed limits for full-quality requests still need setting.

**Decided (server account and storage):**
- **Password recovery:** the group owner (admin) resets a member's password. No email is stored.
- **Upload cap:** the group admin sets a weekly upload cap per friend. Before a friend reaches it, the client warns them and lets them choose to free space. If they do nothing, the oldest uploaded footage is deleted automatically.
- **Leaving a group:** a friend's uploaded footage is kept until the normal 7-day retention ends.

1. **Pack authoring:** packs are published by you only (decided). Signing was declined; checksums only.
2. **Server host OS:** Windows or Linux for the live server (both must work; see 8.1).
