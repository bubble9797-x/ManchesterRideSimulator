# Dedicated server

The game's **Multiplayer, Manchester server** page joins one always-on server (`DedicatedServer` in `Config/DefaultGame.ini`,
default `209.25.141.16:38420`, the previous Playit.gg allocation, which needs verification before use).

The old ways (host a listen session / join by address, Unreal replication) are still under
*Multiplayer*.

## Windows 10 and Playit.gg

Run `Tools\server\build_windows_server.bat` with Go 1.24+ to build and test the Windows x64 relay. Open `Saved\Server\windows\ManchesterServer.exe` on the host. The [Windows setup guide](../Tools/server/windows/README.txt) covers the loopback-only default, migration from Linux, free UDP tunnel and operator commands. Use the allocated public address and port in `DedicatedServer` once verified. To override it locally use `-Server=127.0.0.1:9010`.

## Why it isn't an Unreal dedicated server

The Epic Launcher build of UE 5.5 can't build `Server` targets, and has no Linux toolchain. So the
server is a small standalone program in Go (`Server/`), built for Linux x64/ARM64 and Windows by
`Tools/server/build_server.bat`. It relays ride states (each game still simulates its own rider, like
the listen-server design), and adds accounts, chat, voice and updates.

## Pieces

| Where | What |
|---|---|
| `Server/*.go` | the server: protocol, accounts, console commands, update serving |
| `Source/ManchesterRide/Net/MRServerLink.*` | the game's side of the link (plain C++, Winsock + Windows CNG) |
| `Source/ManchesterRide/Net/MRServerClient.*` | game subsystem: login, saved login (DPAPI), rider puppets, chat, voice, update download |
| `Source/ManchesterRide/Net/MRVersion.h` | `MR_GAME_BUILD` / `MR_GAME_VERSION`, stamped into the installer |
| `Tools/server/linktest.cpp` | test bot: the game's link code outside Unreal (`build_linktest.bat`) |
| `Tools/installer/Setup.cs` | `/update` mode: waits for the game to exit, updates in place, restarts with `-JoinServer` |

## Protocol (UDP, one port)

`Server/protocol.go` is the reference. In short:

- **Handshake.** ECDH P-256 with the server's long-term key plus fresh ephemeral keys, then HKDF-SHA256,
  then AES-256-GCM for every packet after that, with a replay window. The game pins the server key on
  first connect (`ServerKeys` in the profile) and warns if it changes.
- **Reliability.** A small reliable/ordered layer (cumulative acks, resends) carries logins, chat and
  player info. Ride states (35 bytes, 30 Hz), voice and update chunks go unreliable.
- **Accounts.** PBKDF2-SHA256 (120k iterations) password hashes. "Stay logged in" is a random token,
  stored hashed on the server and DPAPI-encrypted in `Saved/Server/login.bin` on the PC.
- **Voice.** The engine's Opus voice codec at 16 kHz mono. The server relays it; each game plays it
  2D ("everyone") or attached to the rider ("nearby", 150 m).
- **Updates.** The installer carries a version block (`MRVER001`, build, version) before the
  `MRPAYLD2` trailer. A game with a lower build gets `LoginNeedUpdate`, pulls 1 KB chunks with a
  sliding window, checks the SHA-256, and runs `Setup.exe /update`.

## Distributing a Windows game update

