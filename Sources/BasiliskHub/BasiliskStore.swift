import AppKit
import Combine
import Foundation
import IOKit
import IOKit.usb
import RazerHID
import SwiftUI

enum LightingZone: UInt8, CaseIterable, Identifiable {
    case all = 0xFF
    case logo = 0x04
    case scrollWheel = 0x01
    case underglow = 0x05
    case leftStrip = 0x11
    case rightStrip = 0x10

    var id: UInt8 { rawValue }

    var label: String {
        switch self {
        case .all: return "All"
        case .logo: return "Logo"
        case .scrollWheel: return "Wheel"
        case .underglow: return "Underglow"
        case .leftStrip: return "Left"
        case .rightStrip: return "Right"
        }
    }
}

enum LightingMode: Int, CaseIterable, Identifiable {
    case off = 0
    case staticColor = 1
    case spectrum = 2
    case breathingSingle = 3
    case breathingDual = 4
    case breathingRandom = 5
    case reactive = 6
    case wave = 7

    var id: Int { rawValue }

    var label: String {
        switch self {
        case .off: return "Off"
        case .staticColor: return "Static"
        case .spectrum: return "Spectrum"
        case .breathingSingle: return "Breathe"
        case .breathingDual: return "Dual Breath"
        case .breathingRandom: return "Random"
        case .reactive: return "Reactive"
        case .wave: return "Wave"
        }
    }

    var icon: String {
        switch self {
        case .off: return "lightbulb.slash"
        case .staticColor: return "circle.fill"
        case .spectrum: return "rainbow"
        case .breathingSingle: return "lungs"
        case .breathingDual: return "circle.lefthalf.filled"
        case .breathingRandom: return "sparkles"
        case .reactive: return "cursorarrow.click.2"
        case .wave: return "water.waves"
        }
    }

    var needsColor1: Bool {
        switch self {
        case .staticColor, .breathingSingle, .breathingDual, .reactive: return true
        default: return false
        }
    }

    var needsColor2: Bool {
        self == .breathingDual
    }

    var cEffect: RazerLightingEffect {
        RazerLightingEffect(rawValue: UInt32(rawValue))
    }
}

struct RazerDeviceSummary: Identifiable, Equatable {
    let id: UInt16
    let name: String
    let connectionType: RazerConnectionType
    let maxDpi: Int
    let maxPollRate: Int
    let capabilities: UInt32

    var connectionLabel: String {
        switch connectionType {
        case RAZER_CONN_WIRED: return "Wired"
        case RAZER_CONN_WIRELESS: return "Wireless"
        default: return "USB"
        }
    }

    init(cInfo: RazerDeviceInfo) {
        self.id = cInfo.product_id
        self.connectionType = cInfo.connection_type
        self.maxDpi = max(1000, Int(cInfo.max_dpi))
        self.maxPollRate = max(1000, Int(cInfo.max_poll_rate))
        self.capabilities = cInfo.capabilities
        var nameCopy = cInfo.name
        self.name = withUnsafeBytes(of: &nameCopy) { rawBuf in
            let bytes = rawBuf.prefix { $0 != 0 }
            return String(decoding: bytes, as: UTF8.self)
        }
    }
}

struct RGBColor: Codable, Equatable {
    var r: UInt8
    var g: UInt8
    var b: UInt8

    var swiftUIColor: Color {
        Color(red: Double(r) / 255.0, green: Double(g) / 255.0, blue: Double(b) / 255.0)
    }

    init(r: UInt8, g: UInt8, b: UInt8) {
        self.r = r
        self.g = g
        self.b = b
    }

    init(color: Color) {
        let ns = NSColor(color).usingColorSpace(.sRGB) ?? NSColor.white
        self.r = UInt8(max(0, min(255, Int(round(ns.redComponent * 255)))))
        self.g = UInt8(max(0, min(255, Int(round(ns.greenComponent * 255)))))
        self.b = UInt8(max(0, min(255, Int(round(ns.blueComponent * 255)))))
    }
}

@MainActor
final class BasiliskStore: ObservableObject {
    // Hardware identity & capabilities (dynamically populated from C catalog / USB descriptor)
    @Published var connected: Bool = false
    @Published var deviceName: String = "No Razer Mouse"
    @Published var productId: UInt16 = 0
    @Published var maxDpi: Int = 20000
    @Published var maxPollRate: Int = 1000
    @Published var capabilities: UInt32 = 0
    @Published var availableDevices: [RazerDeviceSummary] = []

