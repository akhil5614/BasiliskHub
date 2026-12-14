import AppKit
import ApplicationServices
import CoreGraphics
import Foundation
import RazerHID

enum MouseButtonAction: String, CaseIterable, Identifiable, Codable {
    case defaultAction = "default"
    case browserBack = "back"
    case browserForward = "forward"
    case missionControl = "mission_control"
    case appExpose = "app_expose"
    case spaceLeft = "space_left"
    case spaceRight = "space_right"
    case playPause = "play_pause"
    case mute = "mute"
    case copy = "copy"
    case paste = "paste"
    case spotlight = "spotlight"

    var id: String { rawValue }

    var label: String {
        switch self {
        case .defaultAction: return "Default"
        case .browserBack: return "Back (Universal)"
        case .browserForward: return "Forward (Universal)"
        case .missionControl: return "Mission Control"
        case .appExpose: return "App Exposé"
        case .spaceLeft: return "Previous Space"
        case .spaceRight: return "Next Space"
        case .playPause: return "Play / Pause"
        case .mute: return "Mute Audio"
        case .copy: return "Copy (⌘C)"
        case .paste: return "Paste (⌘V)"
        case .spotlight: return "Spotlight (⌘Space)"
        }
    }
}

struct MouseEngineConfig {
    var reverseVerticalScroll: Bool = true
    var reverseHorizontalScroll: Bool = false
    var scrollLines: Int = 3
    var disableAcceleration: Bool = true
    var pointerSpeed: Double = 0.6875
    var middleButtonAction: MouseButtonAction = .defaultAction
    var backButtonAction: MouseButtonAction = .browserBack
    var forwardButtonAction: MouseButtonAction = .browserForward
}

/// Low-overhead native macOS pointer, scroll, and button engine.
/// Never intercepts `mouseMoved` (0% extra CPU during cursor tracking) —
/// acceleration is applied directly via IOKit HID parameters, while a passive/active
/// CGEventTap handles only discrete scroll wheel ticks and extra mouse buttons.
final class MouseEngine {
    static let shared = MouseEngine()

    private let lock = NSLock()
    private var _config = MouseEngineConfig()
    private var eventTap: CFMachPort?
    private var runLoopSource: CFRunLoopSource?
    private var systemOriginalAccel: Double = 0.6875

    var config: MouseEngineConfig {
        get {
            lock.lock()
            defer { lock.unlock() }
            return _config
        }
        set {
            lock.lock()
            _config = newValue
            lock.unlock()
            applyPointerAcceleration(newValue)
            ensureEventTapState()
        }
    }

    private init() {
        var existing: Double = 0.6875
        if macos_get_mouse_acceleration(&existing), existing >= 0 {
            systemOriginalAccel = existing
        }
    }

    var hasAccessibilityPermission: Bool {
        AXIsProcessTrusted()
    }

    func requestAccessibilityPermission() {
        let opts = [kAXTrustedCheckOptionPrompt.takeUnretainedValue() as String: true] as CFDictionary
        _ = AXIsProcessTrustedWithOptions(opts)
    }

    func openAccessibilitySettings() {
        if let url = URL(string: "x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility") {
            NSWorkspace.shared.open(url)
        }
    }

    func applyPointerAcceleration(_ cfg: MouseEngineConfig) {
        if cfg.disableAcceleration {
            _ = macos_set_mouse_acceleration(-1.0)
        } else {
            _ = macos_set_mouse_acceleration(cfg.pointerSpeed)
        }
    }

    func restoreSystemAcceleration() {
        _ = macos_set_mouse_acceleration(systemOriginalAccel)
    }

    func ensureEventTapState() {
        guard hasAccessibilityPermission else {
            stopEventTap()
            return
        }
        if eventTap == nil {
            startEventTap()
        } else if let tap = eventTap, !CGEvent.tapIsEnabled(tap: tap) {
            CGEvent.tapEnable(tap: tap, enable: true)
        }
    }

