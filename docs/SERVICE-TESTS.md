# Windows city and service checks

27 December 2026, branch ride/offline-city-overhaul, source bba8e017.
UE 5.5.4 Development Editor on Windows 10, Ryzen 3 2300X, RX 570 and 16 GB.

- Run Tests\SimTests\build_and_run.bat for 5,336 portable checks. All passed including the six lane cases.
- The city check after the routing change passed eight checks at 53.48099,-2.2370 with null RHI. It covers red and green lights and pedestrian crossings. It does not measure lane overlap on every road.
- Run Tools\build_editor.bat, then UnrealEditor-Cmd.exe with the absolute project path
  and the arguments below. Use a fresh writable directory for each test. The test edits a disposable profile.

~~~text
-game -NoMenu -MROfflineCheck -windowed -ResX=1280 -ResY=720 -unattended -nosound -benchmark -benchmarkseconds=32 -fps=30 -UserDir=<fresh-directory> -abslog=<absolute-log-path>
~~~

Both runs passed 57 checks. The new checks exercise separate recovery, saved clothing
dirt, healing, snapping each service stop to a road within 35 m and rejecting reverse
motion. They do not press the repair and wash action after a physical ride.

In perfservice.log frames 89 to 910 spanned 26.442 seconds, about 31.05 processed
frames per second. This is fixed-step throughput with a requested window size.
It does not establish display FPS or target hardware performance. Across 34 process
samples the peak working set was 3,968 MiB and the maximum sampled Windows GPU
Process Memory dedicated usage was 2,932 MiB. Process CPU time rose by 43.875 s
in a 26.384 s interval (about 1.66 cores on average). The command-line CSV capture
attempts exited before game startup. GPU frame times and percentiles remain open.

For a fresh staged package, run Tools\Test-StagedCity.ps1 -Archive Saved\ServiceQA\Windows -Launch.
Omit -Launch for file checks alone. The script compares cell names and lengths,
hashes other geography and browser files, and checks for a responsive process and
normal window closure. Never use this test as proof of multiplayer connectivity.