    // Hardware status
    @Published var connectionType: RazerConnectionType = RAZER_CONN_NONE
    @Published var isSleepingOrUnavailable: Bool = false
    @Published var batteryPercent: Int = -1
    @Published var isCharging: Bool = false
    @Published var firmwareVersion: String = "—"
    @Published var isBusy: Bool = false
    @Published var statusMessage: String? = nil

    // Performance (Sensor)
    @Published var dpiX: Int = 1600
    @Published var dpiY: Int = 1600
    @Published var linkXY: Bool = true
    @Published var dpiStages: [Int] = [800, 1200, 1600, 3200, 6400]
    @Published var stageCount: Int = 5
    @Published var activeStage: Int = 2
    @Published var pollingRate: Int = 1000

    // Lighting
    @Published var selectedZone: LightingZone = .all
    @Published var lightingMode: LightingMode = .staticColor
    @Published var primaryColor: Color = Color(red: 0.06, green: 0.73, blue: 0.51)
    @Published var secondaryColor: Color = Color(red: 0.23, green: 0.51, blue: 0.96)
    @Published var reactiveSpeed: Int = 2 // 1=Fast, 2=Med, 3=Slow, 4=Very Slow
    @Published var waveDirection: Int = 1 // 1=Up/Left, 2=Down/Right
    @Published var brightness: Int = 50

    // Power
    @Published var idleMinutes: Int = 5
    @Published var lowBatteryThreshold: Int = 15
    @Published var autoDimOnLowBattery: Bool = true

    // Feel & Buttons (LinearMouse replacement — works with ANY mouse)
    @Published var reverseVerticalScroll: Bool = true
    @Published var reverseHorizontalScroll: Bool = false
    @Published var scrollLines: Int = 3
    @Published var disableAcceleration: Bool = true
    @Published var pointerSpeed: Double = 0.6875
    @Published var backButtonAction: MouseButtonAction = .browserBack
    @Published var forwardButtonAction: MouseButtonAction = .browserForward
    @Published var middleButtonAction: MouseButtonAction = .defaultAction
    @Published var hasAccessibility: Bool = false

    // App Preferences
    @Published var showBatteryInMenuBar: Bool = true
    @Published var showDpiHudToast: Bool = false
    @Published var launchAtLogin: Bool = false

    let catalogModelCount: Int = Int(razer_catalog_count())

    private let usbQueue = DispatchQueue(label: "com.basiliskhub.usb", qos: .utility)
    private var pollTimer: Timer?
    private var liveDpiTimer: Timer?
    private var isPopoverOpen: Bool = false
    private var isScreenAsleep: Bool = false
    private var dpiPollInFlight: Bool = false
    private var lastLocalDpiWrite: Date = .distantPast
    private var dpiWorkItem: DispatchWorkItem?
    private var brightnessWorkItem: DispatchWorkItem?
    private var lightingWorkItem: DispatchWorkItem?
    private var idleWorkItem: DispatchWorkItem?
    private var lowBattWorkItem: DispatchWorkItem?
    private var lowBattDimApplied: Bool = false

    // IOKit hotplug notification objects
    private var notifyPort: IONotificationPortRef?
    private var addedIter: io_iterator_t = 0
    private var removedIter: io_iterator_t = 0

    private let defaults = UserDefaults.standard
    private let launchAgentURL = FileManager.default.homeDirectoryForCurrentUser
        .appendingPathComponent("Library/LaunchAgents/com.basiliskhub.app.plist")

    init() {
        loadPreferences()
        hasAccessibility = MouseEngine.shared.hasAccessibilityPermission
        launchAtLogin = FileManager.default.fileExists(atPath: launchAgentURL.path)
        syncMouseEngine()
        setupSleepWakeObservers()
        setupUSBHotplugNotifications()
        refreshFullState()
        startPollingTimer()
        updateLiveDpiTimer()
    }

    deinit {
        pollTimer?.invalidate()
        liveDpiTimer?.invalidate()
        if addedIter != 0 { IOObjectRelease(addedIter) }
        if removedIter != 0 { IOObjectRelease(removedIter) }
        if let port = notifyPort { IONotificationPortDestroy(port) }
    }

    // MARK: - Dynamic Capabilities

