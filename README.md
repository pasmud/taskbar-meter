# Taskbar Meter

A lightweight Windows 11 taskbar monitor written in **C++17**. Its simple, two-row UI shows live CPU, RAM, GPU, disk activity and network speeds.

![Taskbar Meter showing live percentages and changing download and upload speeds](docs/live.gif)

## Download for Windows 11 x64

**No Visual Studio, extra runtime, administrator access or internet connection is required after download.** Choose one file.

| Download | How to use it |
| --- | --- |
| **[TaskbarMeterSetup.exe](https://github.com/pasmud/taskbar-meter/releases/latest/download/TaskbarMeterSetup.exe)** | Run setup to install for your Windows account. It adds a Start menu shortcut and an entry in Installed apps. |
| [TaskbarMeter.exe](https://github.com/pasmud/taskbar-meter/releases/latest/download/TaskbarMeter.exe) | Portable version. Save it somewhere permanent and double-click it. |

Both downloads contain the same widget. The files are unsigned. [Release notes and SHA-256 checksums](https://github.com/pasmud/taskbar-meter/releases/latest)

Drag the strip along your primary taskbar to position it. Right-click for **Start at sign-in**, placement options or **Exit**. If you are updating an existing installation, exit the running meter before setup.

## Full-screen games and video

The strip and hover card hide when a full-screen window covers the primary display, including borderless games and full-screen video. The meter returns without taking focus when you leave full screen. It keeps sampling in the background so you can check the last minute when you switch back.

Maximizing an ordinary window leaves the meter visible. A full-screen app on a second display also leaves the primary taskbar available.

## Hover for the last minute

Hold the pointer over the strip to see a moving 60-second history with averages, peaks and trend lines. The card updates while you hover. During the first minute it shows the time collected so far.

<img src="docs/summary.png" width="358" alt="Last 60 seconds with a trend line, average and peak for each of the eight readings">

Both previews use simulated readings rendered by the app. Your history stays in memory and resets when sampling resumes after a lock or sleep.

| Reading | What it shows | Refresh |
| --- | --- | --- |
| CPU · RAM | Processor busy time and physical memory in use | 1 second |
| GPU | Utilization of the busiest GPU engine | 2 seconds |
| C: · D: · E: | Time each physical disk spends handling reads or writes | 2 seconds |
| ↓ · ↑ | Download and upload across active physical adapters, in bytes per second | 1 second |

A dash means a reading is warming up or unavailable. Letters on the same physical disk share an activity reading. Network speeds include local traffic and use decimal units. Virtual adapters are excluded to avoid counting transfers twice.

## Small footprint

The strip measures **276 × 40 pixels** at 100% display scaling. It uses native Win32, GDI and local Windows counters. There is no background service, embedded browser or telemetry.

In a 60-second Windows 11 test with the strip visible and the hover card closed, version 1.0.2 averaged **0.082% of total CPU** across 12 logical processors and **16.7 MiB of working memory**. The x64 executable was **184.5 KiB**. Results vary by machine and workload.

## Remove

Right-click the strip and choose **Exit**. For the setup version, open **Settings → Apps → Installed apps → Taskbar Meter → Uninstall**.

For the portable version, turn off **Start at sign-in** before exiting if you enabled it, then delete the executable.

## For developers

<details>
<summary>Build, test and package from source</summary>

To compile the app, install the Visual Studio C++ x64 build tools and a Windows SDK. From the repository root, run these commands in PowerShell.

```powershell
.\build.ps1 -Test
.\build\TaskbarMeter.exe
```

Omit `-Test` to build only the executable. The tests check network rates, adapter changes, missing data and the rolling time window. With a visible taskbar, they also verify full-screen behavior using transparent windows that take no input. Sample images are written to `build\`.

To package the offline installer, first build the app, then run the following with [NSIS 3.11](https://nsis.sourceforge.io/Download) or later on your PATH.

```powershell
makensis.exe TaskbarMeter.nsi
```

This bundles the compiled app inside `build\TaskbarMeterSetup.exe` and creates a per-user uninstaller.

</details>
