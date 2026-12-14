import AppKit
import RazerHID
import SwiftUI

enum HubTab: String, CaseIterable, Identifiable {
    case sensor = "Sensor"
    case lighting = "Lighting"
    case feel = "Feel"
    case power = "Power"

    var id: String { rawValue }

    var icon: String {
        switch self {
        case .sensor: return "dial.medium"
        case .lighting: return "sparkles"
        case .feel: return "computermouse"
        case .power: return "bolt.fill"
        }
    }
}

struct ContentView: View {
    @ObservedObject var store: BasiliskStore
    @State private var selectedTab: HubTab = .sensor

    private let accent = Color(red: 0.08, green: 0.72, blue: 0.51) // Subtle calm emerald

    var body: some View {
        VStack(spacing: 0) {
            headerBar
            Divider().opacity(0.45)
            tabBar
                .padding(.horizontal, 14)
                .padding(.top, 10)
                .padding(.bottom, 6)

            ScrollView(.vertical, showsIndicators: false) {
                VStack(spacing: 12) {
                    switch selectedTab {
                    case .sensor: sensorView
                    case .lighting: lightingView
                    case .feel: feelView
                    case .power: powerView
                    }
                }
                .padding(.horizontal, 14)
                .padding(.vertical, 8)
            }

            Divider().opacity(0.45)
            footerBar
        }
        .frame(width: 376, height: 525)
        .background(.ultraThinMaterial)
    }

    // MARK: - Header

    private var headerBar: some View {
        HStack(spacing: 10) {
            ZStack {
                RoundedRectangle(cornerRadius: 9, style: .continuous)
                    .fill(store.connected ? accent.opacity(0.16) : Color.secondary.opacity(0.12))
                    .frame(width: 34, height: 34)
                Image(systemName: "computermouse.fill")
                    .font(.system(size: 16, weight: .medium))
                    .foregroundStyle(store.connected ? accent : .secondary)
            }

            VStack(alignment: .leading, spacing: 2) {
                if store.availableDevices.count > 1 {
                    Menu {
                        ForEach(store.availableDevices) { dev in
                            Button {
                                store.selectDevice(pid: dev.id)
                            } label: {
                                let mark = (dev.id == store.productId) ? "✓ " : ""
                                Text("\(mark)\(dev.name) (\(dev.connectionLabel))")
                            }
                        }
                    } label: {
                        HStack(spacing: 4) {
                            Text(store.displayHeaderTitle)
                                .font(.system(size: 13.5, weight: .semibold))
                                .lineLimit(1)
                                .truncationMode(.tail)
                            Image(systemName: "chevron.up.chevron.down")
                                .font(.system(size: 9, weight: .semibold))
                                .foregroundStyle(.secondary)
                        }
                    }
                    .menuStyle(.borderlessButton)
                    .fixedSize(horizontal: false, vertical: true)
                } else {
                    Text(store.displayHeaderTitle)
                        .font(.system(size: 13.5, weight: .semibold))
                        .lineLimit(1)
                        .truncationMode(.tail)
                }

                HStack(spacing: 5) {
                    Circle()
                        .fill(headerStatusDotColor)
                        .frame(width: 6, height: 6)
                    Text(store.connectionBadgeText)
                        .font(.system(size: 11))
                        .foregroundStyle(.secondary)
                        .lineLimit(1)
                }
            }

            Spacer(minLength: 4)

            if store.connected && store.hasBattery && store.batteryPercent >= 0 {
                HStack(spacing: 4) {
                    Image(systemName: batteryIconName)
                        .font(.system(size: 12, weight: .medium))
                        .foregroundStyle(batteryTint)
                    Text("\(store.batteryPercent)%")
                        .font(.system(size: 11.5, weight: .semibold, design: .rounded))
                        .monospacedDigit()
                }
                .padding(.horizontal, 8)
                .padding(.vertical, 4)
                .background(
                    Capsule().fill(Color.primary.opacity(0.06))
                )
            }

            Button {
                store.refreshFullState()
            } label: {
                Image(systemName: "arrow.clockwise")
                    .font(.system(size: 11.5, weight: .medium))
                    .rotationEffect(.degrees(store.isBusy ? 360 : 0))
                    .animation(store.isBusy ? .linear(duration: 0.7).repeatForever(autoreverses: false) : .default, value: store.isBusy)
            }
            .buttonStyle(.plain)
            .foregroundStyle(.secondary)
            .help("Refresh hardware state")
        }
        .padding(.horizontal, 14)
        .padding(.vertical, 12)
    }

