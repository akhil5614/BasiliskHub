# BasiliskHub

A lightweight, native macOS menu bar utility for **Razer gaming & productivity mice** — combining native C `IOKit` USB HID hardware control with a trackpad-safe scroll, pointer acceleration, and thumb-button engine in a single **Universal (`arm64` + `x86_64`)** Swift binary (~27 MB RAM, ~0% idle CPU, zero Electron).

Originally built for the Razer Basilisk Ultimate, BasiliskHub now auto-detects **45 verified Razer mouse USB PIDs** (plus generic fallback for newer Razer mice) and dynamically adapts its UI to each model's real hardware capabilities — while also working in **Standard Mouse Mode** for scroll reversal, raw 1:1 tracking, and universal Back/Forward on any macOS mouse.

---

## Features

### Native Razer Hardware Control (`IOKit` USB HID)
- **Auto-Detection & Multi-Device Switching** — Automatically identifies connected Razer mice (wired USB or 2.4 GHz wireless dongle), prefers wired when both are attached, and shows a compact device switcher when multiple Razer mice are plugged in
- **Live Battery & Charging Indicator** — Gentle 60-second menu bar poll on wireless models (paused automatically on display/system sleep)
- **Model-Aware DPI Sensitivity** — Scales automatically to each sensor's ceiling (`6,400` to `35,000 DPI`), optional independent X/Y axes, and live sync when pressing physical mouse DPI buttons (plus optional floating macOS HUD toast)
- **On-Board DPI Stages** — Read & write up to 5 hardware DPI stages directly to mouse memory
- **125 Hz – 8000 Hz Polling Rate** — Standard `125 / 500 / 1000 Hz` plus `2000 / 4000 / 8000 Hz` (`poll_rate2`) on supported 8KHz models
- **Dynamic Per-Zone Chroma RGB** — Automatically shows only the LED zones present on your mouse (`Logo`, `Scroll Wheel`, `Underglow`, `Left Strip`, `Right Strip`) with up to 8 effects (`Off`, `Static`, `Spectrum`, `Breathe`, `Dual Breath`, `Random`, `Reactive`, `Wave`) and brightness slider; hides RGB UI cleanly on non-RGB mice
- **Wireless Power Management** — Auto-sleep timer (`1–15 min`), low-power alert threshold (`5–25%`), and optional auto-off RGB on low battery
- **USB Hotplug Detection** — Instant reconnect when switching between wireless dongle and USB cable

### Pointer, Scroll & Button Engine (Works With Any Mouse)
- **Zero Cursor-Movement CPU Overhead** — Raw 1:1 pointer acceleration uses kernel HID parameters (`IOHIDSetAccelerationWithKey`), never intercepting `mouseMoved` events
- **Trackpad-Safe Mouse Scrolling** — Reverses vertical/horizontal mouse wheel scrolling and adjusts line speed without affecting MacBook Trackpad natural scrolling
- **Universal Thumb Back / Forward & Remapping** — Uses native macOS `NavigationSwipe` gestures for Apple apps (Safari, Finder, System Settings, Preview), Firefox, Opera, and ForkLift, while passing native Mouse Button 4/5 cleanly to Chrome, Arc, Brave, VS Code, Electron apps, and games. Also supports Mission Control, App Exposé, Spaces, Media, Copy/Paste, and Spotlight
- **Launch at Login** — Standard macOS user LaunchAgent

---

## Supported Razer Mice (45 Verified USB PIDs + Fallback)

| Series | Supported Models (Wired & Wireless PIDs) | Max DPI | Max Poll | RGB Zones |
| --- | --- | --- | --- | --- |
| **Basilisk** | Basilisk Ultimate (`0086`/`0088`), Basilisk V2 (`0085`), Basilisk V3 (`0099`), Basilisk V3 Pro (`00AA`/`00AB`), Basilisk V3 Pro 35K (`00CC`/`00CD`), Basilisk X HyperSpeed (`0083`), Basilisk V3 X HyperSpeed (`00B9`), Basilisk Essential (`0065`) | Up to 35,000 | Up to 8,000 Hz | 0–4 zones + Underglow |
| **DeathAdder** | DeathAdder V2 (`0084`), V2 Mini (`008C`), V2 Pro (`007C`/`007D`), V2 X HyperSpeed (`009C`), DeathAdder V3 (`00B2`), V3 Pro (`00B6`/`00B7`), V3 HyperSpeed (`00C4`/`00C5`), Essential (`0098`/`0071`) | Up to 30,000 | Up to 8,000 Hz | 0–2 zones |
| **Viper** | Viper (`0078`), Viper Mini (`008A`), Viper 8KHz (`0091`), Viper Ultimate (`007A`/`007B`), Viper V2 Pro (`00A5`/`00A6`), Viper V3 HyperSpeed (`00B8`), Viper V3 Pro (`00C0`/`00C1`) | Up to 35,000 | Up to 8,000 Hz | 0–2 zones + Underglow |
| **Cobra & Orochi** | Cobra (`00A3`), Cobra Pro (`00AF`/`00B0`), Orochi V2 (`0094`) | Up to 30,000 | 1,000 Hz | 0–3 zones + Underglow |
| **Naga** | Naga X (`0096`), Naga Pro (`008F`/`0090`), Naga V2 Pro (`00A7`/`00A8`) | Up to 30,000 | 1,000 Hz | 2 zones |
| **Pro Click** | Pro Click (`0080`/`0077`), Pro Click Mini (`009A`) | Up to 16,000 | 1,000 Hz | None |
| **Other Razer Mice** | Unlisted Razer mouse PIDs (`0x0001–0x00FF`, excluding docks/keyboards/headsets/mats) | 20,000 (safe default) | 1,000 Hz | Logo + Wheel |
| **Any Non-Razer Mouse** | Standard Mouse Mode (Raw 1:1 tracking, Trackpad-safe scroll, Universal Back/Forward) | — | — | — |

*USB HID protocol definitions follow the open-source [OpenRazer](https://github.com/openrazer/openrazer) specification.*

---

## Requirements & Build

- **macOS 13.0+** (Apple Silicon `arm64` or Intel `x86_64`)
- Xcode Command Line Tools (`xcode-select --install`)

```bash
./build_app.sh
open /Applications/BasiliskHub.app
```

> **Permissions:** Grant Accessibility access in **System Settings → Privacy & Security → Accessibility** for independent mouse wheel reversal and thumb button remapping. Because local builds are ad-hoc signed, if you rebuild over an existing install, remove (`−`) and re-add (`+`) `BasiliskHub.app` in Accessibility once.

---

## License

[MIT](LICENSE)