    var hasBattery: Bool { (capabilities & UInt32(RAZER_CAP_BATTERY)) != 0 }
    var hasCharging: Bool { (capabilities & UInt32(RAZER_CAP_CHARGING)) != 0 }
    var hasIdleTime: Bool { (capabilities & UInt32(RAZER_CAP_IDLE_TIME)) != 0 }
    var hasLowBatteryThreshold: Bool { (capabilities & UInt32(RAZER_CAP_LOW_BATT)) != 0 }
    var hasPowerControls: Bool { hasIdleTime || hasLowBatteryThreshold }
    var hasDpiStages: Bool { (capabilities & UInt32(RAZER_CAP_DPI_STAGES)) != 0 }
    var hasPollV2: Bool { (capabilities & UInt32(RAZER_CAP_POLL_V2)) != 0 }
    var hasWave: Bool { (capabilities & UInt32(RAZER_CAP_LED_WAVE)) != 0 }

    var supportedLedZones: [LightingZone] {
        var zones: [LightingZone] = []
        if (capabilities & UInt32(RAZER_CAP_LED_LOGO)) != 0 { zones.append(.logo) }
        if (capabilities & UInt32(RAZER_CAP_LED_SCROLL)) != 0 { zones.append(.scrollWheel) }
        if (capabilities & UInt32(RAZER_CAP_LED_BACKLIGHT)) != 0 { zones.append(.underglow) }
        if (capabilities & UInt32(RAZER_CAP_LED_LEFT)) != 0 { zones.append(.leftStrip) }
        if (capabilities & UInt32(RAZER_CAP_LED_RIGHT)) != 0 { zones.append(.rightStrip) }
        if zones.count >= 2 {
            zones.insert(.all, at: 0)
        }
        return zones
    }

    var hasLighting: Bool { !supportedLedZones.isEmpty }

    var supportedLightingModes: [LightingMode] {
        hasWave ? LightingMode.allCases : LightingMode.allCases.filter { $0 != .wave }
    }

    var supportedPollingRates: [Int] {
        if hasPollV2 {
            return [125, 500, 1000, 2000, 4000, 8000].filter { $0 <= maxPollRate }
        }
        return [125, 500, 1000]
    }

    var displayHeaderTitle: String {
        connected ? deviceName : "Standard Mouse Mode"
    }

    var formattedUsbId: String {
        guard connected, productId != 0 else { return "—" }
        return String(format: "1532:%04X", productId)
    }

    var connectionBadgeText: String {
        if !connected { return "Generic macOS Mouse · Feel active" }
        if isSleepingOrUnavailable { return "Wireless · Asleep" }
        switch connectionType {
        case RAZER_CONN_WIRED: return "Wired USB"
        case RAZER_CONN_WIRELESS: return "2.4 GHz Wireless"
        default: return "Disconnected"
        }
    }

    var menuBarBatteryTitle: String {
        guard showBatteryInMenuBar, connected, hasBattery, batteryPercent >= 0 else { return "" }
        return "\(batteryPercent)%"
    }

    // MARK: - Device Selection

    func selectDevice(pid: UInt16) {
        usbQueue.async {
            razer_set_preferred_pid(pid)
        }
        refreshFullState()
    }

    // MARK: - Persistence

    private func loadPreferences() {
        if defaults.object(forKey: "reverseVerticalScroll") != nil {
            reverseVerticalScroll = defaults.bool(forKey: "reverseVerticalScroll")
        }
        reverseHorizontalScroll = defaults.bool(forKey: "reverseHorizontalScroll")
        let savedScroll = defaults.integer(forKey: "scrollLines")
        if savedScroll >= 1 && savedScroll <= 10 { scrollLines = savedScroll }
        if defaults.object(forKey: "disableAcceleration") != nil {
            disableAcceleration = defaults.bool(forKey: "disableAcceleration")
        }
        let savedSpeed = defaults.double(forKey: "pointerSpeed")
        if savedSpeed > 0.05 && savedSpeed <= 3.0 { pointerSpeed = savedSpeed }
        if let raw = defaults.string(forKey: "backButtonAction"), let act = MouseButtonAction(rawValue: raw) {
            backButtonAction = act
        }
        if let raw = defaults.string(forKey: "forwardButtonAction"), let act = MouseButtonAction(rawValue: raw) {
            forwardButtonAction = act
        }
        if let raw = defaults.string(forKey: "middleButtonAction"), let act = MouseButtonAction(rawValue: raw) {
            middleButtonAction = act
        }
        if defaults.object(forKey: "showBatteryInMenuBar") != nil {
            showBatteryInMenuBar = defaults.bool(forKey: "showBatteryInMenuBar")
        }
        showDpiHudToast = defaults.bool(forKey: "showDpiHudToast")
        if defaults.object(forKey: "autoDimOnLowBattery") != nil {
            autoDimOnLowBattery = defaults.bool(forKey: "autoDimOnLowBattery")
        }
        if defaults.object(forKey: "lightingMode") != nil,
           let mode = LightingMode(rawValue: defaults.integer(forKey: "lightingMode")) {
            lightingMode = mode
        }
        if let data = defaults.data(forKey: "primaryColor"),
           let rgb = try? JSONDecoder().decode(RGBColor.self, from: data) {
            primaryColor = rgb.swiftUIColor
        }
        if let data = defaults.data(forKey: "secondaryColor"),
           let rgb = try? JSONDecoder().decode(RGBColor.self, from: data) {
            secondaryColor = rgb.swiftUIColor
        }
    }

