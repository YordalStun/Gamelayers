# Lobby Tapes: Feature TODO

Lobby Tapes is a lightweight automatic game recorder for Windows. It detects games, records them, marks the big moments, compresses old footage, keeps audio per source, and lets friends sync recordings into multi-cam sessions. A small server on the owner's VPS handles friend groups and video, and an admin panel manages it.

Each feature is written so an AI or developer can build it without asking more questions. Items marked **Decided** are settled. Items marked **Open** still need an answer.

Related docs: `DESIGN.md` (architecture and decisions), `GAME_PACKS.md` (game pack spec), `BUILD_PLAN.md` (milestones), `docs/mockups/` (UI mockups, also published as artifacts).

---

## Tech stack (decided)

- **Client language:** C++20. **UI:** Win32 / WinUI. Windows 10 and 11, 64-bit.
- **Server language:** C++, with SQLite for accounts, groups and requests.
- **Server host:** owner's own VPS, **Windows IoT Enterprise (LTSC)**, 2 vCPU, 2 GB RAM, 100 GB disk. Licence already owned. Link is 100 Mbps up and down.
- **Capture:** Windows Graphics Capture on the **game window only**, never the whole monitor.
- **Encoding:** NVIDIA NVENC first (test PC: Windows 11, RTX). Software fallback.
- **Build and test from Linux:** cross-compile with MinGW-w64 and run unit tests under Wine. Capture, encoder, audio and GPU work is tested on the Windows PC.

---

## 1. Core recording

### 1.1 Automatic game detection
- Detect when a game starts and stops (process and window based).
- Start recording automatically; stop when the game exits.
- The user can add or remove games and ignore processes.
- If two supported games run at once, record the **focused** game.
- **Acceptance:** launching a listed game starts a recording within a few seconds, and closing it finalises the file.

### 1.2 Recording pipeline
- Capture the game window with WGC. Works for windowed, borderless and fullscreen.
- Hardware-encode with NVENC. Live codec: **H.264** by default. **HEVC (H.265)** and **AV1** (RTX 40-series and newer only) under Advanced.
- Save each session as **one MP4 file**, written in pieces of about a second so a crash loses only the last few seconds.
- When the game closes, the file is finished on the spot: ready to watch in about a second, nothing converted or copied. The full mix is made while recording; pictures follow in the background.
- A new file is started only if the game changes resolution mid-session.
- **Acceptance:** a 1-hour session is ready to watch within 2 seconds, and survives an app crash with at most the last 5 seconds lost; the next start repairs it.

### 1.3 Audio layers (five tracks per file)

| Track | Layer | Source |
|---|---|---|
| 0 | Full mix | Game, Discord and mic (tracks 1 to 3, added up while recording) |
| 1 | Mic | Default capture device |
| 2 | Discord | Discord desktop app audio only (per-process loopback) |
| 3 | Game | Game process audio only |
| 4 | Rest of system | Everything but the game. Discord is in it too: Windows can leave out only one app |
| 5 | Everything but your mic | What the speakers played |

- Each layer is its own audio track in the saved file.
- **Audio integrity rule (decided):** audio is never changed, merged, dropped or re-encoded by any client, archive or server job. Video is the only thing re-encoded. Audio is copied bit for bit.
- Any re-encode or archive job checks track count, order, codec and duration of each audio track against the source. If a check fails, the job is rejected, the source is kept, and the owner is alerted.
- **Acceptance:** playing a game with Discord open gives separate tracks for mix, mic, Discord, game and the rest. The same five tracks survive archiving and server copies.

---

## 2. Big moments and timeline

### 2.1 Marker sources (decided)
Each marker has a source, and the timeline shows each source in its own colour:
1. **Game API / events** where the game has one: League of Legends (live client data), Counter-Strike 2 (Game State Integration).
2. **Template matching** for icons and symbols, such as kill-feed icons and round banners. Matched against reference images in the game pack.
3. **Manual markers:** from the app, or a hotkey in-game (default Ctrl+Alt+M).

- **No OCR in v1.** Text such as scores is not read.
- Valorant has no public API, so it uses template matching plus manual markers.
- Colours are set per source and can be changed.
- Markers are stored in `session.json` next to the recording, so they can be edited later.
- **Acceptance:** a game with an API and a game without one both produce markers, and each shows its source colour on the timeline.

### 2.2 Timeline scrubbing
- One timeline per recording, with all markers.
- Click or drag to scrub. Jump marker to marker with keys.
- Filter by marker source.
- Default view: marker list plus a scrub bar with thumbnails.
- **Acceptance:** jumping to any marker lands within one second of its timestamp.

### 2.3 Highlight keeper
- Keeps the segments around important markers (default 30 s before to 10 s after) as highlight clips.
- The user can keep or delete footage without losing the original.
- **Acceptance:** highlights are created automatically at session end, and deleting the source does not delete a kept highlight.

---

## 3. Compress later (archive)