1. Increase `MR_GAME_BUILD` and `MR_GAME_VERSION` in `MRVersion.h` for each build. Run `Build-Windows.cmd` and test the resulting package locally.
2. The installer builder writes `Saved/Installer/<build>.sha256` containing the build, byte length and SHA-256 of the exact EXE. After owner approval, push the record at `updates/<build>.sha256` with the matching version header on `ride/windows-update`. The legacy-checksum workflow creates the same record on `main` for Build 3 without overwriting any existing checksum. Builds 4 onward read `ride/windows-update`. Push the record on its own, after the source: GitHub looks at only the first 300 changed files of a push when it decides whether to start the workflow. Wait for the workflow to pass. If it fails, check both public URLs and never reuse a build number for different bytes. Keep the EXE out of Git. The client reads this file over HTTPS before accepting a download. A missing or mismatched record blocks it.
3. From the repository root run `pwsh -File Tools/server/test_update_compatibility.ps1 -Installer <path-to-EXE>`. Both public publisher records must match the file. Copy the approved EXE into the server data directory under `updates/`. Transfer with a temporary extension, then rename it to a unique .exe name. The relay selects the most recently modified installer at startup or on `update push`. Remove withdrawn files from the directory before restarting.
4. Run `update push` in the server console or `/update push` as an in-game operator. Check `update status`. Run `Tools\server\build_linktest.bat` and repeat the PowerShell test with `-CheckRelay -DownloadBuild3` to check the local offer for each older build number and download the complete package using the Build 3 protocol. Use `-Port` if the local relay port differs from 9010. This tests the protocol and checksum, not the full historical game clients. To stop offering updates for the current session, use `update off`.
5. Online riders on build 3 or newer can type `/getupdate` to request the offer without leaving first. Older clients must reconnect. Players joining on an outdated build get an offer at login. Use only trusted servers with legacy clients, which lack the independent publisher check.

Build 3 checks the publisher record, asks the player to confirm, downloads the full installer over UDP and checks its SHA-256. The Windows updater stages files, skips identical files, keeps player saves, attempts rollback on file errors and starts the game with `-JoinServer`. Automatic rejoining needs a saved login. Keep enough free space for the download and extracted files. This updater does not prune obsolete files. A release that removes or renames cooked assets needs a migration plan.

## Friends and ride-outs

Relay 1.3.0 and game build 15 or later. `Server/social.go` decides everything; the game only asks. Friends belong to
accounts on this relay and have nothing to do with the named riders list of a hosted session.

- **Storage.** `friends.json` in the data directory: friendships, waiting and declined requests, and blocks, by account name.
  No passwords, tokens, addresses or positions. Written to a temporary file and renamed. Older relays ignore it, so going back
  loses nothing. A damaged file stops the server with a message instead of being replaced. Back it up with `accounts.json`.
- **Requests.** Exact account name, any capitals. There is no search or directory. Requests to someone offline wait for them.
  Two people asking each other become friends. After a decline, the same person must wait a day to ask again.
- **Privacy.** Only friends see each other's online status in the friends list. Everyone connected still appears in the normal rider list.
  A blocked rider gets the same answer as for a full inbox. Blocking ends the friendship, requests and shared ride-outs, and
  stops that rider's chat, private messages and voice from reaching the one who blocked them. Unblocking restores nothing.
- **Ride-outs.** The host shares a waypoint as the meeting point and invites friends who are online. Nobody joins, moves or
  gets a waypoint without accepting. The host's own position is never sent. Ride-outs live in memory and end with the host, or
  three minutes after the host's connection drops.
- **Limits.** 200 friends, 50 waiting requests each way, 200 blocks, 32 riders or invitations per ride-out, 20 actions a
  minute and 240 an hour per account. Reconnecting does not reset them.
- **Compatibility.** Messages 0x10 and 0x91. The relay never sends them to a build below 15. A new game on an old relay says the
  server does not have friends yet.

`accounts delete <name>` also removes that name from everyone's lists.

## Player servers and online fights

Relay 1.4.0 and game build 17 or later. A signed-in rider opens a server from **Multiplayer, Host a server**. It is a separate
group on this relay, so the host needs no port, tunnel or other program.

- The host picks a name, an optional password, the most riders and the game: free roam, Heroes & Villains or Drive By. It appears under
  Servers in everyone's server browser.
- Riders only see, hear and chat with their own group. The host can remove riders, who cannot come back, and can close the server.
- Player servers live in memory. One closes when its host closes it or after it has been empty for five minutes. It stays open
  if the host leaves while others are riding. `Server/rooms.go` decides everything.
