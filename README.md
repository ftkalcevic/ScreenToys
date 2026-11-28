Many, many years ago, I created an application that would find the
top level windows, capture them, then animate them collapsing like buildings being demolished.

This is that project redone in AI - it was generated in minutes and an order of magnitude better than what I did.  
Along with a couple of other toys - SWAT team jumping around windows, and 
army vehicles destroying windows.

(Yes I am from the screen-saver era).

![Made by AI](docs/made-by-ai.png)

# Desktop Toys

Three animated Windows desktop toys in one Visual Studio solution (C++17, Direct2D on a
D3D11 + DirectComposition swap chain, no external dependencies).

| Project | What it does | How to quit |
|---|---|---|
| **Demolition** | Freezes the desktop, then demolishes every window front to back like a building implosion: charges blink along the base, the blast shakes the screen, the window drops into its own footprint floor by floor, debris scatters into a rubble pile and dust rolls out. When it's over the overlay fades back to your real desktop. The rubble falls to the bottom of the screen and settles into a low heap. Optional command line: `Demolition.exe window` piles it at the foot of each window instead. | Esc, a left click, Ctrl+Alt+Q, or right-click > Exit (the right-click menu, also on the tray icon, can copy a screenshot to the clipboard) |
| **Swat** | A SWAT team drops in from the top of the screen and patrols the tops of your windows. They also play on the desktop icons wherever no window covers them: grappling up from the taskbar, hopping from icon to icon, climbing up icon columns, and jumping between icons and window tops (the icons stay clickable). At a window's corner they rappel down its side; at a taller window they throw a grappling hook and climb up; if you move, cover, minimise or close the window they're on, they ride along or fall. A bad guy (purple hoodie, red beanie, green rope) turns up now and then. He's 20% better than the team at everything and spots them first, so they can only catch him by cornering him; he can duck behind a desktop icon for a moment. A touch catches him (no rough stuff); the agent who caught him escorts him down to the street and into the back of the SWAT van (it drives in with its lights flashing and takes him away), and the next bad guy appears. Optional command line: number of agents (`Swat.exe 10`, default 6). Tray menu **Demolish the windows!** sends the team in: they fast-rope down the front of each window, plant charges, and blow them up front to back (rubble falls to the bottom of the screen). Then they play on the desktop icons, jumping from icon to icon (anyone who ends up on the floor jumps back up or is winched up and dropped onto an icon), until you pick **Restore desktop**. While the mission covers the screen, right-clicking anywhere opens the tray menu too. If the desktop icons can't be read, or are hidden, the desktop is restored automatically; Visual Studio's Output window shows `[Swat icons]` lines saying why. | Right-click the tray icon > Exit, or Ctrl+Alt+Q |
| **Army** | Freezes a copy of the desktop (windows and icons drawn from a snapshot), then army vehicles drive along the bottom of the screen (in front of the rubble, never up over it) and shell it. Hits blow ragged, scorched holes in windows; the chunks crumble down onto a rubble heap at the bottom of the screen, you can see what's behind through the holes, and a window shot to pieces collapses. Desktop icons caught in a blast are knocked down to the bottom of the screen. A convoy of about three vehicles is on the road at once (more if you send them in), in two lanes so they can overtake one another, and they coordinate: about 75% of all shots go at one shared target window until it comes down, the rest at random spots and icons. There are five vehicles, mixed at random: the tank, which can reach about half way up the screen, an MLRS rocket launcher (like the M270) that reaches 75%, a drone (like the MQ-9 Reaper) that flies fast across the sky, fires one missile early in its pass (anywhere on the screen, as strong as an MLRS rocket) and flies on off the screen, mobile artillery (like the ARCHER 155 mm wheeled gun) that parks 5-20% onto the screen, lobs 5 shells anywhere on the screen, one every 10 seconds, each with twice a tank shell's blast area, then turns round and leaves, and, now and then, an ICBM launcher that can hit anywhere. The launcher carries 12 rockets: it drives into position, raises its pod and fires bursts of 3, half a second apart, then lowers the pod, moves on and fires again, and speeds off the screen once it's empty. Each rocket blows a hole twice as wide as a tank shell, about 4 times the damage. A vehicle that leaves the screen is replaced by a new one from a random side. The ICBM launcher (styled on the MZKT-79221, an 8-axle wheeled launcher) crawls a little way onto the screen (5-20% in) with its missile in plain view, puts its jacks down, raises the missile upright and launches it; the missile climbs off the top of the screen and its warhead comes back down somewhere on the screen with a blast 8 times the area of a rocket's, flattening windows caught entirely inside it. Then the empty launcher lowers its cradle, turns round and races back off the side it came from. Tray menu **Send in another tank**, **Send in a rocket launcher**, **Send in an ICBM launcher**, **Send in a drone**, **Send in artillery** (the overlay covers the taskbar, so the same menu also opens when you right-click anywhere on the screen). Your real windows and icons are never touched. | Esc, Ctrl+Alt+Q, or right-click the tray icon > Exit |