    func startEventTap() {
        guard eventTap == nil, hasAccessibilityPermission else { return }

        // Only subscribe to scroll wheel & extra buttons — zero wakeups on mouse movement!
        let mask: CGEventMask =
            (1 << CGEventType.scrollWheel.rawValue) |
            (1 << CGEventType.otherMouseDown.rawValue) |
            (1 << CGEventType.otherMouseUp.rawValue)

        let callback: CGEventTapCallBack = { _, type, event, userInfo in
            guard let userInfo else { return Unmanaged.passUnretained(event) }
            let engine = Unmanaged<MouseEngine>.fromOpaque(userInfo).takeUnretainedValue()
            return engine.handleEvent(type: type, event: event)
        }

        let tap = CGEvent.tapCreate(
            tap: .cghidEventTap,
            place: .headInsertEventTap,
            options: .defaultTap,
            eventsOfInterest: mask,
            callback: callback,
            userInfo: Unmanaged.passUnretained(self).toOpaque()
        ) ?? CGEvent.tapCreate(
            tap: .cgSessionEventTap,
            place: .headInsertEventTap,
            options: .defaultTap,
            eventsOfInterest: mask,
            callback: callback,
            userInfo: Unmanaged.passUnretained(self).toOpaque()
        )

        guard let tap else {
            return
        }

        let source = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, tap, 0)
        CFRunLoopAddSource(CFRunLoopGetMain(), source, .commonModes)
        CGEvent.tapEnable(tap: tap, enable: true)