### 3.1 When it runs (decided)
- Runs only when **both** are true: the PC is idle (or in queue, not in game), and the user's schedule window is active.
- Pauses immediately when a game starts.
- Default schedule window: 01:00 to 07:00. Idle limits: CPU and GPU under 25%.
- **Acceptance:** compression stops within 5 seconds of a game starting.

### 3.2 Archive codecs (decided)
The user picks the archive codec and quality in settings:
- **AV1** (default, strong compression, fast on RTX 40-series and newer).
- **H.265 / HEVC** (good compression, wide hardware support).
- **H.264** (fastest, largest files).
- **H.266 / VVC** (maximum compression, very slow, software only). Shown with a warning in settings.
- **Graphics card first, processor second.** NVIDIA cards do AV1 (RTX 40 and newer), H.265 and H.264. Every other PC makes AV1 on the processor, and H.266 always runs there.
- **A match is never swapped for one this PC can't play.** The app plays videos with Windows' own decoders. AV1 needs Microsoft's free AV1 Video Extension on some PCs, and most can't show H.266 at all. The archiver checks each result and keeps the original if it won't play.
- [ ] Give the app's player its own AV1 and H.266 decoding, so neither depends on Windows.
- [ ] Making clips and thumbnails from an AV1 match needs an AV1 decoder in our video library too.
- [ ] AV1 on AMD and Intel graphics cards.
- Each codec has a quality setting (CRF or CQ).
- Originals are deleted only after the archive is verified **and** the retention period has passed.
- **Acceptance:** each codec produces a playable archive, keeps all five audio tracks, and the original is kept until verification passes.

### 3.3 Storage and retention (decided)
- Total storage cap: default **100 GB**, set by the user. When full, the oldest footage is compressed or removed first.
- **Two folders (decided):** new matches land in the main recordings folder. Older ones are shrunk and move to the archive folder, which can be on another drive. Each has its own space limit.
- [x] The archive folder (`client/src/matches.*`, `client/src/archive.cpp`). Matches move there once they're old enough and shrunk. When the main folder is full, its oldest matches move there early instead of being removed; only when the archive is full too does the oldest one go.
- A match moving to another drive is copied and checked first, and only then does the original go. A power cut, a full drive or an open video leaves it whole where it was.
- The Library, clips and sharing with the crew look in both folders. If the archive's drive isn't there, matches wait instead of being removed, unless the main drive is nearly full.
- Originals are kept **14 days** by default (user-configurable).
- Highlights and sessions marked "keep" are never removed automatically.

### 3.4 Making clips (user, 24 December 2026; draft approved)
**Built: your own recording.**
- [x] **Set in** and **Set out** take the moment the video is at (also the I and O keys). The ends can be dragged too, and Undo puts things back. Setting the start after the end keeps the length and moves the clip.
- [x] Ten seconds back and forward. The playhead can be dragged along the timeline, also when just watching, and the picture follows.
- [x] **Full screen** (F): after 2.4 seconds without a touch everything goes away and only the video is left, also when it's paused.
- [x] **Sound mixer:** a slider for each sound, heard at once. No slider for the full mix: that's what you get with all of them up. Rest of system starts at zero, with a warning when Discord would play twice.
- [x] **Preview clip** plays exactly what will be saved.
- [x] **Save clip** window: name, **For Discord** (fits the free limit, 20 MB), Original / High / Medium / Small, MP4 / MP4 with AV1 / MKV with every sound on its own track, and the folder. The last choices are remembered.
- [x] A super wide screen fills the 16:9 clip; which piece of it can be dragged, or the whole screen is shown.
- How long still looks good in 20 MB: about 2 minutes. Longer clips get a smaller picture.
- Checked by the self-test: it makes a clip in the real window, with clicks and keys, and listens to the result.

**Built: clips with the crew.**
- [x] In multicam, click a view (or press 1 to 9) and the clip cuts to it. An outline in that friend's colour shows which one is on, in the list and round the big video. All the same size works too, and so does full screen.
- [x] The small timeline shows who's on when. Cuts can be dragged, a part can be given to someone else or taken out, and Undo puts it back. Preview plays it with the cuts.
- [x] Every part between two cuts has its own sound mix. A new part always starts with everything at 100%. A row under the timeline shows the sound of whoever is on.
- [x] Friends' copies carry every sound separately, so the sliders work for them too. Copies made before this have one slider: Everything.
- [x] Every view fills the 16:9 picture, also super wide ones and games that changed their size half-way. Drag which piece of the screen you see, or show everything.
- [x] **Get Ana and Big Bo in full quality first** in the Save clip window: asks them for just those seconds. The clip waits next to the recording (also when the app is closed) and is made by itself once everything is here. If someone says no, their part uses the small copy. Originals the server has from LAN Mode are fetched without asking.
- Checked by the self-test with a made-up friend: cutting, sound for each part, the preview, saving, and a clip that waits. Not tried yet with two real PCs.

---

## 4. Friend groups, sync and multi-cam