    func savePreferences() {
        defaults.set(reverseVerticalScroll, forKey: "reverseVerticalScroll")
        defaults.set(reverseHorizontalScroll, forKey: "reverseHorizontalScroll")
        defaults.set(scrollLines, forKey: "scrollLines")
        defaults.set(disableAcceleration, forKey: "disableAcceleration")
        defaults.set(pointerSpeed, forKey: "pointerSpeed")
        defaults.set(backButtonAction.rawValue, forKey: "backButtonAction")
        defaults.set(forwardButtonAction.rawValue, forKey: "forwardButtonAction")
        defaults.set(middleButtonAction.rawValue, forKey: "middleButtonAction")
        defaults.set(showBatteryInMenuBar, forKey: "showBatteryInMenuBar")
        defaults.set(showDpiHudToast, forKey: "showDpiHudToast")
        defaults.set(autoDimOnLowBattery, forKey: "autoDimOnLowBattery")
        defaults.set(lightingMode.rawValue, forKey: "lightingMode")
        if let data = try? JSONEncoder().encode(RGBColor(color: primaryColor)) {
            defaults.set(data, forKey: "primaryColor")
        }
        if let data = try? JSONEncoder().encode(RGBColor(color: secondaryColor)) {
            defaults.set(data, forKey: "secondaryColor")
        }
    }

    func syncMouseEngine() {
        hasAccessibility = MouseEngine.shared.hasAccessibilityPermission
        MouseEngine.shared.config = MouseEngineConfig(
            reverseVerticalScroll: reverseVerticalScroll,
            reverseHorizontalScroll: reverseHorizontalScroll,
            scrollLines: scrollLines,
            disableAcceleration: disableAcceleration,
            pointerSpeed: pointerSpeed,
            middleButtonAction: middleButtonAction,
            backButtonAction: backButtonAction,
            forwardButtonAction: forwardButtonAction
        )
        savePreferences()
    }

    // MARK: - Sleep/Wake & Low-Idle Timer

    private func setupSleepWakeObservers() {
        let nc = NSWorkspace.shared.notificationCenter
        nc.addObserver(forName: NSWorkspace.screensDidSleepNotification, object: nil, queue: .main) { [weak self] _ in
            Task { @MainActor in
                self?.isScreenAsleep = true
                self?.stopPollingTimer()
                self?.updateLiveDpiTimer()
            }
        }
        nc.addObserver(forName: NSWorkspace.willSleepNotification, object: nil, queue: .main) { [weak self] _ in
            Task { @MainActor in
                self?.isScreenAsleep = true
                self?.stopPollingTimer()
                self?.updateLiveDpiTimer()
            }
        }
        nc.addObserver(forName: NSWorkspace.screensDidWakeNotification, object: nil, queue: .main) { [weak self] _ in
            Task { @MainActor in
                self?.isScreenAsleep = false
                self?.startPollingTimer()
                self?.updateLiveDpiTimer()
                self?.refreshBatteryOnly()
            }
        }
        nc.addObserver(forName: NSWorkspace.didWakeNotification, object: nil, queue: .main) { [weak self] _ in
            Task { @MainActor in
                self?.isScreenAsleep = false
                self?.startPollingTimer()
                self?.updateLiveDpiTimer()
                DispatchQueue.main.asyncAfter(deadline: .now() + 2.0) {
                    self?.refreshFullState()
                }
            }
        }
    }

    func setPopoverVisible(_ visible: Bool) {
        isPopoverOpen = visible
        updateLiveDpiTimer()
        if visible && connected {
            refreshDPIFast(showToastOnChange: false)
        }
    }