    private var headerStatusDotColor: Color {
        if !store.connected { return .secondary.opacity(0.6) }
        return store.isSleepingOrUnavailable ? .orange : accent
    }

    private var batteryIconName: String {
        if store.isCharging { return "battery.100.bolt" }
        switch store.batteryPercent {
        case 76...100: return "battery.100"
        case 51...75: return "battery.75"
        case 26...50: return "battery.50"
        case 11...25: return "battery.25"
        default: return "battery.0"
        }
    }

    private var batteryTint: Color {
        if store.isCharging { return accent }
        if store.batteryPercent <= store.lowBatteryThreshold { return .red }
        if store.batteryPercent <= 35 { return .orange }
        return accent
    }

    // MARK: - Minimalistic Tab Bar

    private var tabBar: some View {
        HStack(spacing: 4) {
            ForEach(HubTab.allCases) { tab in
                let active = (selectedTab == tab)
                Button {
                    withAnimation(.easeInOut(duration: 0.14)) {
                        selectedTab = tab
                    }
                } label: {
                    HStack(spacing: 5) {
                        Image(systemName: tab.icon)
                            .font(.system(size: 10.5, weight: .medium))
                        Text(tab.rawValue)
                            .font(.system(size: 11.5, weight: active ? .semibold : .medium))
                    }
                    .frame(maxWidth: .infinity)
                    .padding(.vertical, 6)
                    .background(
                        RoundedRectangle(cornerRadius: 7, style: .continuous)
                            .fill(active ? Color.primary.opacity(0.11) : Color.clear)
                    )
                    .foregroundStyle(active ? .primary : .secondary)
                }
                .buttonStyle(.plain)
            }
        }
        .padding(3)
        .background(
            RoundedRectangle(cornerRadius: 9, style: .continuous)
                .fill(Color.primary.opacity(0.05))
        )
    }

    // MARK: - 1. Sensor Tab (DPI, Stages, Polling, Pointer Accel)