### 4.1 Groups and accounts (decided)
- Friends join a group with an **invite code**.
- Accounts use **username and password**. Passwords are stored as salted hashes (Argon2id).
- **Password reset** is done by the group owner. No email is stored.
- Each friend also has a **device certificate** that names their username. Sign-in needs both the password and the certificate.
- **Acceptance:** two users with the same invite code appear in the same group, and a user cannot sign in as another user with a copied certificate.

### 4.2 Game presence
- The app tells the server which game each member is in (about every 5 s).
- When two or more members are in the same game, the group sees a "multi-cam available" notice.
- Default: sessions auto-share when the group is in the same game.

### 4.3 Video storage and upload (decided)
- Video is **server-stored**, not peer-to-peer. Friends are often mid-game, and a 20 GB file from a friend's PC during play is not acceptable.
- After a game ends, the client uploads a **720p, 30 fps multi-cam copy** in the background, in resumable chunks.
- **Uploads and re-encoding run only when the player is in queue or idle. Never while in game.**
- The live recording encoder is the only encoder active during play.
- Server keeps multi-cam copies and requested ranges for **7 days**.
- **Acceptance:** a game ends, the copy uploads, and uploads pause if a game starts mid-upload.

### 4.4 Full-quality requests (decided)
- A friend can request full quality for a time range, for example when exporting a clip or using multi-cam on part of a session.
- Each request shows its **time range, requester, requested time, estimated size and status** to the whole group.
- The upload **starts automatically**. The owner then **confirms** the request.
- If the owner declines after the upload, the server deletes the range and the requester sees "declined".
- **Acceptance:** a request appears for the whole group, the owner confirms or declines, and a declined range is gone from the server.

### 4.5 Multi-cam timeline
- All members' copies for the same session are aligned to the group clock.
- Switch the main view at any time. All views stay in sync, including while scrubbing.
- Views stream from the server.
- **Acceptance:** synced views stay within 100 ms while scrubbing and switching.
- **Built (December 2026):** the space next to the video is the **crew panel** (it was a second list of your own moments).
  - Who from the crew was in the same match, with their score, and who was playing something else meanwhile.
  - **Start multicam:** one big view and everyone else's next to it, or all the same size. It starts with the small 720p copies. Clicking a view makes it the big one, and the one you hear.
  - **Full quality** per friend: the minute you're at or the whole match. From LAN Mode the original is on the server already, so nobody has to be asked.
  - **Their kills**, in their own colour, in the panel and under the timeline. Clicking one shows it from their side.
  - Lined up on the game's own clock (League) or on a moment both saw (CS2), not on the PCs' clocks.
  - The videos are downloaded first, then played. Not streamed.

### 4.6 Friend mic control
- Each friend's mic can be turned up or down.
- **Local playback only.** Recordings are never changed.
- Only available for mics the friend has shared with the group.

### 4.7 Sharing and privacy
- Each user chooses which tracks (mic, game, Discord, system) are shared with the group.
- Shared tracks are only visible to group members.
- Downloads need the owner's consent.
- Group admin sets a **weekly upload cap per friend**. The client warns before the cap is reached. If the friend ignores the warning, the oldest uploaded footage is deleted.
- Leaving a group keeps that friend's footage until the 7-day retention ends.

### 4.x One person, more than one PC (asked 26 Dec 2026, not started)

An account can already have several PCs (**Crew › You › Add another PC**), but the server keeps one status per person, so two PCs that are both on overwrite each other every 30 seconds. Do the first two first.

- [ ] **A status for each PC, shown as one person.** `presence` gets a row per device instead of per user. The most active PC wins: in game, then in queue, then idle. Offline only when every PC is off.
- [ ] **"Are you new, or is this another PC of yours?"** when joining with the crew invite. Another PC: sign in with the existing user name and password, then approve it on a PC that is already in. No second user is made. Decide what happens when the first PC is gone (today: `gl_server --new-device NAME`).
- [ ] **Clip requests go to the PC that has the recording.** If that PC is off, the crew sees "waiting for their other PC". Check first what happens today when a request reaches a PC without the recording.
- [ ] **A list of your PCs** with names you choose ("Gaming PC", "Laptop"), last seen, and Remove.
- [ ] **Merge two users who are the same person** (owner only), keeping matches, clips and requests.
- **Acceptance:** two PCs on one account, one in a game and one idle: the crew sees one person, in game, without flicker. Closing either app never shows them offline while the other is on.

