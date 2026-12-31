# light-shell

Swaps Windows' `ShellAppRuntime.exe` (about 71 MB after the first Alt+Tab) for a 2 MB stand-in while gaming.

- `light-shell.exe on`: light mode. Keeps the WinRust taskbar, and starts the app launcher.
- `light-shell.exe solo`: light mode without WinRust. No taskbar or desktop; the launcher (Alt+Space) shows the tray icons.
- `light-shell.exe off`: normal mode. Closes the launcher and brings WinRust back if it was stopped.

It changes no Windows files, settings or startup tasks. Signing out or restarting also brings everything back.
In solo mode the launcher is started again if it closes, because it is the way back: Alt+Space, "Normal mode".

## Install

Needs [WinRust](https://github.com/HuhDept/WinRust), because its taskbar is what solo mode closes and brings back. The easy way is the
[solo mode installer](https://github.com/dotd1/gamer11/tree/main/apps/solo-mode) in gamer11: it gets this and
[mini-launcher](https://github.com/dotd1/mini-launcher), and makes the shortcuts.

By hand: put `light-shell.exe` in a folder called `light-shell` and `mini-launcher.exe` in a folder called `mini-launcher` next to it.

The first time you start solo mode, a message explains how to go back. It appears until you press OK once. To see it again,
delete `light-shell-intro-done` next to the program.

## Keys

Light and solo mode:

- **Win+Left / Right**: half of the screen. Again moves to the next monitor; the opposite arrow puts the window back.
- **Win+Up**: a half becomes the top quarter, then maximized.
- **Win+Down**: undoes that, down to the bottom quarter. It never minimizes.
- **Win+Shift+Left / Right**: other monitor (done by Windows itself).

Solo mode only: **Win+E** opens a folder window, **Win+R** opens the launcher, and the volume keys work.

Fixed-size windows and borderless full-screen games are left alone.

## What solo mode also stops

- `CrossDeviceResume` (continue from your phone, about 55 MB). Normal mode does not start it again; signing in does.
- `PickerHost`, if left behind without a visible window (about 54 MB). Windows starts it when needed.
- `StorSvc` (storage settings). Normal mode starts it again, and so does plugging in a drive.
- `CoworkVMService` (Claude's helper), only when Claude is closed. Normal mode starts it again.
- `ShellHost` (quick settings and some pop-ups, about 54 MB). light-shell holds the name ShellHost uses to allow one copy only, so the copy Windows starts to replace it quits, and Windows does not retry. Normal mode starts it again.
- `AppXSvc` (Store app installs, about 26 MB). Only asked to stop, for up to 10 seconds, because it refuses while busy. Windows starts it when an app needs it.

None of this changes a Windows setting. `TimeBrokerSvc` (2 MB) stays: Windows refuses the change, and Microsoft says Task Scheduler, which starts WinRust at sign-in, needs it. Apps, RTSS, Yapfast, Vain Tools, WinMemoryCleaner, TimerSet and resmatch are never touched.

Win+Space does not switch the keyboard language in light or solo mode; Alt+Shift does.

**Doesn't work in light or solo mode:** Settings, virtual desktops, and probably Store apps, the Xbox app and Game Bar.
**Not tested:** anti-cheat games. Use normal mode for those.

Tested on Windows 11 build 26300. The games (KovaaK's, Half-Life 2, Minecraft 26.3) were tested in light mode, not solo.
Build with `build.bat`.
