# Taskbar Meter

A lightweight Windows 11 taskbar monitor written in **C++17**. Its simple, two-row UI shows live CPU, RAM, GPU, disk activity and network speeds.

![Taskbar Meter showing live percentages and changing download and upload speeds](docs/live.gif)

**[Download TaskbarMeter.exe for Windows x64](https://github.com/pasmud/taskbar-meter/releases/latest/download/TaskbarMeter.exe)** · [Releases](https://github.com/pasmud/taskbar-meter/releases)

Save the standalone executable somewhere permanent and open it. Drag the strip along your primary taskbar to position it. Right-click for **Start at sign-in**, placement options or **Exit**.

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

In a 60-second Windows 11 test with the strip visible and the hover card closed, the widget averaged **0.034% of total CPU** across 12 logical processors and **15.3 MiB of working memory**. The x64 executable was **181 KiB**. Results vary by machine and workload.

## Build and test

Install the Visual Studio C++ x64 build tools and a Windows SDK. From the repository root, run these commands in PowerShell.

```powershell
.\build.ps1 -Test
.\build\TaskbarMeter.exe
```

Omit `-Test` to build only the executable. The tests check network rates, adapter changes, missing data and the rolling time window. They also render sample images in `build\`.

## Remove

Right-click the strip, turn off **Start at sign-in** if enabled, then choose **Exit** and delete the executable. The optional launch entry and saved position are per-user settings.
