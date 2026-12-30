# Menus

The controller decides what a page contains and does. The HUD only draws it and reports what was clicked.

| File | What it does |
|---|---|
| `Core/MRMenus.cpp` | Rows, sections, hints and status of every page, rebinding, mouse, map and preview movement |
| `Core/MRFriendsMenu.cpp` | Friends, requests, blocked riders, riders here now, ride-outs |
| `Core/MRServerRooms.cpp` | Host a server, server passwords, player servers in the browser |
| `Core/MRLocalSystems.cpp` | Trainer, codes, rider condition, phone |
| `Core/MRMenuView.cpp` | Drawing, in 1920 x 1080 design units scaled to the screen |
| `Core/MRMenuArt.*` | Icons, logo, rounded corners and fonts, made at run time (no image files) |
| `Core/MRMenuCheck.cpp`, `Core/MRFriendsCheck.cpp` | Automated pictures and checks, editor builds only |

To add a row, call `Add`, `Flag`, `Ratio`, `Choice` or `Open` in the page's case. Keyboard, mouse, controller, scrolling,
hover, help text and text size then work without more code. To add a page, add it to `EMRMenuScreen` and, if it shows the
bike, to `IsPreviewScreen`. Its layout comes from `LookOf` in `MRMenuView.cpp`.

## Controls

| | Keyboard and mouse | Controller |
|---|---|---|
| Move, choose, back | Arrows or pointer, Enter or click, Esc | D-pad or stick, A, B |
| Change a value | Left and right, or click its arrows | D-pad left and right |
| Section | Tab, Shift + Tab, or click | Bumpers |
| Turn the preview | Drag | Right stick |
| Map | Drag, wheel, click for a waypoint, right-click to clear | Right stick, triggers |
| Scroll | Wheel | Follows the selection |

Settings, Accessibility has menu text size (80 to 140%) and a switch for menu movement.

## Where the old menu's actions went

Every profile value the old pages changed is still changed by the new ones. Moved items:

| Before | Now |
|---|---|
| Home: race circuit, skate park, waypoint, fast travel, timed route | Map & activities |
| Home: share waypoint with ride-out | Multiplayer, Ride-outs: Share waypoint in chat |
| Home: world, Drive By, phone, condition, trainer, mods, credits, exit | More |
| Multiplayer, Other ways to play: host, join, browser | Multiplayer |
| Host: friends list (names allowed to join) | Host a session: named riders. Separate from server friends |
| Garage: bike design save and load | Garage, Saved designs |
| Garage: rider jacket | Rider, Colours, Top |
| Settings: one long list | Seven sections |
| Paste with A on text rows | Type, or Ctrl + V |

## Checks

Use an empty `-UserDir` every time.

- `-game -NoMenu -MRMenuCheck`: presses real keys, buttons and mouse positions
- `-game -NoMenu -MRMenuShot`: saves a picture of each page and fails if a target is off the screen. `-MRMenuOnly=Garage`, `-MRMenuText=130`
- `Tools/server/test_friends.ps1 -Check Friends|Rooms|Fights`: three game clients on a throwaway server