### 4.8 LAN Mode (built, December 2026)
For a LAN party: the owner switches it on for a day under Crew > Admin > LAN Mode. How it works: `docs/SERVER.md`.
- PCs find the crew's server on the network by themselves and send the **original** recording straight after each match, also while the next one is being played. Only the games, no desktop.
- Everything recorded in LAN Mode ignores the space limits and the 7 days, and has a small **LAN** tag. The owner deletes by hand, several at a time.
- When a PC sees the server on the network, the app opens its Crew screen and says "You are now in LAN Mode": once for each party. Never over a game, a video or a clip in the making; then right after it. The card stays on the Crew page as long as LAN Mode is on, and says how much is still on the way.
- The owner's page shows for every PC whether it's connected over LAN, by cable or Wi-Fi and how fast (each PC times 8 MB when it's found), and what's wrong if it isn't.
- [ ] Try it with a real server and two PCs before the party.

---

## 5. Server and Admin pages

### 5.1 Server (decided)
- Runs on the VPS as a Windows service, restarts after a crash.
- Stores minimal user data: username, password hash, group membership, requests, and certificate records.
- Never encodes video in normal operation. Server re-encoding is only for quiet hours (see 5.4).
- HTTPS with a Let's Encrypt certificate.
- **Targets:** server process under 400 MB RAM. Media is streamed from disk, never loaded whole.
- Media cap: **55 GB**. Oldest footage is removed first when it is reached.
- Connection cap: about 50 at once.
- Alerts when free disk drops below 10 GB.

### 5.2 Certificates and security (built)
- On its first start the server makes its own **certificate authority (CA)**. Only the server signs the keys PCs use.
- Every connection to the friend API and the Admin pages needs a PC's certificate **and** that person's sign-in. PCs without one only reach the small join door (look up a code, join, sign in on a new PC).
- After 5 failed attempts (codes or passwords), the source is locked out for 15 minutes.
- A PC's certificate lasts **1 year**, in the **Windows certificate store**, protected by the Windows login. Passwords on the PC are encrypted by Windows.
- Lost or stolen PCs are blocked in Admin › People.
- No home-IP lock (most home connections have no static IP).
- [ ] Renew a PC's certificate by itself before the year is over. Until then the owner sends that friend a new PC line.

### 5.3 Becoming the owner (built, replaces the admin key file and one-time codes)
1. The first start of `gl_server` shows **one line**. It holds the address, a code that works once, and a fingerprint of the server.
2. The owner pastes it into the app (Crew › Self-hosted) and picks a name, user name, password and crew name.
3. That account is the owner. Only it sees Crew › Admin, and the server checks that on every call.
- The line is shown on a screen only, never written to a log. `--setup-code` shows a new one while there's no owner yet.
- Lost the owner's PC: `--new-device NAME` on the server's console.

### 5.4 Admin pages, inside the app (built)
- **Overview:** space, memory, processor, traffic, who's online, what's being sent, warnings.
- **People:** names, weekly space, new PC lines, one-time passwords, blocking a PC, removing someone, the crew's name and invite.
- **Storage:** space for shared videos, full-quality reserve, days to keep, space per friend, deleting a video.
- **Encoding:** off until switched on. Quiet hours (default 01:00 to 07:00, the owner's clock), format, height, frame rate, quality, speed test. Only copies of whole games, one at a time, paused while someone plays or sends.
- **Speed & address:** the public address, and speed limits for the server and per friend.
- **Log:** who changed what.

### 5.5 Server re-encode speed (open)
- The speed test is in Admin › Encoding (and `--test-encoder`). It marks formats that are too slow on that machine.
- [ ] Run it on the VPS (2 cores, no GPU). H.264 is the default. H.266 isn't offered on the server: far too slow, and most PCs can't play it.

### 5.6 Connecting: self-hosted and cloud
- [x] **Self-hosted:** one line to paste, for the owner, friends and new PCs. Setup files (`.gl-cert`) still work.
- [ ] **Cloud:** later. The Connect screen shows it as coming later and it does nothing yet.
- [ ] The hut look for joining: `docs/CREW_JOIN.md`.

---

## 6. Client settings and general app

### 6.1 Recording settings (decided)
- **Simple view:** quality templates **Minion, Scuttle, Dragon (default), Baron, Elder Dragon**, from lowest to highest. Each sets resolution, frame rate and bitrate.
- **Audio devices on the simple view:** default microphone (with a level meter), output device, Discord track on or off.
- **Advanced (dropdown):** resolution, frame rate, bitrate, segment length, live codec (H.264, H.265, AV1), encoder, archive codec (AV1, H.265, H.264, H.266), archive timing, idle limits, retention, hotkeys.
- Unsupported options (for example AV1 on older cards) are shown greyed out with the reason.
- Recording folder with a Browse button.
- Mockups: `docs/mockups/settings-simple.html` and the interactive settings artifact.

### 6.2 Hotkeys and general
- Start or stop recording, manual marker, open timeline.
- Start with Windows (optional). App opens to the Library window, then a short splash of about 1 second.
- Low-resource mode: lower frame rate or resolution when the PC is busy.
- Minimal dark UI theme. Light theme later. Now part of 6.3 Themes.
- **Name: Lobby Tapes** (was Game Layers up to build 104). An installed Game Layers is replaced by the installer, and the app takes over its settings, recordings folder, start with Windows and Counter-Strike file. Kept under the old short names on purpose, because existing servers and setup files use them: `.gl-cert`, `gamelayers-setup`, `gamelayers.db`. "Crew Clips" keeps its name.
- Logo: **a worn cassette** (6.x). Until December 2026: A4, a play button built from layers, `docs/mockups/brand.html`.

### 6.x Lobby Tapes look (in progress, `docs/brand/lobby-tapes/`)

- [x] The logo is the Mixtape tape (26 Dec 2026). It replaces the play button (A4).
- [ ] New opening of the first setup: a real-size tape is dropped on the forest floor, handheld camera, slow move in, pan up, straight on into the walk.
  - [x] The still, the draft and the whole shot in full HD.
  - [ ] The 4K render on the gaming PC (`docs/brand/lobby-tapes/drop/pc`).
  - [ ] In the app: take the small "LOBBY TAPES" line off the Welcome screen (`client/src/ui/setup.cpp`). The tape above it says it already.
  - [ ] In the app: `intro` ends on the tape, `logo` becomes the 4 second loop with drifting light and leaves, `leg1` starts with the pan up.
- [x] The new logo everywhere in the app, and the new splash (approved 26 Dec 2026, `client/src/ui/mark.h`). The app's splash is cut from the film (`client/res/splash.mp4`), the small setup draws its tape.
- [ ] Trial: the tape gives off light when it lands (`docs/brand/lobby-tapes/drop/glow.py`). A layer on top of the film, so it can be left out.
- [ ] Pick a sound style for the animations and the render screen: real tape deck, soft glow or warm keys.

### 6.2b Setup and updates
- [x] Small setup that shows the splash while it gets the newest release and installs it. Updates show the same splash.
- [x] The app updates itself from GitHub releases, never during a game. How to make a release: `docs/RELEASES.md`.
- [x] Updates of any size: gigabytes of videos carry on after a dropped line, a restart or a newer version, videos that didn't change aren't downloaded or read again, and a full drive gets its room back.
- [ ] The small setup gets the forest splash together with the themes.
- [ ] The videos in a release of their own, listed in `installer/media.json`, once they're rendered.
- [ ] Code signing, so Windows doesn't warn.
- [x] The crew server updates itself, and the owner can push it from Admin, Overview (`docs/SERVER.md`, Updating).
- [ ] Our own signature on releases, with a key that isn't on GitHub.

### 6.3 Themes (to build)
**The Forest theme pack design is approved** (22 Dec 2026): page transitions, splash, in-game badge, Quadra kill, Pentakill, Ace, and the sounds. The first part is in the app: the picker, moving backgrounds, colours, and changing theme through the light. How it works: `docs/THEMES.md`.

- [x] New page in Settings (it's called **Look**). The theme picker and the **animations on/off** switch both live there.
- [ ] Three themes to start with:
  - **Forest**, the default.
  - **Deep Sea** (6.4).
  - **Low performance mode**: the look the app has today, with today's splash and badge. No moving backgrounds, page changes or theme sounds, so it is the lightest on the PC.
- [x] **Theme picker right after the first setup (approved 24 Dec 2026).** Somebody who already had the app gets it once. Draft: https://claude.ai/artifact/1zdu6ZRYnsogvz12aCaA3M (private to the owner).
  - Forest is selected from the start. A PC that did badly in the test starts on low performance; it can still be changed.
  - Changing theme is worked out live from the two pictures: the light in the old one swells into beams, and the new one comes in through them, bright parts first. About 2 seconds. Nothing is rendered for it, so it works with every pack, also ones the app has never seen.
- [x] **Theme packs come from a folder in our GitHub project, like the game packs** (user, 24 Dec 2026): a new theme shows up in the app without an app update.
  - `themes/<name>/theme.json` holds the small things: name, colours, a preview picture, and the list of its videos and sounds with size and fingerprint.
  - The backgrounds are small enough to sit in the folder itself (a few MB each). Bigger things, like the page changes, go in a release per theme version, like the 4K film.
  - The app reads the list, shows every theme with its picture and size, and downloads one only when it's picked. Forest comes with the first setup, low performance is built in.
- [ ] Each theme sets the page backgrounds (done), the page transitions, the splash and the in-game badge.
- [x] **The new clip screens get a Forest and a Deep Sea version too** (user, 24 Dec 2026): the clip editor, the sound mixer, the crew timeline, full screen and the Save clip window. Build them so colours, panels and pictures come from the theme. Drafts of the themed looks first.
- [x] The same goes for screens made after the theme drafts: the crew panel, multicam and the LAN Mode page.
- [x] **Every theme brings its own ways between the pages** (user, 24 Dec 2026): they're files in the theme's folder, so they can be changed or added without an app update (`docs/THEMES.md`). Forest has 17, Deep Sea 18. Seen working and smooth on the user's PC (25 Dec 2026, build 217).
- [x] Forest transitions between all main pages, each one different. Drafts and list: `docs/mockups/forest/SCREENS.md`.
- [ ] Settings pages all stay at the same spot in the forest: no camera move between them.
- [ ] Forest splash. The current splash stays for low performance mode and any theme without its own.
- [ ] Forest in-game badge: same size, place and timing as the current one, with a vine, moss and ferns growing around it.
- [ ] Big moments get their own badge animation: your own **Quadra kill** and **Pentakill** (League) and **Ace** (League and Counter-Strike 2).
  - Style: gamer, not cute, but kept simple. The normal dark badge, same small shape, size and place.
  - Five small claw marks on the right count up the kills, the word lands on the fifth, and embers glow low along the bottom.
  - Pentakill: green. Ace: orange. About 3.7 seconds.
  - Quadra kill: one step below. Four claw marks, cold blue, softer hit, lower embers.
  - If a quadra turns into a pentakill while its badge is still up, the pentakill takes over straight away.
  - Turned down: flowers (too cute), a big banner (too big), thorns and full fire (too much).
  - No fast full-screen flashing: the bright part stays under a quarter of the screen.
  - A League ace is not always five kills by one player, so its small text must not say "5 kills".
  - The badge window needs a small see-through margin for the plants, and must still let clicks through to the game.
  - One badge at a time: when kills arrive together with a big moment, show only the big one.
  - Each theme can bring its own version. Animations off: the plain badge.
- [x] Forest ambience: each screen has its own quiet sound loop, and each transition has a matching sound. Drafts: `docs/mockups/forest/`.
  - Library: birds and breeze. Game: small stream. Match: owl and crickets. Crew: the soft campfire of the first setup, without crackle. Settings: soft wind.
  - Sound plays only while the app window is the one in use. It fades out as soon as you click away, minimise or switch window, and fades back in when you return.
  - **Never any ambience while a game is running**, even if the app window is in front.
  - **While a video plays, every other sound from the app is muted**: ambience, page-change sounds and the marker chime. This covers any video in the app (match, highlight or clip editor) and every theme.
    - Other sounds fade out as the video starts, and fade back in when it is paused, ends or is closed.
    - Only one video plays at a time. Other programs, such as music or voice chat, are left alone.
  - **Start screen sound (picked):** the clean and modern one. Its three hits land on the moments the logo pieces lock. File: `docs/mockups/setup/start4k/sound/logo-clean-modern.flac`.
  - **Button sounds (picked):** one soft tap for every button, always the same, and a quieter tick when pointing at one. No button gets a bigger or different sound. Files: `button-click.wav` and `button-point.wav` in the same folder. They follow the same rules as all other app sound.
  - Sound on/off and the volume are in Settings, Look, next to the theme. Sound is separate from the animations switch.
  - To decide: the marker chime is an existing setting that plays in game. Keep it as an option, or remove it.
- [ ] Animations off: pages change instantly on a still background.
- [ ] Resizing the window (planned): keep it resizable, minimum 900 x 620.
  - The forest is widescreen and crops to fill any window shape, never stretches.
  - Pages lay themselves out as they do now. Leaf, trunk and fire positions are worked out from the window size.
  - Page changes keep playing if the window is resized halfway through. Tested on the Deep Sea drafts at 900 x 620, 900 x 890, 1440 x 780 and 1920 x 1080 (`docs/mockups/deepsea/resize`). Forest still needs the same test once its widescreen pictures are rendered.
  - Test at the minimum size, 1080p, ultrawide, a tall narrow window, and 125% and 150% Windows scaling.
- [ ] Full-quality forest renders. Drafts are approved; start only when told to.

### 6.4 Second theme pack: Deep Sea (go-ahead given, full-quality render running)
- Each page sits deeper underwater, and moving between pages means diving or rising.
- Library: sunlit shallows. Game: a coral reef. Match: a dark, quiet shipwreck. Crew: friends around black smoker vents. Settings: a kelp forest.
- It must look real, not like a cartoon: real species, real light through the water.
- Ten page changes, each one different, as in Forest: bubbles, a fish shoal, the light going, one long fall, a huge jellyfish, a silt cloud, vent smoke, sunbeams, one giant bubble and a manta ray.
- Sound: soft, deep water, a different loop per page. No crackle and no hiss. Same sound rules as Forest: only when the window is in use, never in a game.
- Badges: the same small dark badge. Coral and a small fish on the normal one. Shark teeth count the kills for Quadra, Pentakill and Ace.
- The app's purple-black panels become deep navy in this theme.
- Drafts, scripts and sources: `docs/mockups/deepsea/README.md`.
- Approval page: https://claude.ai/artifact/KMJjtSWiXknN9KmKjSHz53 (private to the owner).
- [ ] Full-quality render: go-ahead given on 22 December 2026. Backgrounds and moving water first, then the final videos.
- [ ] Forest and Deep Sea final videos go on their approval pages.

### 6.4b Third theme pack: Cabin (wanted, after the first release)
- Asked for on 24 December 2026, after seeing the cabin in the theme picker draft.
- The cosy hut from the first setup: log walls, a stone fireplace, lanterns, candles and the forest outside the window. The 4K walk already shows it from the door to the fire.
- Realistic, like the other two. The fire keeps its agreed sound: a soft low roar with a few soft pops, no crackle and no hiss.
- [ ] Drafts first, for approval: every main page, each page change different, splash, in-game badge with the big moments, sounds, and the clip screens.
- [ ] Then the full-quality render, and a theme pack like Forest and Deep Sea.

### 6.5 First setup (built, with the final 4K film)
The three old welcome pages are gone. The new setup is in the app: `client/src/ui/setup.*`, drawn over a film of one walk through the forest. The film is separate from the app (see `docs/RELEASES.md`), so better pictures can come later without a new app. Without the film, or in low performance mode, the same screens fade into each other.

- [x] **Screen 1: Welcome aboard (approved).** The logo's layers fly in through the forest and lock together, the sun comes up, and two routes appear: **Recommended** and **Custom**. Forest is selected from the start. The leaves swing in the wake of each layer.
- [x] **Moving between screens (decided):** the camera really walks. Not a zoom, not a slide sideways. Every step goes further along one forest path, and the last one comes out into a sunny glade. Draft in `docs/mockups/setup`.
- [x] **Recommended route,** in this order:
  1. **Can we test your PC?** Only runs after a yes. A no uses the normal defaults.
  2. **The test:** drive, recording, then shrinking with AV1 and H.266. The background stands still while it runs, so it doesn't spoil the result.
  3. **What we suggest:** recording quality, format for old matches, look, and how the drive did. One button takes it all; "Change something" opens the choices.
  4. **Folders:** main recordings first, then the archive. The archive starts on the drive with the most room.
  5. **Space:** how much each folder may use, shown in GB and in hours of matches.
  6. **Start with your PC?** Starts quietly in the tray when Windows starts. Yes or no.
  7. **Want to join a crew?** A cosy hut stands in the glade, its windows glowing. No goes to the main screen. Yes: the door opens and the camera walks in, to a fire.
  8. **In the hut:** everything needed to join the crew, then the main screen. What the app and server still need: `docs/CREW_JOIN.md`.
- [x] **Custom route:** the same walk without the test. The first stop asks for the video quality, the second what happens to old matches and which look you want. Not seen by the user yet.
- [x] The look is picked right after the setup, on a page of its own (6.3), so it stays out of the setup itself (`kThemes` in `client/src/ui/setup.cpp`).
- [x] It can be opened again: Settings, About, "First setup".
- [x] Swap the draft videos for the final 4K ones (24 Dec 2026): rendered on the user's PC, 19 clips, 203 MB, release `media-2`.
- [x] Tried on a real gaming PC (24 Dec 2026, build 204): updated from build 174 by itself, and the 4K film runs smoothly.
- Low performance mode and "animations off" fade between screens instead of walking.

### 6.6 PC test (built, waiting for a try on a real gaming PC)
- Records a short made-up moving scene, at the screen's own size, with the app's real scaler, encoder and file writer. Takes less than a minute, shrinking included.
- Starts at the best quality the screen can use and steps down until one passes. To pass, a quality must:
  - run at least 2 times faster than it needs to, because a game uses the same PC
  - miss at most 1% of frames in a real-time recording
  - use at most 20% of the processor
  - write at most a quarter of what the drive can handle
  - leave a video that opens with the right size and length
- Then shrinks that same video the way old matches are shrunk: **AV1**, then **H.266**, and H.265 only if AV1 won't do. It suggests the one with the smallest files that:
  - runs at half of real time or faster, so one night handles at least 3 hours of matches
  - gives a whole video of the right size and length
  - plays back on this PC
- If none pass, first setup leaves old matches as they were recorded.
- First run on a real Windows machine (a small server without a graphics card): AV1 at 1.5 times real time, H.266 at 0.16. Both videos were good, the whole test took 28 seconds, and everything it made was removed.
- [ ] When AV1 works but Windows can't play it, offer a button that opens Microsoft's free AV1 Video Extension, then check again.
- Picks **Forest** or **low performance mode** too. Saved for when themes are built.
- Suggests a storage cap of at most half the free space, up to 100 GB. Used by first setup only.
- Stops at once when a game starts. The test files are always removed. Nothing leaves the PC.
- [x] In Settings, Recording: a card that asks first, shows progress with a Stop button, then offers the result.
- [x] `LobbyTapes.exe --benchmark` writes `logs\benchmark.log`. The build runs it on a real Windows machine every time.
- [ ] Try it on a PC with an NVIDIA card, and on a weaker one, then check the limits above still make sense.
- [x] Used in the Recommended route.

---

## 7. Game packs (decided)

- Each game is a data-only **game pack**: where the game tells what happens, and what counts as a moment.
- Packs are published only by the project owner. Integrity is checked with **checksums only** (signing was declined). Known risk: a compromised download server could swap a pack. Packs are data only, so the damage is limited to wrong markers.
- Packs update without an app update.
- Packs are specified in `GAME_PACKS.md`.
- League of Legends and Counter-Strike 2 are built into the app. Reading the screen, for games that tell nothing, is a plan: `docs/PICTURE_PACKS.md`.
- **More games (24 December):** the user's list of 404 names is sorted in `docs/GAMES.md`: 51 can tell us directly, 341 need picture recognition (67 of those have nothing to spot), 12 are tools. The user wants the talking part as a game pack per game, and the funny names built in.
- **All of them get a pack (user, 24 December).** After the clip screens. Of the 51: **26 just work** (for 9 of those the app sets the switch itself: Rocket League, Euro Truck Simulator 2, DiRT Rally 1 and 2, GRID Autosport, GRID 2, DiRT 3, DiRT Showdown, Hearthstone), **18 need the player to turn something on**, 5 need a key from the makers (VALORANT, TFT, PUBG, Destiny 2, PlanetSide 2; the key stays on the server, never in the app or this repo), 2 are other versions of these.
- **Built (24 December):** the reader, the store and 38 packs (`packs/`, described in `GAME_PACKS.md`), each tested with a made-up sample of what its game says. None has been tried with the real game yet. Still to come: Microsoft Flight Simulator 2024 (needs Microsoft's kit), Age of Empires II, Fortnite and Rainbow Six Siege (need a real replay file to work with).
- [x] Every pack says **which match it was** and gives **shared moments** (round start, the game's own clock) where the game has them, so multicam lines everyone up exactly. Without them the PCs' clocks are used.
- [x] **Picture guide:** after the download of a pack that needs something turned on, a small picture with the steps, and a check that it's on where the app can see that. The steps come from guides, the pictures are drawn by us in the app's look (other people's pictures aren't copied: this is public), with a link to the official guide where there is one. Dota 2, F1 25, Forza Horizon 6, StarCraft II, BeamNG, World of Warcraft, Star Wars: The Old Republic, Magic Arena, Team Fortress 2, Half-Life 2 Deathmatch, Half-Life Deathmatch Source, Double Action, Dino D-Day, NEOTOKYO, Fortnite, Rainbow Six Siege, World of Tanks, World of Warships.
- [x] **Pack store (user, 24 December):** a page with a search box. The list and the packs come straight from a `packs` folder in this repo, so a new pack reaches everyone without an app update. Download, update, remove; checksums are checked; the last list stays when there's no internet.
- [x] **Offer after the first recording:** the first time a game with a pack has been recorded, the app offers that pack once (after the game, never during it) and remembers a no. Does the pack need something turned on? Then the picture guide opens right after the download.
- [x] **Funny names for recordings:** ten for each of 343 games (`common/src/game_lines.inc`), another one every day; "45 recordings" for games without. Texts no longer call every recording a match.

### 7.1 Counter-Strike 2 API support (to build)
- Uses Valve's **Game State Integration (GSI)**: the app writes a config file into the CS2 cfg folder, and CS2 sends game state as JSON to a listener on `127.0.0.1` that the app runs.
- Markers from GSI events: kills (with headshot and multi-kill flags), round wins and losses, bomb planted and defused, and match end.
- The adapter is built into the app (`cs2_gsi`). The pack only maps events to labels, colours and weights (see `GAME_PACKS.md` section 6).
- The listener accepts local connections only. It never sends data anywhere else.
- Each event is keyed by its ID, so the same event is never recorded twice.
- **Acceptance:** a CS2 match produces kill, round and bomb markers that match the scoreboard, with no duplicates after a reconnect.
- **Check before shipping:** Valve's terms for GSI use.
- Discord is supported from the desktop app only.

---

## 8. Mockups (done, as artifacts and files)

| Mockup | Artifact | File |
|---|---|---|
| Client settings (interactive) | https://claude.ai/artifact/GdECNY3UH6wJyNvtAKdZSu | `docs/mockups/settings-simple.html` |
| Logo and splash | not published yet | `docs/mockups/brand.html` |
| Admin panel (includes pairing) | https://claude.ai/artifact/H1mrscX1URdy4Lo9aRFnr6 | `docs/mockups/admin.html` |
| Friend app | https://claude.ai/artifact/4nNtQWy7fxZD9eQEaxsG8b | `docs/mockups/friend.html` |
| Main window, timeline, multi-cam | not published yet | `docs/mockups/index.html` |

**Open:** check the mockups visually for layout problems.

---

## 9. Also decided

- **Recording file:** one MP4 per session (crash-safe), ready to watch when the game closes. No 60 s segment files.
- **Server OS:** probably Windows, but kept open. The server must build and run on both Windows and Linux.
- **Server budget:** under $10/month (the 2 vCPU, 2 GB RAM, 100 GB VPS in `DESIGN.md` 8.1).
- **Group size:** one group of 5 on 100 GB. Weekly upload cap 9 GB per friend (about 6 hours of play), plus a 10 GB reserve for full-quality requests.
- **Admin login:** the owner's own account in the app, on a PC with its certificate (5.3). No separate admin program and no authenticator app.
- **Pack release bar:** at least 5 test clips per game, 95% of expected markers found, at most 1 false marker per clip.

---

## Open questions

- **5.5:** server re-encode speed on the VPS (needs a test).
- **Retention mismatch:** the client default keeps originals 14 days, while shared server media is kept 7 days. Confirm these are separate on purpose.
- **Discord in a web browser:** not supported in v1. Confirm.
- **Template matching accuracy:** how many reference images and test clips per game before a pack ships.
- **Multi-game overlap:** covered (focused game is recorded).