    func setShowDpiHudToast(_ enabled: Bool) {
        showDpiHudToast = enabled
        savePreferences()
        updateLiveDpiTimer()
    }

    private func updateLiveDpiTimer() {
        liveDpiTimer?.invalidate()
        liveDpiTimer = nil

        guard !isScreenAsleep else { return }
        // Fast 0.35s sync ONLY while popover is open; optional 0.6s HUD watcher if enabled by user.
        // When popover is closed and HUD toast is off -> ZERO timer wakeups (0.0% idle CPU).
        let interval: TimeInterval?
        if isPopoverOpen {
            interval = 0.35
        } else if showDpiHudToast {
            interval = 0.60
        } else {
            interval = nil
        }

        guard let interval else { return }
        let timer = Timer(timeInterval: interval, repeats: true) { [weak self] _ in
            Task { @MainActor in
                guard let self else { return }
                if self.isPopoverOpen {
                    let trusted = MouseEngine.shared.hasAccessibilityPermission
                    if trusted != self.hasAccessibility {
                        self.hasAccessibility = trusted
                        if trusted {
                            MouseEngine.shared.ensureEventTapState()
                            self.flashStatus("Accessibility enabled")
                        }
                    }
                }
                guard self.connected, !self.isSleepingOrUnavailable else { return }
                self.refreshDPIFast(showToastOnChange: !self.isPopoverOpen && self.showDpiHudToast)
            }
        }
        timer.tolerance = interval * 0.2
        RunLoop.main.add(timer, forMode: .common)
        liveDpiTimer = timer
    }

    func refreshDPIFast(showToastOnChange: Bool) {
        if Date().timeIntervalSince(lastLocalDpiWrite) < 0.9 || dpiPollInFlight {
            return
        }
        dpiPollInFlight = true
        usbQueue.async { [weak self] in
            var dx: UInt16 = 0
            var dy: UInt16 = 0
            var active: UInt8 = 0
            var count: UInt8 = 0
            var stages: [UInt16] = [0, 0, 0, 0, 0]
            let ok = stages.withUnsafeMutableBufferPointer { buf in
                razer_read_dpi_fast(&dx, &dy, &active, &count, buf.baseAddress)
            }
            DispatchQueue.main.async {
                guard let self else { return }
                self.dpiPollInFlight = false
                guard ok, dx >= 100, Date().timeIntervalSince(self.lastLocalDpiWrite) >= 0.9 else { return }

                let newX = Int(dx)
                let newY = Int(dy >= 100 ? dy : dx)
                let changedDpi = (newX != self.dpiX || newY != self.dpiY)

                if count >= 1 && count <= 5 {
                    self.stageCount = Int(count)
                    let parsed = stages.map { $0 >= 100 ? Int($0) : 1600 }
                    if parsed[0] >= 100 {
                        self.dpiStages = parsed
                    }
                    let reportedStage = min(Int(active), Int(count) - 1)
                    if self.dpiStages[reportedStage] == newX {
                        self.activeStage = reportedStage
                    } else if let idx = self.dpiStages.prefix(Int(count)).firstIndex(of: newX) {
                        self.activeStage = idx
                    } else {
                        self.activeStage = reportedStage
                    }
                } else if let idx = self.dpiStages.prefix(self.stageCount).firstIndex(of: newX) {
                    self.activeStage = idx
                }

                if changedDpi {
                    self.dpiX = newX
                    self.dpiY = newY
                    self.linkXY = (newX == newY)
                    if showToastOnChange {
                        DpiHudController.shared.show(dpi: newX, stage: self.activeStage, stageCount: self.stageCount)
                    }
                }
            }
        }
    }

    private func startPollingTimer() {
        pollTimer?.invalidate()
        // Gentle 60-second battery poll — practically 0% idle CPU
        let timer = Timer(timeInterval: 60.0, repeats: true) { [weak self] _ in
            Task { @MainActor in
                self?.refreshBatteryOnly()
                self?.hasAccessibility = MouseEngine.shared.hasAccessibilityPermission
                if self?.hasAccessibility == true {
                    MouseEngine.shared.ensureEventTapState()
                }
            }
        }
        timer.tolerance = 10.0
        RunLoop.main.add(timer, forMode: .common)
        pollTimer = timer
    }

    private func stopPollingTimer() {
        pollTimer?.invalidate()
        pollTimer = nil
    }

    // MARK: - USB Hotplug Notifications