        self.eventTap = tap
        self.runLoopSource = source
    }

    func stopEventTap() {
        if let tap = eventTap {
            CGEvent.tapEnable(tap: tap, enable: false)
        }
        if let source = runLoopSource {
            CFRunLoopRemoveSource(CFRunLoopGetMain(), source, .commonModes)
        }
        eventTap = nil
        runLoopSource = nil
    }

    private func handleEvent(type: CGEventType, event: CGEvent) -> Unmanaged<CGEvent>? {
        if type == .tapDisabledByTimeout || type == .tapDisabledByUserInput {
            if let tap = eventTap {
                CGEvent.tapEnable(tap: tap, enable: true)
            }
            return Unmanaged.passUnretained(event)
        }

        let cfg = self.config

        if type == .scrollWheel {
            // Leave trackpad / Magic Mouse continuous scroll completely untouched!
            let isContinuous = event.getIntegerValueField(.scrollWheelEventIsContinuous)
            if isContinuous != 0 {
                return Unmanaged.passUnretained(event)
            }

            let rawY = event.getIntegerValueField(.scrollWheelEventDeltaAxis1)
            let rawX = event.getIntegerValueField(.scrollWheelEventDeltaAxis2)

            if rawY != 0 {
                let sign: Int64 = cfg.reverseVerticalScroll ? -1 : 1
                let dir: Int64 = rawY > 0 ? 1 : -1
                let scaledLines = dir * sign * Int64(max(1, min(10, cfg.scrollLines)))
                event.setIntegerValueField(.scrollWheelEventDeltaAxis1, value: scaledLines)
                event.setDoubleValueField(.scrollWheelEventFixedPtDeltaAxis1, value: Double(scaledLines))
                event.setIntegerValueField(.scrollWheelEventPointDeltaAxis1, value: scaledLines * 10)
            }

            if rawX != 0 && cfg.reverseHorizontalScroll {
                let flippedX = -rawX
                event.setIntegerValueField(.scrollWheelEventDeltaAxis2, value: flippedX)
                event.setDoubleValueField(.scrollWheelEventFixedPtDeltaAxis2, value: Double(flippedX))
                event.setIntegerValueField(.scrollWheelEventPointDeltaAxis2, value: flippedX * 10)
            }

            return Unmanaged.passUnretained(event)
        }

        if type == .otherMouseDown || type == .otherMouseUp {
            let buttonNumber = event.getIntegerValueField(.mouseEventButtonNumber)
            let action: MouseButtonAction
            switch buttonNumber {
            case 2: action = cfg.middleButtonAction
            case 3: action = cfg.backButtonAction
            case 4: action = cfg.forwardButtonAction
            default: return Unmanaged.passUnretained(event)
            }

            if action == .defaultAction {
                return Unmanaged.passUnretained(event)
            }

            // Universal Back / Forward (matches LinearMouse):
            // - Apple apps (Safari, Finder, System Settings, Preview), Firefox, Opera, ForkLift -> native macOS NavigationSwipe
            // - Chrome, Brave, Arc, VS Code, Electron, games, etc. -> native Mouse Button 3 (Back) / 4 (Forward)
            if action == .browserBack || action == .browserForward {
                let targetPid = pid_t(event.getIntegerValueField(.eventTargetUnixProcessID))
                let bundleId = (targetPid > 0 ? NSRunningApplication(processIdentifier: targetPid)?.bundleIdentifier : nil)
                    ?? NSWorkspace.shared.frontmostApplication?.bundleIdentifier

                if Self.usesNavigationSwipe(bundleId: bundleId) {
                    if type == .otherMouseDown {
                        let mask: UInt32 = (action == .browserBack) ? 0x04 : 0x08 // swipeLeft / swipeRight
                        DispatchQueue.main.async {
                            self.postNavigationSwipe(directionMask: mask)
                        }
                    }
                    return nil
                } else {
                    let nativeBtn: Int64 = (action == .browserBack) ? 3 : 4
                    event.setIntegerValueField(.mouseEventButtonNumber, value: nativeBtn)
                    return Unmanaged.passUnretained(event)
                }
            }

            // Trigger on mouse down, swallow both down & up so default button doesn't also fire
            if type == .otherMouseDown {
                DispatchQueue.main.async {
                    self.performAction(action)
                }
            }
            return nil
        }

        return Unmanaged.passUnretained(event)
    }

    private static func usesNavigationSwipe(bundleId: String?) -> Bool {
        guard let bundleId else { return false }
        if bundleId.hasPrefix("com.apple.") || bundleId.hasPrefix("com.binarynights.ForkLift") {
            return true
        }
        return bundleId == "org.mozilla.firefox" || bundleId == "com.operasoftware.Opera"
    }

    private func postNavigationSwipe(directionMask: UInt32) {
        guard let gestureType = CGEventType(rawValue: UInt32(NSEvent.EventType.gesture.rawValue)),
              let began = CGEvent(source: nil),
              let ended = CGEvent(source: nil),
              let hidTypeField = CGEventField(rawValue: 110),
              let swipeValueField = CGEventField(rawValue: 115),
              let phaseField = CGEventField(rawValue: 132) else {
            return
        }

        // kIOHIDEventTypeNavigationSwipe = 16; CGSGesturePhase began = 1, ended = 4
        began.type = gestureType
        began.setIntegerValueField(hidTypeField, value: 16)
        began.setIntegerValueField(phaseField, value: 1)
        began.setIntegerValueField(swipeValueField, value: Int64(directionMask))

        ended.type = gestureType
        ended.setIntegerValueField(hidTypeField, value: 16)
        ended.setIntegerValueField(phaseField, value: 4)

        began.post(tap: .cgSessionEventTap)
        ended.post(tap: .cgSessionEventTap)
    }

    private func performAction(_ action: MouseButtonAction) {
        switch action {
        case .defaultAction:
            break
        case .browserBack:
            postNavigationSwipe(directionMask: 0x04)
        case .browserForward:
            postNavigationSwipe(directionMask: 0x08)
        case .missionControl:
            NSWorkspace.shared.open(URL(fileURLWithPath: "/System/Applications/Mission Control.app"))
        case .appExpose:
            postKeyCombo(keyCode: 125, flags: .maskControl) // Ctrl + Down
        case .spaceLeft:
            postKeyCombo(keyCode: 123, flags: .maskControl) // Ctrl + Left
        case .spaceRight:
            postKeyCombo(keyCode: 124, flags: .maskControl) // Ctrl + Right
        case .copy:
            postKeyCombo(keyCode: 8, flags: .maskCommand) // Cmd + C
        case .paste:
            postKeyCombo(keyCode: 9, flags: .maskCommand) // Cmd + V
        case .spotlight:
            postKeyCombo(keyCode: 49, flags: .maskCommand) // Cmd + Space
        case .playPause:
            postMediaKey(16) // NX_KEYTYPE_PLAY
        case .mute:
            postMediaKey(7) // NX_KEYTYPE_MUTE
        }
    }

    private func postKeyCombo(keyCode: CGKeyCode, flags: CGEventFlags) {
        guard let src = CGEventSource(stateID: .hidSystemState),
              let down = CGEvent(keyboardEventSource: src, virtualKey: keyCode, keyDown: true),
              let up = CGEvent(keyboardEventSource: src, virtualKey: keyCode, keyDown: false) else {
            return
        }
        down.flags = flags
        up.flags = flags
        down.post(tap: .cghidEventTap)
        up.post(tap: .cghidEventTap)
    }

    private func postMediaKey(_ keyType: Int32) {
        func send(down: Bool) {
            let flags = NSEvent.ModifierFlags(rawValue: down ? 0xA00 : 0xB00)
            let data1 = Int((keyType << 16) | (down ? 0xA00 : 0xB00))
            if let ev = NSEvent.otherEvent(
                with: .systemDefined,
                location: .zero,
                modifierFlags: flags,
                timestamp: 0,
                windowNumber: 0,
                context: nil,
                subtype: 8,
                data1: data1,
                data2: -1
            ) {
                ev.cgEvent?.post(tap: .cghidEventTap)
            }
        }
        send(down: true)
        send(down: false)
    }
}
