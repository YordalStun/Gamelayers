# Joining a crew

Handoff for the first-setup screens (the hut). Status: **the app and the server do this now**, in plain Crew
pages (`client/src/ui/crew_join.cpp`). The hut only has to be a nicer way to ask the same things.
The look is being drafted in `docs/mockups/setup`.

## What the user sees in the first setup
1. **Start with your PC?** Yes or no.
2. **Want to join a crew?** No: straight to the main screen. Yes: the camera walks into the hut.
3. **In the hut:**
   1. Paste the invite. When it's right, show the crew's name and who is in it.
   2. The name the crew sees, a user name and a password they choose.
   3. "You're in", then the main screen.

Joining later: **Crew**, or tray › **Connect with your crew…**

## One line to paste
`address/code/fingerprint`, for example `203.0.113.7/K7QF-9TMB-X4/ABCDEFGHJKLMNPQRSTUV`. A short code alone can't work:
the app needs to know which server to ask, and has to check that it's the right one before it sends a password.
A whole chat message with the line somewhere in it is fine too.

| The line is for | Who gives it | Ask for |
|---|---|---|
| `setup`: becoming the owner | The server shows it at its first start | Name, user name, password, crew name |
| `crew`: joining | Copy invite on the Crew page | Name, user name, password |
| `device`: another PC of someone in the crew | Admin › People, or You › Add another PC | Password only |

## What the screens call
All of it is in `client/src/server_link.h`. Never call it from the window's own thread, it waits for the network.

```cpp
auto inv = parse_invite(text, &err);          // common/include/gl/invite.h; err is a sentence to show
JoinDoor door(*inv);
JoinInfo info;
door.lookup(&info, &err);                      // info.kind, the crew's name and members. Checks the fingerprint first
door.join({user, name, password, crew}, &why, &err);  // this PC gets its certificate and is signed in
```

- `err` is always a plain sentence to show as it is. `why` is a short word for picking the box to point at:
  `username_taken`, `name_taken`, `crew_full`, `wrong_code`, `wrong_password`.
- `CrewView` has the finished flow, with real text boxes, errors at the right box and the network on another thread.
  After joining, call `on_account`, so sharing and the Crew page start.
- Start with Windows: `set_start_with_windows` in `client/src/ui/settings.cpp`, `cfg.start_with_windows`.

## Decided
- Anyone with the crew's line can join until the owner makes a new one (Admin › People › New invite). The owner can rename or remove anyone.
- A new crew is started by whoever sets up a server. **Cloud** comes later. The Connect screen says so.
- People pick a name. No pictures yet.

## Rules to keep
- Sign-in needs both the password and the certificate, no email is stored, and only the server signs certificates.
- 5 wrong codes or passwords lock that address out for 15 minutes.
- Never write codes, passwords or certificates to a log.
- A crew can be **full**. Say that in plain words.

## Tested
- `tests/test_server.cpp`: right code, wrong code, lockout, name taken, crew full, and nothing else reachable without a certificate.
- `LobbyTapes.exe --server-test "<owner's line>"` on real Windows, every build: the owner sets up a crew, a friend joins with the invite, both see each other, and a clip is asked for and sent.
