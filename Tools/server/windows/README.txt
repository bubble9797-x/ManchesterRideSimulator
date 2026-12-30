Manchester Ride Server for Windows 10 x64

First start
1. Extract the ZIP to a writable folder. Run ManchesterServer.exe.
   You do not need Unreal Engine, Go or administrator access to run the server.
2. A new server keeps its files in %LOCALAPPDATA%\ManchesterRideServer.
   It listens on 127.0.0.1:9010. Only the local Playit agent needs to reach it.
3. On this PC, install and link the Windows agent from https://playit.gg/download/windows.
   If your original Playit tunnel is still yours, reassign it to this agent.
   Otherwise create a free custom UDP tunnel with one port. Use 127.0.0.1
   and port 9010, proxy protocol off. Free routing selects the region.
   No router port forwarding is needed.
4. Players use the public address and external port Playit assigns.
   For local testing use ManchesterRide.exe -Server=127.0.0.1:9010
   For a new public endpoint use ManchesterRide.exe -Server=hostname:port
   until the new address has been included in the game.
5. Register your rider account. In the server window type op YourRiderName.
   Use help, list, status or save. Use stop to shut down cleanly.
   The server, Playit agent and PC must all stay running for continuous access.

Existing server
Stop both servers before migrating. Back up the old server folder privately.
Copy server-identity.key, accounts.json, ops.json, whitelist.json,
banned-players.json and server.properties together to the data directory.
Keep the original files safe. Set server-ip=127.0.0.1 and server-port=9010.
Do not send these files to GitHub or other players. If you already started
a new server, back up its data before replacing anything. An old portable
server.properties or identity beside the EXE takes priority. To select a
different data folder explicitly run ManchesterServer.exe -dir "D:\RideData".

Friends, Drive By and capacity
Player servers, which riders open from the game, need relay 1.4.0 and client build 17.
Friends and ride-outs need relay 1.3.0 and client build 15. They are kept in
friends.json beside accounts.json. Back both up together.
Drive By between riders needs relay 1.5.0 and client build 18. The server keeps
a place open for it and for Heroes & Villains. game-modes=false turns them off.
New hosts use max-players=0. Existing hosts can set this in server.properties
and reload to remove the configured limit. A positive number restores a cap.
The protocol has 65,535 rider IDs. Bandwidth and host resources limit capacity.

Game updates
Use an approved installer with a higher build number. Build 3 checks main.
Builds 4 and later check ride/windows-update. Wait for the legacy-checksum
workflow and verify both public records with test_update_compatibility.ps1.
See docs/DEDICATED_SERVER.md for the release procedure. Copy the installer
to the updates folder inside the server data directory. Type update push
in the console, or /update push as an operator in game. Type update status
to check. Online players can type /getupdate from build 3 onward. The game
downloads a full package and restarts. Older clients must reconnect.
To replace the relay itself, type stop and replace the EXE, keeping your data.
