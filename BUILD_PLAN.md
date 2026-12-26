# Lobby Tapes: Build Plan

This plan turns `TODO.md`, `DESIGN.md` and `GAME_PACKS.md` into ordered milestones. Each milestone ends with something that can be tested. Later milestones depend on earlier ones.

Tech: C++20, Win32/WinUI, NVENC first. Linux container builds with MinGW-w64 and runs unit tests under Wine. Capture, encoder and audio work is tested on a Windows PC.

---

## Milestone 0: Project setup

- Repo layout: `src/core`, `src/capture`, `src/audio`, `src/encode`, `src/storage`, `src/detect`, `src/markers`, `src/archive`, `src/sync`, `src/ui`, `tests/`, `packs/`, `docs/`.
- CMake build with a MinGW-w64 cross toolchain file, plus a native MSVC preset for the Windows PC.
- CI: cross-compile and run unit tests under Wine on every push.
- Logging to a rotating file in `%LOCALAPPDATA%\LobbyTapes\logs`.
- Config loader for `config.json` with defaults from `DESIGN.md` section 8.

**Done when:** an empty app builds for Windows from Linux, starts, writes a log line and exits cleanly. Unit test harness runs under Wine.

---

## Milestone 1: Recording core (no UI beyond a tray icon)

- Game detector: process and window polling every 1 s, using the game list from config.
- Controller state machine: Idle, Recording, Stopping, Idle.
- Capture of the game window using Windows Graphics Capture.
- Hardware encoding via Media Foundation with NVENC. Software fallback is a later milestone.
- Session writer: one MKV per session, flushed about every 2 s. Remux to MP4 when the game closes, check it, then delete the MKV.
- Crash recovery: on start, remux any unfinished MKV and mark the session recovered.
- Ring buffer of 4 frames; drops are counted and logged.
- Session folder and `session.json` with the file list (one file unless the resolution changed).

**Done when:** launching a listed game on the Windows PC produces a playable MKV while recording and a playable MP4 after the game closes. A 1-hour session survives a forced app kill with at most the last 5 seconds lost.

**Testing:** Windows PC only (capture and encoder). Logic tests (state machine, file naming, sidecar format, recovery) run under Wine.

---

## Milestone 2: Audio layers

- WASAPI streams: mic, per-process loopback for the game, per-process loopback for Discord, system loopback, and the full mix.
- Derived "rest of system" track: full mix minus Discord and game.
- Five tracks written into the MKV and kept bit for bit in the MP4.
- Track drift check: sum of tracks 1–4 vs track 0 stays within tolerance.

**Done when:** a recorded session has five audio tracks, and playing Discord and the game at once produces separate, audible tracks.

**Testing:** Windows PC only. Unit test for the derived-track maths under Wine.

---

## Milestone 3: Storage cap and retention

- Size cap from config (default 100 GB).
- Retention period (default 14 days) for originals.
- Cleanup policy: when the cap is hit, remove the oldest eligible footage first, never a kept highlight.
- Disk-full handling: pause recording with a warning.

**Done when:** a test folder with a set cap deletes the right files in the right order, and never touches kept sessions.

**Testing:** unit tests under Wine (pure logic with a fake file list).

---

## Milestone 4: Markers and sidecar

- Marker model and sidecar `session.json` read and write (see `DESIGN.md` section 4).
- Manual marker: in-app button and a global hotkey (default Ctrl+Alt+M).
- Marker colours by source, user-changeable.
- Game-pack loader: reads and validates `pack.json`, `regions.json`, `rules.json`, checks the checksum manifest (see `GAME_PACKS.md`).
- Template-matching engine: runs rules on their region at `scan_interval_ms`, applies threshold and cooldown.
- API adapter framework, with no adapters yet.

**Done when:** a manual hotkey adds a marker to the sidecar with the right timestamp, and a test clip with a test pack produces the expected markers in the test harness.

**Testing:** pack validation and sidecar tests under Wine. Template matching on recorded clips on the Windows PC.

---

## Milestone 5: Game packs for the first games

- Valorant pack: kill-feed and round templates, regions, at least 5 test clips.
- League of Legends API adapter (`league_live_client`) and pack.
- Counter-Strike 2 GSI adapter (`cs2_gsi`) and pack.
- Pack update flow: download, checksum, staging, swap when game is closed, one-version rollback.

**Done when:** each of the three games passes its pack tests: at least 5 clips, 95% of expected markers found within tolerance, at most 1 false marker per clip.

**Testing:** Windows PC with real game clips. Each game's terms are checked before its adapter ships (see `GAME_PACKS.md` section 11).

---

## Milestone 6: Timeline and highlights

- Timeline window: thumbnail scrub bar, marker list, colour legend, filters by source.
- Keys: left/right 5 s, `[` and `]` for marker jumps.
- Layer switch: Mix, Mic, Discord, Game, System.
- Highlight keeper: cut clips around `high` weight markers (default -30 s to +10 s).
- Keep or delete for highlights and sessions.

**Done when:** jumping to any marker lands within one second, and highlights are created automatically at session end.

**Testing:** Windows PC, manual test plus a checklist.

---

## Milestone 7: Compress later (archive)