- In a Heroes & Villains server each game moves its own fighter and decides when it falls (messages 0x12 and 0x93). The relay
  keeps the score and refuses hits that are too big, too many or too far away. The NPC gun is off there.
- Relay 1.3.0 answers that it has no player servers. Friends and free ride still work with it.

## Game types with their own place

Relay 1.5.0. The server keeps one place open for Heroes & Villains and one for Drive By, listed first in the browser and reached
with **Play online** in each mode's menu. They have no host or password, never close and do not count towards
`player-servers-max`. `game-modes=false` in server.properties leaves them out at the next start.

## Drive By between riders

Relay 1.5.0 and game build 18 or later, only on a Drive By server. Free roam servers and the main server never accept a shot.

- Everyone stays on their bike and plays for themselves. First to ten wins, then the next match starts in another part of town.
- The game sends each shot with its aim and the riders it reached. `Server/drive.go` checks that the gun had cooled down and was
  charged, that each rider was in range and in front of it, and takes the damage off their shield itself. It cannot see walls;
  the shooter's game checks those.
- An empty shield throws the rider off for five seconds. They come back elsewhere and cannot be hit for three seconds, or until they fire.
- Every gun and part is open to everyone. The table in `Server/drive.go` must match `Sim/DriveBy.h`; a Go test compares them.
- Builds below 18 are not shown these servers and cannot join them.

## Passwords, logs and backups

Relay 1.6.0.

- Eight wrong passwords for an account from one address make that address wait ten minutes. The owner, somewhere else, can
  still log in. One address can make three accounts an hour.
- What riders write to each other in private is not written to the log.
- Accounts, friends, operators, bans, the whitelist, the settings and the server's own key are copied to `backups/<date>` in the data folder when the server
  starts and once a day after that. Two weeks are kept. To go back, stop the server and copy the files over.

## Older games and rider limits

The relay ignores the old Drive By messages from build 7 and 8 games and keeps their record layout so
those games can still log in and update.
Set `max-players=0` in server.properties and use `reload` on a new relay to remove a previous
configured limit. New servers default to zero. Positive values restore a limit.
The protocol reserves ID zero, leaving 65,535 IDs. This is not a capacity estimate.
Busy areas, voice traffic and tunnel bandwidth can become bottlenecks much earlier.
Over 32 riders, distant vehicle states update less often. Use Tab and the mouse wheel to page the roster.

## Continuous hosting

See [the Linux service guide](../Tools/server/linux/README.md) for persistent data and automatic restarts on an existing x86-64 VM. The service cannot prevent a hosting provider from suspending a VM.

Bump `ProtoVersion` in both `protocol.go` and `MRServerLink.h` only when the wire format changes:
older games are then refused at the handshake with a "network protocol" message.

## Testing locally

`-Server=127.0.0.1:9011` points the game at a local server.
`-ServerLogin=name:password [-ServerRegister]` logs in at start.
`-UserDir=<folder>` keeps the test's profile and saved login away from the real one.

### Windows relay integration test

With loopback UDP 19071 free, run `Tools\server\build_windows_server.bat`, then `Tools\server\build_linktest.bat` and `pwsh -File Tools/server/test_windows_server.ps1`. Two protocol clients exchange rider states and synthetic voice packets, and the relay must refuse the old Drive By requests. The test checks account and identity persistence, then downloads a disposable fixture through both the online command and the older login path. It never runs the fixture. Test data remains under the ignored `Saved/Server/test` folder.

### Friends test

`Tools\server\test_friends.ps1` builds a relay, starts three game clients on loopback and works through the menus: request, accept, ride-out,
reconnect, block and unblock, with a stranger watching for leaks. `-Pictures <folder>` keeps screenshots.
`-Check Rooms` tests player servers and `-Check Fights` tests Heroes & Villains
between riders. `-Check Duels` tests Drive By between riders; add `-Long` to play a whole match and start the next.
`-Check Return` cuts the connection and stops the server, and expects every game back on the server it was on.
