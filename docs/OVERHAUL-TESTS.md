# Test evidence

27 December 2026. Windows 10, Ryzen 3 2300X, Radeon RX 570, Unreal 5.5.4, MSVC 14.44. Production
remains on Build 14. Nothing has been released.

## How to run

```
powershell -ExecutionPolicy Bypass -File Tools\Test-OfflineOverhaul.ps1
Tools\server\build_windows_server.bat
Tools\server\build_linktest.bat
powershell -ExecutionPolicy Bypass -File Tools\server\test_windows_server.ps1
powershell -ExecutionPolicy Bypass -File Tools\server\test_native_pair.ps1
powershell -ExecutionPolicy Bypass -File Tools\Measure-Performance.ps1
```

All use disposable profiles and loopback addresses.

## Results

| Suite | Result |
|---|---|
| Simulation, guard off / on | 5,531 / 5,535 checks, 0 failures |
| Damage geometry and stunt catalogue | pass |
| Speed hump collision | pass |
| City (traffic, signals, crossings, signs) | 8 of 8 |
| Phone, trainer, modes, damage, Drive By (rendered) | 77 of 77, including getting off, walking, turning and remounting |
| Loopback relay login, blocking and return to solo | pass |
| Go tests and vet; Windows relay with real protocol clients | pass |
| Native Unreal host and one joining client | pass |
| Private Shipping package of 36b74ae4: map files, checksums, 30 s launch, profile untouched | pass |
| Pedestrian probe (scripted rider) | 29 stepped aside, 0 unsafe crossings |
| Crowd probe, 70 s in heavy rain (scripted crash) | 16 stopped to look, 177 waits for a clear exit, walking 1.56 m/s (1.28 dry), 0 unsafe crossings |

The native test used to join with a bare address, which the host refuses by design. It now sends the
protocol version, as the game does.

## Limits

These are scripted checks on one PC. They do not judge sound, feel, a physical controller, Apple
sign-in, the internet, or how the game looks everywhere. Frame rates are in `PERFORMANCE.md`.