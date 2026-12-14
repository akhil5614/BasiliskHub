# BasiliskHub

A minimalistic, native macOS menu bar utility for the **Razer Basilisk Ultimate** (Wireless Dongle `0x0088` & Wired `0x0086`) — replacing both Electron-based `Razer macOS` (~261 MB RAM across 4 processes) and `LinearMouse` (~97 MB RAM) with a single native Swift + C `IOKit` binary.

## Features

### Hardware Control (Native C `IOKit` USB HID)
- **Live Battery & Charging Status** in the macOS menu bar (gentle 60s poll, paused automatically during display/system sleep)
- **DPI Sensitivity (100–20,000 DPI)** with optional independent X / Y axes
- **5 On-Board Hardware DPI Stages** saved directly to the mouse's memory
- **Polling Rate** (`125 Hz`, `500 Hz`, `1000 Hz`)
- **Per-Zone Chroma RGB** (`All`, `Logo`, `Scroll Wheel`, `Left Strip`, `Right Strip`) with 8 effects (`Off`, `Static`, `Spectrum`, `Breathing`, `Dual Breath`, `Random`, `Reactive`, `Wave`) and brightness slider
- **Wireless Power Management** (Auto-Sleep timer `1–15 min`, Low-Power Mode threshold `5–25%`, auto-off RGB on low battery)
- **USB Hotplug Detection** (`IOServiceAddMatchingNotification`) for seamless switching between 2.4 GHz dongle and USB cable

### Pointer, Scroll & Button Engine (Native `CGEventTap` + `IOKit`)
- **Zero cursor-movement CPU overhead** — pointer acceleration is controlled at the kernel HID level (`IOHIDSetAccelerationWithKey`), never intercepting `mouseMoved` events
- **Trackpad-Safe Mouse Scrolling** — reverses vertical/horizontal mouse wheel scrolling and adjusts line speed without affecting MacBook Trackpad natural scrolling
- **Button Remapping** — Thumb Back, Thumb Forward, and Middle Click mapped to Universal Back/Forward (`⌘[` / `⌘]`), Mission Control, App Exposé, Switch Spaces, Play/Pause, Mute, Copy/Paste, or Spotlight
- **Launch at Login** via standard user LaunchAgent

## Build & Install

```bash
./build_app.sh
open /Applications/BasiliskHub.app
```

*(Grant Accessibility permission in `System Settings → Privacy & Security → Accessibility` to enable independent mouse wheel reversal and thumb button remapping.)*
