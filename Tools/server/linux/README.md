# Manchester Ride on Linux x86-64

This package targets an existing Linux VM with systemd and a persistent disk. The relay listens on UDP 9010. It does not provision a VM, reserve a region, change firewall settings or start a paid service.

## First installation

1. Confirm the host is available without charges, has a reachable UDP port and runs x86-64 Linux. Select Frankfurt if available. Keep the game port private until you have set up your operator account.
2. Extract the archive into a fresh directory. Run these commands from there on a new host with no existing Manchester Ride installation.

~~~sh
sudo useradd --system --home-dir /var/lib/manchesterride --shell /usr/sbin/nologin manchesterride
sudo install -d -m 0755 /opt/manchesterride
sudo install -m 0755 ManchesterServer /opt/manchesterride/ManchesterServer
sudo install -d -o manchesterride -g manchesterride -m 0700 /var/lib/manchesterride
sudo install -o manchesterride -g manchesterride -m 0600 server.properties /var/lib/manchesterride/server.properties
sudo install -m 0644 manchesterride.service /etc/systemd/system/manchesterride.service
sudo systemctl daemon-reload
sudo systemctl enable --now manchesterride.service
sudo systemctl status manchesterride.service
~~~

3. Permit UDP 9010 from your test PC in the VM and provider network rules. Connect to the public address and port from the game, register the owner account and check login.
4. Stop the service. On a fresh installation only, put the exact registered username into the empty JSON array in /var/lib/manchesterride/ops.json, for example ["RiderName"]. Keep the service account as the file owner. Restart the service. Verify /status and the same identity fingerprint on reconnect before inviting other players.
5. Keep /var/lib/manchesterride private. Back it up securely while stopped. The identity key, logins, accounts and operator list must survive restarts. Do not upload this directory to Git or include it in a server ZIP.

## Operating the server

The service starts at boot and restarts after crashes. An intentional stop remains stopped until restarted. The host and network must stay up. Inspect logs with sudo journalctl -u manchesterride.service.

For an approved game update, follow docs/DEDICATED_SERVER.md in the source repository. Stage the approved installer in /var/lib/manchesterride/updates with read access for the service account. Use a new name for each build. Transfer as a temporary file and rename to .exe only after the transfer finishes. The in-game operator command is /update push. Players can type /getupdate. The game still needs a restart and downloads the full package.

For a server binary upgrade, stop the service, replace only /opt/manchesterride/ManchesterServer, then restart. Keep the state directory.
