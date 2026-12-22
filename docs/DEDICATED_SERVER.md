# Dedicated server

The game's **Multiplayer** screen joins one always-on server (`DedicatedServer` in `Config/DefaultGame.ini`,
default `209.25.141.16:38420`, the previous Playit.gg allocation, which needs verification before use).

The old ways (host a listen session / join by address, Unreal replication) are still under
*Multiplayer > Other ways to play*.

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
2. The installer builder writes `Saved/Installer/<build>.sha256` containing the build, byte length and SHA-256 of the exact EXE. After owner approval, push the record at `updates/<build>.sha256` with the matching version header on `ride/windows-update`. The legacy-checksum workflow creates the same record on `main` for Build 3 without overwriting any existing checksum. Builds 4 onward read `ride/windows-update`. Wait for the workflow to pass. If it fails, check both public URLs and never reuse a build number for different bytes. Keep the EXE out of Git. The client reads this file over HTTPS before accepting a download. A missing or mismatched record blocks it.
3. From the repository root run `pwsh -File Tools/server/test_update_compatibility.ps1 -Installer <path-to-EXE>`. Both public publisher records must match the file. Copy the approved EXE into the server data directory under `updates/`. Transfer with a temporary extension, then rename it to a unique .exe name. The relay selects the most recently modified installer at startup or on `update push`. Remove withdrawn files from the directory before restarting.
4. Run `update push` in the server console or `/update push` as an in-game operator. Check `update status`. Run `Tools\server\build_linktest.bat` and repeat the PowerShell test with `-CheckRelay -DownloadBuild3` to check the local offer for each older build number and download the complete package using the Build 3 protocol. Use `-Port` if the local relay port differs from 9010. This tests the protocol and checksum, not the full historical game clients. To stop offering updates for the current session, use `update off`.
5. Online riders on build 3 or newer can type `/getupdate` to request the offer without leaving first. Older clients must reconnect. Players joining on an outdated build get an offer at login. Use only trusted servers with legacy clients, which lack the independent publisher check.

Build 3 checks the publisher record, asks the player to confirm, downloads the full installer over UDP and checks its SHA-256. The Windows updater stages files, skips identical files, keeps player saves, attempts rollback on file errors and starts the game with `-JoinServer`. Automatic rejoining needs a saved login. Keep enough free space for the download and extracted files. This updater does not prune obsolete files. A release that removes or renames cooked assets needs a migration plan.

## Drive By on the dedicated server

Use relay 1.2.0 and client build 7. Connect, return to Multiplayer and choose **Play Drive By**.
Friends who choose it on the same server share one public round. Use the full map to meet up.
Hold the right mouse button to bring up the pulse tagger. Use the left mouse button to send a pulse.
Cyan names mark participants. A green reticle marks a vehicle in view within 60 metres.
A tag earns one point. The tagged vehicle gets a 1.5 second shield.
The first rider to ten wins and the next round starts immediately. Leaving clears your score.
Choose **Leave Drive By** to resume free ride, walking, replay and first-person camera controls.

Animation notes are based on the [Infinity Ward interview with Mark Grigsby](https://blog.activision.com/au/en/call-of-duty/2019-07/Modern-Warfare-Initial-Intel-Detailing-Advancements-in-Animation-and-Authenticity).
The original procedural gesture uses a leading head turn, a trailing hand, small idle movements
and a short response on launch. The normal rider solver continues handling the legs and steering.
The local effect plays immediately. Points wait for a server reply.

The relay accepts mode changes only from signed-in sessions. It checks tag timing, participant
status, crash flags, recent positions, distance and direction. Clients check visibility against
local street geometry. Positions and view direction are client-reported, so this is casual play.
The two new tail fields on player records and the capability byte on successful login are optional.
Older games can still reach the update check over protocol 1. Legacy Unreal listen servers
do not run this mode.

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

With loopback UDP 19071 free, run `Tools\server\build_windows_server.bat`, then `Tools\server\build_linktest.bat` and `pwsh -File Tools/server/test_windows_server.ps1`. Two protocol clients exchange rider states, synthetic voice packets, Drive By mode changes, focus and a confirmed tag. The test checks account and identity persistence, then downloads a disposable fixture through both the online command and the older login path. It never runs the fixture. Test data remains under the ignored `Saved/Server/test` folder.
