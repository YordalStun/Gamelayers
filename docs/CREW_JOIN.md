# Joining a crew during first setup

Handoff for anyone building this part. Status: **screens decided, app and server work not started.**
The look (screens, camera move, hut) is being drafted in `docs/mockups/setup`. Don't build the look yet. The parts below can start now.

## What the user sees
1. **Start with your PC?** Should Game Layers start when Windows starts, quietly in the tray. Yes or no.
2. **Want to join a crew?**
   - **No:** straight to the main screen.
   - **Yes:** the camera walks into a cosy forest hut with a fire, and the hut asks for everything needed to join.
3. **In the hut** (proposal, waiting for approval):
   1. Invite code. When it's right, show the crew's name and who is in it.
   2. Username and a password they choose.
   3. "You're in", then the main screen.

Joining later stays possible from Settings.

## What exists today
| Part | Where | State |
|---|---|---|
| Start with Windows | `set_start_with_windows` in `client/src/ui/settings.cpp`, `cfg.start_with_windows` | Works. The new screen only has to call it. |
| Invite code per crew | `create_group` in `server/src/server.cpp`, looks like `ABCD-EFGH-JK` | Works |
| Join with a code | `POST /api/groups/join` | Only moves someone who **already has an account and is signed in** |
| New account | `add_user`, admin panel or console only | Makes a temporary password and a `.gl-cert` setup file |
| New PC connects | `import_setup_file` in `client/src/server_link.cpp` | Needs that setup file |
| Sign in, change password | `ServerApi::login`, `ServerApi::change_password` | Works |

## The gap
An invite code alone can't get a new person in today:
- The app doesn't know **which server** to talk to. The address is only in the setup file.
- The app can't check that it's **the right server**. The server's own CA is only in the setup file.
- The server only talks to PCs that already have a **device certificate** (`SSLServer` is given a client CA in `server.cpp`), and a new PC has none.
- Nothing lets a new person **create their own account**.

## Suggested way (not decided)
- **Invite the owner can copy and send:** one line holding the server address, the crew's code and a fingerprint of the server's CA. The user pastes one thing. Typing just the short code can't work, because of the first two points above.
- **A separate, small join door on the server** for PCs without a certificate. Only two calls, nothing else reachable there:
  - look up a code: gives the crew's name and members, or "that code doesn't match"
  - join: code, username, password and this PC's id. Creates the account, returns the device certificate.
- **The app** checks the CA fingerprint before it sends anything, then stores the certificate the same way `import_setup_file` does. After that, everything runs as it does now.
- **The setup file keeps working** for people who already have one.

## Rules to keep
- Section 4.1 and 5.2 of `TODO.md`: sign-in needs both the password and the certificate, no email is stored, and only the server signs certificates.
- The lockout for wrong attempts (5 failures, 15 minutes) must cover wrong codes too.
- Never write codes, passwords or certificates to a log.
- Weekly upload caps have a fixed total, so a crew can be **full**. Say that in plain words, don't fail with a technical error.
- Every error needs a plain sentence: wrong code, name taken, password too short, crew full, server can't be reached, app and server builds don't match.

## Questions for the owner of the project
- Can anyone with the code join, or does the crew's owner approve each person?
- Should a code stop working after a while, or can the owner replace it?
- Can someone **start** a new crew from the app, or only join one?
- Do people pick a picture, or just a name?

## Done when
- A PC with no setup file joins with an invite, and shows up in the crew on another PC.
- Tests in `tests/test_server.cpp` cover: right code, wrong code, lockout, name taken, crew full, and no other call reachable without a certificate.