Your real windows are never moved or changed. Everything is drawn on a fullscreen, topmost,
per-pixel-alpha overlay that spans every monitor.

## Screenshots

### Demolition
![Demolition](docs/demolition.png)

### Swat
![Swat](docs/swat.png)

### Army
![Army](docs/army.png)

All three have **Copy screenshot to clipboard** on their tray menu (and on the right-click menu while the overlay covers the screen): it grabs every monitor, overlay included, so you can paste it into an image editor.

## Building

1. Open `DesktopToys.sln` in Visual Studio 2022 (or later) with the **Desktop development with C++** workload.
2. Pick `x64` and `Debug` or `Release`, then Build Solution.
3. The exes land in `bin\x64\<Configuration>\`.

The projects use toolset **v143** and the latest installed Windows 10/11 SDK. If you're on
VS 2026 and don't have v143 installed, right-click the solution > **Retarget solution**
(or set Platform Toolset to v145 in project properties). On VS 2019, set the toolset to v142.

## Layout

```
DesktopToys.sln
Common/        shared code, compiled into all the projects
  Overlay.*      fullscreen click-through overlay window + D3D11/D2D/DirectComposition setup, tray icon, Ctrl+Alt+Q hotkey
  WindowEnum.*   lists visible top-level windows front-to-back (skips cloaked, tool and transparent windows)
  Capture.*      PrintWindow(PW_RENDERFULLCONTENT) window capture, screen grab, WIC image loading
  D2DHelpers.h   offscreen bitmaps, brushes
  Util.h         random numbers, timer, helpers
  AppIcon.h      resource id of each program's icon
Demolition/    Main.cpp, Demolition.h/.cpp (the demolition engine; Swat compiles it too), Demolition.rc/.ico
Swat/          Main.cpp, Swat.h/.cpp, Chase.cpp (bad guy, chase and police van), DesktopIcons.h/.cpp (reads desktop icons from the shell), Swat.rc/.ico
Army/          Main.cpp, Army.h/.cpp (battlefield: snapshot, icons, shells, vehicle base class), Vehicle.cpp (shared tracks and ground following), Tank.cpp, Mlrs.cpp, Icbm.cpp, Drone.cpp, Artillery.cpp, Army.rc/.ico
Tools/         make_icons.py (Python + Pillow script that draws the .ico files)
```

## How it works

- **Overlay**: a `WS_POPUP` window with `WS_EX_NOREDIRECTIONBITMAP | WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW`
  (plus `WS_EX_TRANSPARENT` for click-through) covering the virtual screen. A premultiplied-alpha
  flip-model swap chain is attached with DirectComposition, and Direct2D draws into it. The process is
  per-monitor DPI aware (v2) so all coordinates are physical pixels.
- **Demolition** captures everything *before* the overlay appears: one screen grab (used for the desktop
  icons and the taskbar) and a `PrintWindow` capture of each window, which also gets the parts hidden
  behind other windows. The wallpaper (from `SPI_GETDESKWALLPAPER`) is drawn behind each window so the
  space it leaves is empty. The Demolition overlay is *not* click-through, on purpose: while the show runs
  you can't see your real windows, so a click ends the show instead of landing on something invisible.
- **Swat** rebuilds the desktop geometry every frame: each window's visible top edge becomes a ledge
  (minus parts covered by windows in front) and the bottom of each monitor's work area is the floor.
  Agents remember which window they're on and their offset, so they move with it.

## Known limits

- Windows of elevated (admin) apps, apps that use `SetWindowDisplayAffinity`, and UAC prompts can't be captured
  with `PrintWindow`. Demolition falls back to the on-screen pixels for those, so any part hidden behind another
  window shows whatever was covering it.
- Some UWP / WinUI windows render black through `PrintWindow`; these use the same screen-pixel fallback.
- Desktop icons only appear where no window covers them in the original screen grab.
- Plugging in or removing a monitor while Swat runs isn't handled. Restart it.
- Possible upgrade: switch Demolition's capture to `Windows.Graphics.Capture` (C++/WinRT) for better results with
  modern apps.

## Sounds

Both programs play sound effects through XAudio2 (`Common/Audio.*`). Drop recordings into the
`Sounds` folder at the solution root and each build copies them next to the exe. Expected file names
and formats are in `Sounds/README.txt`. Any sound without a file falls back to one generated in code.

## Tweaking

- Demolition timing and look: constants at the top of `Demolition/Demolition.cpp` (`kChargeTime`, `kHangTime`,
  `kPileFactor`, ...) and `b.gravity` / `b.tiltMax` in the constructor.
- Swat behaviour: chances and speeds in `Team::AtLedgeEnd`, `Team::TryClimbFromBelow` and `Team::UpdateAgent`.
  The figure is drawn procedurally in `Team::DrawAgent` and `PoseFor`, about 36 px tall at 100% scaling.