    private func setupUSBHotplugNotifications() {
        guard let port = IONotificationPortCreate(kIOMainPortDefault) else { return }
        notifyPort = port
        let runLoopSource = IONotificationPortGetRunLoopSource(port).takeUnretainedValue()
        CFRunLoopAddSource(CFRunLoopGetMain(), runLoopSource, .defaultMode)

        let makeMatching: () -> CFMutableDictionary? = {
            IOServiceMatching(kIOUSBDeviceClassName)
        }

        let callback: IOServiceMatchingCallback = { refcon, iterator in
            while case let obj = IOIteratorNext(iterator), obj != 0 {
                IOObjectRelease(obj)
            }
            guard let refcon else { return }
            let store = Unmanaged<BasiliskStore>.fromOpaque(refcon).takeUnretainedValue()
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.8) {
                store.refreshFullState()
            }
        }

        let selfPtr = Unmanaged.passUnretained(self).toOpaque()
        if let m1 = makeMatching() {
            IOServiceAddMatchingNotification(port, kIOMatchedNotification, m1, callback, selfPtr, &addedIter)
            while case let obj = IOIteratorNext(addedIter), obj != 0 { IOObjectRelease(obj) }
        }
        if let m2 = makeMatching() {
            IOServiceAddMatchingNotification(port, kIOTerminatedNotification, m2, callback, selfPtr, &removedIter)
            while case let obj = IOIteratorNext(removedIter), obj != 0 { IOObjectRelease(obj) }
        }
    }

    // MARK: - Hardware Reads

    func refreshFullState() {
        isBusy = true
        usbQueue.async { [weak self] in
            var devList = Array(repeating: RazerDeviceInfo(), count: 8)
            let devCount = devList.withUnsafeMutableBufferPointer { buf in
                razer_list_devices(buf.baseAddress, Int32(buf.count))
            }
            let summaries = (0..<Int(max(0, devCount))).map { RazerDeviceSummary(cInfo: devList[$0]) }

            var st = RazerDeviceState()
            let ok = razer_read_state(&st)
            let activeSummary = st.connected ? RazerDeviceSummary(cInfo: st.info) : nil

            DispatchQueue.main.async {
                guard let self else { return }
                self.isBusy = false
                self.availableDevices = summaries

                guard ok, st.connected, let summary = activeSummary else {
                    self.connected = false
                    self.deviceName = "No Razer Mouse"
                    self.productId = 0
                    self.capabilities = 0
                    self.connectionType = RAZER_CONN_NONE
                    self.batteryPercent = -1
                    self.isCharging = false
                    self.firmwareVersion = "—"
                    self.isSleepingOrUnavailable = false
                    return
                }

                self.connected = true
                self.deviceName = summary.name
                self.productId = summary.id
                self.maxDpi = summary.maxDpi
                self.maxPollRate = summary.maxPollRate
                self.capabilities = summary.capabilities
                self.connectionType = summary.connectionType
                self.batteryPercent = Int(st.battery_percent)
                self.isCharging = st.is_charging
                self.isSleepingOrUnavailable = (
                    st.dpi_x == 0 &&
                    (self.hasBattery ? st.battery_percent < 0 : (st.fw_major == 0 && st.fw_minor == 0))
                )

                // Reconcile selected LED zone & effect with newly detected mouse capabilities
                let zones = self.supportedLedZones
                if !zones.isEmpty && !zones.contains(self.selectedZone) {
                    self.selectedZone = zones[0]
                }
                if !self.hasWave && self.lightingMode == .wave {
                    self.lightingMode = .spectrum
                }

                if st.fw_major > 0 || st.fw_minor > 0 {
                    self.firmwareVersion = "v\(st.fw_major).\(String(format: "%02d", st.fw_minor))"
                } else {
                    self.firmwareVersion = "—"
                }

                let upperDpi = max(self.maxDpi, 35000)
                if st.dpi_x >= 100 && Int(st.dpi_x) <= upperDpi {
                    self.dpiX = Int(st.dpi_x)
                    self.dpiY = Int(st.dpi_y >= 100 ? st.dpi_y : st.dpi_x)
                    self.linkXY = (self.dpiX == self.dpiY)
                }
                if st.stage_count >= 1 && st.stage_count <= 5 {
                    self.stageCount = Int(st.stage_count)
                    self.activeStage = min(Int(st.active_stage), Int(st.stage_count) - 1)
                    let tuple = st.stage_dpi_x
                    let arr = [Int(tuple.0), Int(tuple.1), Int(tuple.2), Int(tuple.3), Int(tuple.4)]
                    if arr[0] >= 100 {
                        self.dpiStages = arr.map { $0 >= 100 ? $0 : 1600 }
                    }
                }
                let validRates = [125, 500, 1000, 2000, 4000, 8000]
                if validRates.contains(Int(st.polling_rate)) {
                    self.pollingRate = Int(st.polling_rate)
                }
                if st.idle_seconds >= 60 && st.idle_seconds <= 900 {
                    self.idleMinutes = max(1, min(15, Int(round(Double(st.idle_seconds) / 60.0))))
                }
                if st.low_battery_percent >= 5 && st.low_battery_percent <= 25 {
                    self.lowBatteryThreshold = Int(st.low_battery_percent)
                }
                let br = self.zoneBrightnessFromState(st)
                if br >= 0 { self.brightness = br }
                self.checkAutoLowBatteryDim()
            }
        }
    }

    private func zoneBrightnessFromState(_ st: RazerDeviceState) -> Int {
        switch selectedZone {
        case .scrollWheel: return Int(st.brightness_scroll)
        case .logo: return Int(st.brightness_logo)
        case .underglow: return Int(st.brightness_backlight)
        case .leftStrip: return Int(st.brightness_left)
        case .rightStrip: return Int(st.brightness_right)
        case .all:
            let vals = [
                Int(st.brightness_logo),
                Int(st.brightness_scroll),
                Int(st.brightness_backlight),
                Int(st.brightness_left),
                Int(st.brightness_right)
            ].filter { $0 >= 0 }
            return vals.first ?? -1
        }
    }

    func refreshBatteryOnly() {
        usbQueue.async { [weak self] in
            var pct: Int32 = -1
            var chg: Bool = false
            var conn: RazerConnectionType = RAZER_CONN_NONE
            let ok = razer_read_battery(&pct, &chg, &conn)
            DispatchQueue.main.async {
                guard let self else { return }
                if conn == RAZER_CONN_NONE {
                    self.connected = false
                    self.connectionType = RAZER_CONN_NONE
                    self.batteryPercent = -1
                    self.isCharging = false
                    self.isSleepingOrUnavailable = false
                } else {
                    if !self.connected {
                        self.refreshFullState()
                        return
                    }
                    self.connectionType = conn
                    self.isSleepingOrUnavailable = !ok
                    if ok {
                        self.batteryPercent = Int(pct)
                        self.isCharging = chg
                        self.checkAutoLowBatteryDim()
                    }
                }
            }
        }
    }

    private func checkAutoLowBatteryDim() {
        guard autoDimOnLowBattery, connected, hasBattery, hasLighting, !isCharging, batteryPercent > 0 else {
            if isCharging || batteryPercent > lowBatteryThreshold {
                lowBattDimApplied = false
            }
            return
        }
        if batteryPercent <= lowBatteryThreshold && !lowBattDimApplied {
            lowBattDimApplied = true
            usbQueue.async {
                _ = razer_set_effect(0xFF, RAZER_EFFECT_OFF, 0, 0, 0, 0, 0, 0, 1)
            }
        }
    }

    // MARK: - Hardware Writes (Debounced)

    func applyDPI() {
        lastLocalDpiWrite = Date()
        let limit = max(1000, maxDpi)
        let x = UInt16(max(100, min(limit, dpiX)))
        let y = UInt16(max(100, min(limit, linkXY ? dpiX : dpiY)))
        if activeStage < dpiStages.count {
            dpiStages[activeStage] = Int(x)
        }
        dpiWorkItem?.cancel()
        let work = DispatchWorkItem { [weak self] in
            let ok = razer_set_dpi(x, y)
            DispatchQueue.main.async {
                self?.lastLocalDpiWrite = Date()
                if ok { self?.flashStatus("DPI set to \(x)\(x == y ? "" : " × \(y)")") }
            }
        }
        dpiWorkItem = work
        usbQueue.asyncAfter(deadline: .now() + 0.12, execute: work)
    }

    func selectDPIStage(_ index: Int) {
        guard index >= 0 && index < stageCount else { return }
        lastLocalDpiWrite = Date()
        activeStage = index
        let target = min(max(100, dpiStages[index]), max(1000, maxDpi))
        dpiX = target
        if linkXY { dpiY = target }
        saveDPIStagesToHardware()
    }

    func saveDPIStagesToHardware() {
        lastLocalDpiWrite = Date()
        let limit = max(1000, maxDpi)
        let count = UInt8(max(1, min(5, stageCount)))
        let active = UInt8(max(0, min(Int(count) - 1, activeStage)))
        let xs = (0..<5).map { UInt16(max(100, min(limit, dpiStages[$0]))) }
        let ys = xs
        usbQueue.async { [weak self] in
            let ok = xs.withUnsafeBufferPointer { xBuf in
                ys.withUnsafeBufferPointer { yBuf in
                    razer_set_dpi_stages(count, active, xBuf.baseAddress, yBuf.baseAddress)
                }
            }
            DispatchQueue.main.async {
                self?.lastLocalDpiWrite = Date()
                if ok { self?.flashStatus("Saved \(count) DPI stages to mouse") }
            }
        }
    }

    func applyPollingRate(_ hz: Int) {
        pollingRate = hz
        usbQueue.async { [weak self] in
            let ok = razer_set_polling_rate(UInt16(hz))
            DispatchQueue.main.async {
                if ok { self?.flashStatus("Polling rate: \(hz) Hz") }
            }
        }
    }

    func applyBrightness() {
        let zone = selectedZone.rawValue
        let pct = UInt8(max(0, min(100, brightness)))
        brightnessWorkItem?.cancel()
        let work = DispatchWorkItem {
            _ = razer_set_brightness(zone, pct)
        }
        brightnessWorkItem = work
        usbQueue.asyncAfter(deadline: .now() + 0.12, execute: work)
    }

    func applyLighting() {
        savePreferences()
        let zone = selectedZone.rawValue
        let effect = lightingMode.cEffect
        let c1 = RGBColor(color: primaryColor)
        let c2 = RGBColor(color: secondaryColor)
        let param = UInt8(lightingMode == .wave ? waveDirection : reactiveSpeed)

        lightingWorkItem?.cancel()
        let work = DispatchWorkItem { [weak self] in
            let ok = razer_set_effect(zone, effect, c1.r, c1.g, c1.b, c2.r, c2.g, c2.b, param)
            DispatchQueue.main.async {
                if ok { self?.flashStatus("Lighting updated") }
            }
        }
        lightingWorkItem = work
        usbQueue.asyncAfter(deadline: .now() + 0.10, execute: work)
    }

    func applyIdleTime() {
        let secs = UInt16(max(60, min(900, idleMinutes * 60)))
        idleWorkItem?.cancel()
        let work = DispatchWorkItem { [weak self] in
            let ok = razer_set_idle_time(secs)
            DispatchQueue.main.async {
                if ok { self?.flashStatus("Auto-sleep: \(secs / 60) min") }
            }
        }
        idleWorkItem = work
        usbQueue.asyncAfter(deadline: .now() + 0.15, execute: work)
    }

    func applyLowBatteryThreshold() {
        let pct = UInt8(max(5, min(25, lowBatteryThreshold)))
        lowBattWorkItem?.cancel()
        let work = DispatchWorkItem { [weak self] in
            let ok = razer_set_low_battery_threshold(pct)
            DispatchQueue.main.async {
                if ok { self?.flashStatus("Low-power alert: \(pct)%") }
            }
        }
        lowBattWorkItem = work
        usbQueue.asyncAfter(deadline: .now() + 0.15, execute: work)
    }

    // MARK: - Launch at Login (Standard macOS LaunchAgent)

    func setLaunchAtLogin(_ enabled: Bool) {
        launchAtLogin = enabled
        let fm = FileManager.default
        let dir = launchAgentURL.deletingLastPathComponent()
        if enabled {
            try? fm.createDirectory(at: dir, withIntermediateDirectories: true)
            let execPath = Bundle.main.executablePath ?? "/Applications/BasiliskHub.app/Contents/MacOS/BasiliskHub"
            let plist: [String: Any] = [
                "Label": "com.basiliskhub.app",
                "ProgramArguments": [execPath],
                "RunAtLoad": true,
                "KeepAlive": false
            ]
            if let data = try? PropertyListSerialization.data(fromPropertyList: plist, format: .xml, options: 0) {
                try? data.write(to: launchAgentURL)
            }
            flashStatus("Enabled Launch at Login")
        } else {
            try? fm.removeItem(at: launchAgentURL)
            flashStatus("Disabled Launch at Login")
        }
    }

    private func flashStatus(_ msg: String) {
        statusMessage = msg
        DispatchQueue.main.asyncAfter(deadline: .now() + 2.2) { [weak self] in
            if self?.statusMessage == msg {
                self?.statusMessage = nil
            }
        }
    }
}