    private var sensorView: some View {
        VStack(spacing: 12) {
            if !store.connected {
                emptyStateCard(
                    icon: "cable.connector.horizontal",
                    title: "No Razer Mouse Detected",
                    subtitle: "Connect any supported Razer mouse (USB or 2.4 GHz dongle) for hardware DPI, stages, and polling rate. Pointer tracking, scroll & button remapping below work with any mouse."
                )
            } else {
                let dpiCeiling = Double(max(1000, store.maxDpi))
                sectionCard(title: "Sensitivity (DPI)", trailing: "\(store.dpiX)\(store.linkXY ? "" : " × \(store.dpiY)")") {
                    VStack(spacing: 10) {
                        Slider(
                            value: Binding(
                                get: { Double(min(store.dpiX, store.maxDpi)) },
                                set: { val in
                                    let snapped = Int((val / 50.0).rounded()) * 50
                                    store.dpiX = snapped
                                    if store.linkXY { store.dpiY = snapped }
                                    store.applyDPI()
                                }
                            ),
                            in: 100...dpiCeiling,
                            step: 50
                        )
                        .tint(accent)

                        if !store.linkXY {
                            HStack {
                                Text("Y-Axis")
                                    .font(.system(size: 11))
                                    .foregroundStyle(.secondary)
                                Slider(
                                    value: Binding(
                                        get: { Double(min(store.dpiY, store.maxDpi)) },
                                        set: { val in
                                            store.dpiY = Int((val / 50.0).rounded()) * 50
                                            store.applyDPI()
                                        }
                                    ),
                                    in: 100...dpiCeiling,
                                    step: 50
                                )
                                .tint(accent)
                                Text("\(store.dpiY)")
                                    .font(.system(size: 11, design: .rounded))
                                    .monospacedDigit()
                                    .frame(width: 44, alignment: .trailing)
                            }
                        }

                        HStack {
                            Toggle("Link X / Y Axes", isOn: $store.linkXY)
                                .toggleStyle(.switch)
                                .controlSize(.mini)
                                .font(.system(size: 11.5))
                                .onChange(of: store.linkXY) { linked in
                                    if linked {
                                        store.dpiY = store.dpiX
                                        store.applyDPI()
                                    }
                                }
                            Spacer()
                            if store.hasDpiStages {
                                Button("Save to Stage \(store.activeStage + 1)") {
                                    store.dpiStages[store.activeStage] = store.dpiX
                                    store.saveDPIStagesToHardware()
                                }
                                .font(.system(size: 11, weight: .medium))
                                .buttonStyle(.bordered)
                                .controlSize(.small)
                            }
                        }
                    }
                }

                if store.hasDpiStages {
                    sectionCard(title: "On-Board DPI Stages", trailing: "\(store.stageCount) stages") {
                        VStack(spacing: 8) {
                            HStack(spacing: 5) {
                                ForEach(0..<store.stageCount, id: \.self) { idx in
                                    let isSelected = (store.activeStage == idx)
                                    Button {
                                        store.selectDPIStage(idx)
                                    } label: {
                                        VStack(spacing: 2) {
                                            Text("S\(idx + 1)")
                                                .font(.system(size: 9.5, weight: .medium))
                                                .foregroundStyle(isSelected ? accent : .secondary)
                                            Text("\(store.dpiStages[idx])")
                                                .font(.system(size: 11.5, weight: .semibold, design: .rounded))
                                                .monospacedDigit()
                                        }
                                        .frame(maxWidth: .infinity)
                                        .padding(.vertical, 6)
                                        .background(
                                            RoundedRectangle(cornerRadius: 7, style: .continuous)
                                                .fill(isSelected ? accent.opacity(0.16) : Color.primary.opacity(0.05))
                                        )
                                        .overlay(
                                            RoundedRectangle(cornerRadius: 7, style: .continuous)
                                                .stroke(isSelected ? accent.opacity(0.6) : .clear, lineWidth: 1)
                                        )
                                    }
                                    .buttonStyle(.plain)
                                }
                            }

                            HStack {
                                Text("Active stages")
                                    .font(.system(size: 11.5))
                                    .foregroundStyle(.secondary)
                                Spacer()
                                Stepper("\(store.stageCount)", value: $store.stageCount, in: 1...5)
                                    .controlSize(.small)
                                    .onChange(of: store.stageCount) { newVal in
                                        if store.activeStage >= newVal { store.activeStage = newVal - 1 }
                                        store.saveDPIStagesToHardware()
                                    }
                            }

                            Divider().opacity(0.35)

                            Toggle("On-Screen HUD on Mouse DPI Button", isOn: Binding(
                                get: { store.showDpiHudToast },
                                set: { store.setShowDpiHudToast($0) }
                            ))
                            .toggleStyle(.switch)
                            .controlSize(.mini)
                            .font(.system(size: 11.5))
                        }
                    }
                }

                sectionCard(title: "Polling Rate", trailing: "\(store.pollingRate) Hz") {
                    let rates = store.supportedPollingRates
                    if rates.count <= 3 {
                        HStack(spacing: 6) {
                            ForEach(rates, id: \.self) { hz in
                                pollRatePill(hz)
                            }
                        }
                    } else {
                        LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 6), count: 3), spacing: 6) {
                            ForEach(rates, id: \.self) { hz in
                                pollRatePill(hz)
                            }
                        }
                    }
                }
            }

            sectionCard(title: "macOS Pointer Tracking") {
                VStack(spacing: 8) {
                    Toggle("Disable Pointer Acceleration (Raw 1:1)", isOn: $store.disableAcceleration)
                        .toggleStyle(.switch)
                        .controlSize(.small)
                        .font(.system(size: 12))
                        .onChange(of: store.disableAcceleration) { _ in store.syncMouseEngine() }

                    if !store.disableAcceleration {
                        HStack {
                            Text("Speed")
                                .font(.system(size: 11.5))
                                .foregroundStyle(.secondary)
                            Slider(value: $store.pointerSpeed, in: 0.1...2.5, step: 0.05)
                                .tint(accent)
                                .onChange(of: store.pointerSpeed) { _ in store.syncMouseEngine() }
                            Text(String(format: "%.2f", store.pointerSpeed))
                                .font(.system(size: 11, design: .rounded))
                                .monospacedDigit()
                                .frame(width: 34, alignment: .trailing)
                        }
                    }
                }
            }
        }
    }

    private func pollRatePill(_ hz: Int) -> some View {
        let active = (store.pollingRate == hz)
        return Button {
            store.applyPollingRate(hz)
        } label: {
            Text("\(hz) Hz")
                .font(.system(size: 11.5, weight: active ? .semibold : .medium))
                .frame(maxWidth: .infinity)
                .padding(.vertical, 6)
                .background(
                    RoundedRectangle(cornerRadius: 7, style: .continuous)
                        .fill(active ? accent.opacity(0.18) : Color.primary.opacity(0.05))
                )
                .foregroundStyle(active ? accent : .primary)
        }
        .buttonStyle(.plain)
    }

    // MARK: - 2. Lighting Tab (Dynamic Zones + Effects + Brightness)

    private var lightingView: some View {
        VStack(spacing: 12) {
            if !store.connected {
                emptyStateCard(
                    icon: "sparkles",
                    title: "Chroma Lighting Unavailable",
                    subtitle: "Connect a Razer mouse with Chroma RGB to configure LED zones, effects, and brightness."
                )
            } else if !store.hasLighting {
                emptyStateCard(
                    icon: "lightbulb.slash",
                    title: "No RGB Lighting",
                    subtitle: "\(store.deviceName) does not have onboard Chroma LEDs — lighter weight, longer battery life."
                )
            } else {
                let zones = store.supportedLedZones
                if zones.count > 1 {
                    sectionCard(title: "LED Zone") {
                        HStack(spacing: 5) {
                            ForEach(zones) { zone in
                                let active = (store.selectedZone == zone)
                                Button {
                                    store.selectedZone = zone
                                } label: {
                                    Text(zone.label)
                                        .font(.system(size: 11, weight: active ? .semibold : .medium))
                                        .lineLimit(1)
                                        .minimumScaleFactor(0.85)
                                        .frame(maxWidth: .infinity)
                                        .padding(.vertical, 5.5)
                                        .background(
                                            RoundedRectangle(cornerRadius: 6.5, style: .continuous)
                                                .fill(active ? accent.opacity(0.18) : Color.primary.opacity(0.05))
                                        )
                                        .foregroundStyle(active ? accent : .primary)
                                }
                                .buttonStyle(.plain)
                            }
                        }
                    }
                }

                let effectTrailing = zones.count == 1 ? "\(zones[0].label) · \(store.lightingMode.label)" : store.lightingMode.label
                sectionCard(title: "Chroma Effect", trailing: effectTrailing) {
                    VStack(spacing: 10) {
                        LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 6), count: 4), spacing: 6) {
                            ForEach(store.supportedLightingModes) { mode in
                                let active = (store.lightingMode == mode)
                                Button {
                                    store.lightingMode = mode
                                    store.applyLighting()
                                } label: {
                                    VStack(spacing: 4) {
                                        Image(systemName: mode.icon)
                                            .font(.system(size: 12))
                                        Text(mode.label)
                                            .font(.system(size: 10, weight: active ? .semibold : .regular))
                                            .lineLimit(1)
                                    }
                                    .frame(maxWidth: .infinity)
                                    .padding(.vertical, 7)
                                    .background(
                                        RoundedRectangle(cornerRadius: 7, style: .continuous)
                                            .fill(active ? accent.opacity(0.18) : Color.primary.opacity(0.05))
                                    )
                                    .foregroundStyle(active ? accent : .primary)
                                }
                                .buttonStyle(.plain)
                            }
                        }

                        if store.lightingMode.needsColor1 {
                            Divider().opacity(0.35)
                            HStack(spacing: 10) {
                                ColorPicker("Color", selection: $store.primaryColor, supportsOpacity: false)
                                    .font(.system(size: 11.5))
                                    .onChange(of: store.primaryColor) { _ in store.applyLighting() }

                                if store.lightingMode.needsColor2 {
                                    ColorPicker("Second", selection: $store.secondaryColor, supportsOpacity: false)
                                        .font(.system(size: 11.5))
                                        .onChange(of: store.secondaryColor) { _ in store.applyLighting() }
                                }
                            }

                            HStack(spacing: 8) {
                                ForEach(colorPresets, id: \.0) { name, rgb in
                                    Button {
                                        store.primaryColor = rgb.swiftUIColor
                                        store.applyLighting()
                                    } label: {
                                        Circle()
                                            .fill(rgb.swiftUIColor)
                                            .frame(width: 18, height: 18)
                                            .overlay(Circle().stroke(Color.primary.opacity(0.18), lineWidth: 1))
                                    }
                                    .buttonStyle(.plain)
                                    .help(name)
                                }
                                Spacer()
                            }
                        }

                        if store.lightingMode == .reactive {
                            HStack {
                                Text("Fade Speed")
                                    .font(.system(size: 11.5))
                                    .foregroundStyle(.secondary)
                                Spacer()
                                Picker("", selection: $store.reactiveSpeed) {
                                    Text("Fast").tag(1)
                                    Text("Medium").tag(2)
                                    Text("Slow").tag(3)
                                    Text("Long").tag(4)
                                }
                                .pickerStyle(.segmented)
                                .frame(width: 210)
                                .onChange(of: store.reactiveSpeed) { _ in store.applyLighting() }
                            }
                        }

                        if store.lightingMode == .wave {
                            HStack {
                                Text("Wave Direction")
                                    .font(.system(size: 11.5))
                                    .foregroundStyle(.secondary)
                                Spacer()
                                Picker("", selection: $store.waveDirection) {
                                    Text("Forward").tag(1)
                                    Text("Reverse").tag(2)
                                }
                                .pickerStyle(.segmented)
                                .frame(width: 160)
                                .onChange(of: store.waveDirection) { _ in store.applyLighting() }
                            }
                        }
                    }
                }

                sectionCard(title: "Brightness", trailing: "\(store.brightness)%") {
                    HStack(spacing: 8) {
                        Image(systemName: "sun.min")
                            .font(.system(size: 11))
                            .foregroundStyle(.secondary)
                        Slider(
                            value: Binding(
                                get: { Double(store.brightness) },
                                set: { val in
                                    store.brightness = Int(val.rounded())
                                    store.applyBrightness()
                                }
                            ),
                            in: 0...100,
                            step: 5
                        )
                        .tint(accent)
                        Image(systemName: "sun.max")
                            .font(.system(size: 11))
                            .foregroundStyle(.secondary)
                    }
                }
            }
        }
    }

    private var colorPresets: [(String, RGBColor)] {
        [
            ("Razer Emerald", RGBColor(r: 16, g: 185, b: 129)),
            ("Ice White", RGBColor(r: 235, g: 245, b: 255)),
            ("Warm Amber", RGBColor(r: 245, g: 158, b: 11)),
            ("Cobalt Blue", RGBColor(r: 59, g: 130, b: 246)),
            ("Violet", RGBColor(r: 139, g: 92, b: 246)),
            ("Crimson", RGBColor(r: 239, g: 68, b: 68)),
            ("Cyan", RGBColor(r: 6, g: 182, b: 212))
        ]
    }

    // MARK: - 3. Feel Tab (Scroll & Button Remapping — Works on Any Mouse)

    private var feelView: some View {
        VStack(spacing: 12) {
            if !store.hasAccessibility {
                HStack(spacing: 10) {
                    Image(systemName: "exclamationmark.shield.fill")
                        .font(.system(size: 16))
                        .foregroundStyle(.orange)
                    VStack(alignment: .leading, spacing: 2) {
                        Text("Accessibility Permission Needed")
                            .font(.system(size: 11.5, weight: .semibold))
                        Text("Required for independent mouse scroll & side buttons.")
                            .font(.system(size: 10.5))
                            .foregroundStyle(.secondary)
                    }
                    Spacer()
                    Button("Grant") {
                        MouseEngine.shared.requestAccessibilityPermission()
                        MouseEngine.shared.openAccessibilitySettings()
                    }
                    .buttonStyle(.borderedProminent)
                    .tint(.orange)
                    .controlSize(.small)
                }
                .padding(10)
                .background(
                    RoundedRectangle(cornerRadius: 10, style: .continuous)
                        .fill(Color.orange.opacity(0.12))
                )
            }

            sectionCard(title: "Mouse Wheel Scrolling", trailing: "Trackpad untouched") {
                VStack(spacing: 9) {
                    Toggle("Reverse Vertical Scroll (Mouse Only)", isOn: $store.reverseVerticalScroll)
                        .toggleStyle(.switch)
                        .controlSize(.small)
                        .font(.system(size: 12))
                        .onChange(of: store.reverseVerticalScroll) { _ in store.syncMouseEngine() }

                    Toggle("Reverse Horizontal Tilt Scroll", isOn: $store.reverseHorizontalScroll)
                        .toggleStyle(.switch)
                        .controlSize(.small)
                        .font(.system(size: 12))
                        .onChange(of: store.reverseHorizontalScroll) { _ in store.syncMouseEngine() }

                    HStack {
                        Text("Scroll Speed")
                            .font(.system(size: 11.5))
                            .foregroundStyle(.secondary)
                        Slider(
                            value: Binding(
                                get: { Double(store.scrollLines) },
                                set: { val in
                                    store.scrollLines = Int(val.rounded())
                                    store.syncMouseEngine()
                                }
                            ),
                            in: 1...8,
                            step: 1
                        )
                        .tint(accent)
                        Text("\(store.scrollLines) lines")
                            .font(.system(size: 11, design: .rounded))
                            .monospacedDigit()
                            .frame(width: 44, alignment: .trailing)
                    }
                }
            }

            sectionCard(title: "Button Mapping") {
                VStack(spacing: 8) {
                    buttonRow(title: "Thumb Back (Btn 4)", selection: $store.backButtonAction)
                    buttonRow(title: "Thumb Forward (Btn 5)", selection: $store.forwardButtonAction)
                    buttonRow(title: "Middle Wheel Click", selection: $store.middleButtonAction)
                }
            }
        }
    }

    private func buttonRow(title: String, selection: Binding<MouseButtonAction>) -> some View {
        HStack {
            Text(title)
                .font(.system(size: 11.5))
            Spacer()
            Picker("", selection: selection) {
                ForEach(MouseButtonAction.allCases) { act in
                    Text(act.label).tag(act)
                }
            }
            .labelsHidden()
            .frame(width: 145)
            .onChange(of: selection.wrappedValue) { _ in store.syncMouseEngine() }
        }
    }

    // MARK: - 4. Power & App Tab

    private var powerView: some View {
        VStack(spacing: 12) {
            if store.connected && store.hasPowerControls {
                sectionCard(title: "Wireless Power Saving") {
                    VStack(spacing: 10) {
                        if store.hasIdleTime {
                            HStack {
                                Text("Auto-Sleep After")
                                    .font(.system(size: 11.5))
                                Spacer()
                                Text("\(store.idleMinutes) min")
                                    .font(.system(size: 11.5, weight: .semibold, design: .rounded))
                                    .monospacedDigit()
                            }
                            Slider(
                                value: Binding(
                                    get: { Double(store.idleMinutes) },
                                    set: { val in
                                        store.idleMinutes = Int(val.rounded())
                                        store.applyIdleTime()
                                    }
                                ),
                                in: 1...15,
                                step: 1
                            )
                            .tint(accent)
                        }

                        if store.hasIdleTime && store.hasLowBatteryThreshold {
                            Divider().opacity(0.35)
                        }

                        if store.hasLowBatteryThreshold {
                            HStack {
                                Text("Low-Power Mode At")
                                    .font(.system(size: 11.5))
                                Spacer()
                                Text("\(store.lowBatteryThreshold)%")
                                    .font(.system(size: 11.5, weight: .semibold, design: .rounded))
                                    .monospacedDigit()
                            }
                            Slider(
                                value: Binding(
                                    get: { Double(store.lowBatteryThreshold) },
                                    set: { val in
                                        store.lowBatteryThreshold = Int(val.rounded())
                                        store.applyLowBatteryThreshold()
                                    }
                                ),
                                in: 5...25,
                                step: 5
                            )
                            .tint(accent)
                        }

                        if store.hasLighting {
                            Toggle("Auto-Turn Off RGB on Low Battery", isOn: $store.autoDimOnLowBattery)
                                .toggleStyle(.switch)
                                .controlSize(.small)
                                .font(.system(size: 11.5))
                                .onChange(of: store.autoDimOnLowBattery) { _ in store.savePreferences() }
                        }
                    }
                }
            } else if store.connected {
                emptyStateCard(
                    icon: "bolt.horizontal.fill",
                    title: "Wired USB Mouse",
                    subtitle: "\(store.deviceName) is bus-powered over USB, so wireless sleep and battery alerts aren't needed."
                )
            }

            sectionCard(title: "App Preferences") {
                VStack(spacing: 9) {
                    Toggle("Show Battery % in Menu Bar", isOn: $store.showBatteryInMenuBar)
                        .toggleStyle(.switch)
                        .controlSize(.small)
                        .font(.system(size: 12))
                        .onChange(of: store.showBatteryInMenuBar) { _ in store.savePreferences() }

                    Toggle("Launch at Login", isOn: Binding(
                        get: { store.launchAtLogin },
                        set: { store.setLaunchAtLogin($0) }
                    ))
                    .toggleStyle(.switch)
                    .controlSize(.small)
                    .font(.system(size: 12))

                    Divider().opacity(0.35)

                    infoRow("Firmware", value: store.firmwareVersion)
                    if store.connected {
                        infoRow("USB ID", value: store.formattedUsbId)
                        infoRow("Sensor Ceiling", value: "\(store.maxDpi) DPI · \(store.maxPollRate) Hz")
                    }
                    infoRow("Supported Catalog", value: "\(store.catalogModelCount)+ Razer PIDs")
                }
            }
        }
    }

    private func infoRow(_ label: String, value: String) -> some View {
        HStack {
            Text(label)
                .font(.system(size: 11.5))
                .foregroundStyle(.secondary)
            Spacer()
            Text(value)
                .font(.system(size: 11, design: .monospaced))
                .foregroundStyle(.secondary)
        }
    }

    // MARK: - Footer

    private var footerBar: some View {
        HStack {
            if let msg = store.statusMessage {
                Text(msg)
                    .font(.system(size: 11))
                    .foregroundStyle(accent)
                    .transition(.opacity)
            } else {
                Text("BasiliskHub · Universal IOKit")
                    .font(.system(size: 10.5))
                    .foregroundStyle(.tertiary)
            }
            Spacer()
            Button("Quit") {
                MouseEngine.shared.restoreSystemAcceleration()
                NSApplication.shared.terminate(nil)
            }
            .buttonStyle(.plain)
            .font(.system(size: 11.5, weight: .medium))
            .foregroundStyle(.secondary)
        }
        .padding(.horizontal, 14)
        .padding(.vertical, 8)
    }

    // MARK: - Reusable Minimal Cards

    private func emptyStateCard(icon: String, title: String, subtitle: String) -> some View {
        HStack(alignment: .top, spacing: 10) {
            Image(systemName: icon)
                .font(.system(size: 15, weight: .medium))
                .foregroundStyle(.secondary)
                .frame(width: 24, height: 24)
            VStack(alignment: .leading, spacing: 3) {
                Text(title)
                    .font(.system(size: 12, weight: .semibold))
                Text(subtitle)
                    .font(.system(size: 11))
                    .foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
            Spacer(minLength: 0)
        }
        .padding(11)
        .background(
            RoundedRectangle(cornerRadius: 11, style: .continuous)
                .fill(Color.primary.opacity(0.045))
        )
        .overlay(
            RoundedRectangle(cornerRadius: 11, style: .continuous)
                .stroke(Color.primary.opacity(0.07), lineWidth: 0.75)
        )
    }

    private func sectionCard<Content: View>(
        title: String,
        trailing: String? = nil,
        @ViewBuilder content: () -> Content
    ) -> some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack {
                Text(title)
                    .font(.system(size: 11.5, weight: .semibold))
                    .foregroundStyle(.secondary)
                Spacer()
                if let trailing {
                    Text(trailing)
                        .font(.system(size: 11, weight: .medium, design: .rounded))
                        .foregroundStyle(.secondary)
                        .monospacedDigit()
                }
            }
            content()
        }
        .padding(11)
        .background(
            RoundedRectangle(cornerRadius: 11, style: .continuous)
                .fill(Color.primary.opacity(0.045))
        )
        .overlay(
            RoundedRectangle(cornerRadius: 11, style: .continuous)
                .stroke(Color.primary.opacity(0.07), lineWidth: 0.75)
        )
    }
}