- Idle detection: CPU and GPU load averaged over 10 s.
- Schedule window from config.
- Archive job queue, paused the moment a game starts.
- Codecs: AV1, H.265, H.264, H.266/VVC with CRF quality settings.
- Verification: duration, all tracks present, decode of first and last 10 s.
- Original deleted only if verified and past retention.

**Done when:** a queued recording compresses overnight in the window, pauses when a game starts, and its original is removed only after verification.

**Testing:** Windows PC. Scheduling logic unit-tested under Wine.

---

## Milestone 8: Settings and main window

- Main window: library, sessions list, storage bar, status line.
- Settings screens matching `docs/mockups/index.html`: recording, games, storage, archive, hotkeys, general.
- Start with Windows option.
- Dark theme.

**Done when:** every setting in the mockup is stored in `config.json` and takes effect without restarting.

**Testing:** Windows PC, manual checklist.

---

## Milestone 9: Friend groups (server and client)

- Server: account registration and login (username and password, Argon2id), invite-code groups, membership, presence (current game), 5 s heartbeats.
- Client: login, group join, presence reporting, "same game" notice.
- Auto-share sessions when the group is in the same game.
- Track sharing choices per user (mic, game, Discord, system).
- Shared media kept 7 days on the server; download only with owner consent.
- Password reset by the group owner (no email stored).
- Per-friend weekly upload cap set by the group admin. Client warns before the cap; if ignored, the oldest uploaded footage is deleted.
- Leaving a group keeps the friend's footage until the 7-day retention ends.
- Server runs on the owner's VPS, written in portable C++. It builds and runs on both Windows and Linux.

**Done when:** two test accounts join a group, see each other's presence, a same-game event is emitted to both, the group owner can reset a password, and the upload cap warning fires.

**Testing:** server tests on Linux (the container) and on Windows (cross-compiled, under Wine, then on the VPS). The owner's setup line and the Admin pages are tested by `--server-test` on Windows. Client tests on the Windows PC against a test server.

---

## Milestone 10: Server media, requests and multi-cam

- Client uploads a low-quality multi-cam copy (720p, 30 fps) after each game, in resumable chunks.
- Upload and re-encoding run only when the player is in queue or idle. Blocked while in a game.
- Full-quality request system: a request records time range, requester, requested time, estimated size and status. The whole group sees all requests.
- Full-quality upload for a requested range starts automatically. The owner then confirms; if declined, the server deletes the range and the requester sees "declined".
- Server stores and serves multi-cam copies for 7 days.
- Wall-clock sync through the server (NTP-style round-trip correction), target within 100 ms.
- Multi-cam view: one shared playhead, switch main view, all views stay in sync, streamed from the server.
- Friend mic control: local playback mixer only.

**Done when:** a game ends, the multi-cam copy uploads, a friend's full-quality request appears for the whole group, the owner confirms it, and two synced views stay within 100 ms while scrubbing and switching.

**Testing:** two Windows PCs on the test network, with the server on the VPS. Check that uploads pause while a game runs and resume in queue or idle.

---

## Milestone 11: Hardening and release

- Software encoder fallback, AMD and Intel encoder support (after NVIDIA works).
- Low-resource mode.
- Crash reporting (local logs only, no telemetry without consent).
- Benchmark file: idle CPU and RAM, recording CPU and RAM, frame drops per minute.
- Installer and auto-update. (Done: `docs/RELEASES.md`. Signing is open.)

**Done when:** the budgets in `DESIGN.md` section 1 are met on the test PC, and a clean install runs the full flow.

---

## Dependencies

```
M0 -> M1 -> M2 -> M3
              \-> M4 -> M5 -> M6 -> M7
M1 + M4 ---------------> M8
M0 -> M9 -> M10
M7 + M10 -> M11
```

M8 (settings UI) can run in parallel with M5 once M4 exists. M9 (server) can start after M0, since it does not need the recorder.

---

## Risks

| Risk | Mitigation |
|---|---|
| Capture blocked by some games (anti-cheat) | Test early in M1 on each target game; fall back to window capture and report clearly. |
| Per-process audio loopback misses some Discord builds | Test Discord desktop in M2; the system-minus-others track keeps the layers usable. |
| Template matching is too slow or too noisy | Restrict to small regions; tune thresholds per pack in M5 using test clips. |
| Game API terms restrict local data use | Check terms before shipping each adapter (M5). |
| Server disk fills from multi-cam copies | Per-friend weekly upload cap, 7-day retention, and an oldest-first delete; size the VPS disk in M9. |
| Uploads compete with the player's bandwidth | Upload only in queue or idle, never in game; throttle upload speed as an option. |
| Only NVIDIA tested | AMD and Intel are M11; the software fallback covers other hardware in the meantime. |

---

## Open items

- Test hardware: the Windows PC's GPU and OS version need to be confirmed before M1.
- Which games are first for M5 besides Valorant, League and CS2.
- Installer tool choice (M11).
- Full-quality request speed limits. Disk sizing is decided: one group of 5, 9 GB weekly cap each, 10 GB full-quality reserve (DESIGN.md section 8.1).
- Server host OS: Windows or Linux for the live server (both supported).
