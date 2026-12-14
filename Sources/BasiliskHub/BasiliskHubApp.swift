import AppKit
import Combine
import RazerHID
import SwiftUI

@MainActor
final class AppDelegate: NSObject, NSApplicationDelegate, NSPopoverDelegate {
    private var statusItem: NSStatusItem!
    private var popover: NSPopover!
    private var store: BasiliskStore!
    private var cancellables = Set<AnyCancellable>()
    private var clickOutsideMonitor: Any?

    func applicationDidFinishLaunching(_ notification: Notification) {
        // Pure menu-bar accessory (zero Dock icon clutter)
        NSApp.setActivationPolicy(.accessory)

        store = BasiliskStore()

        statusItem = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
        if let button = statusItem.button {
            button.imagePosition = .imageLeading
            button.action = #selector(togglePopover(_:))
            button.target = self
            updateStatusItemAppearance()
        }

        popover = NSPopover()
        popover.contentSize = NSSize(width: 376, height: 525)
        popover.behavior = .transient
        popover.animates = true
        popover.delegate = self
        popover.contentViewController = NSHostingController(rootView: ContentView(store: store))

        // Update menu bar title & icon reactively only when battery/connection/device/pref changes
        Publishers.CombineLatest4(
            store.$connected,
            store.$batteryPercent,
            store.$isCharging,
            store.$showBatteryInMenuBar
        )
        .receive(on: DispatchQueue.main)
        .sink { [weak self] _, _, _, _ in
            self?.updateStatusItemAppearance()
        }
        .store(in: &cancellables)

        store.$deviceName
            .receive(on: DispatchQueue.main)
            .sink { [weak self] _ in
                self?.updateStatusItemAppearance()
            }
            .store(in: &cancellables)
    }

    func applicationWillTerminate(_ notification: Notification) {
        MouseEngine.shared.stopEventTap()
        MouseEngine.shared.restoreSystemAcceleration()
    }

    private func updateStatusItemAppearance() {
        guard let button = statusItem.button else { return }

        let symbolName: String
        if !store.connected {
            symbolName = "computermouse"
        } else if store.isCharging {
            symbolName = "bolt.fill"
        } else {
            symbolName = "computermouse.fill"
        }

        let config = NSImage.SymbolConfiguration(pointSize: 13, weight: .medium)
        let img = NSImage(systemSymbolName: symbolName, accessibilityDescription: "BasiliskHub")?
            .withSymbolConfiguration(config)
        img?.isTemplate = true
        button.image = img
        button.toolTip = store.connected
            ? "\(store.deviceName) — \(store.connectionBadgeText)"
            : "BasiliskHub — Standard Mouse Mode"

        let label = store.menuBarBatteryTitle
        if label.isEmpty {
            button.title = ""
        } else {
            button.title = " " + label
            button.font = NSFont.monospacedDigitSystemFont(ofSize: 11.5, weight: .medium)
        }
    }

    @objc private func togglePopover(_ sender: AnyObject?) {
        guard let button = statusItem.button else { return }
        if popover.isShown {
            closePopover()
        } else {
            store.hasAccessibility = MouseEngine.shared.hasAccessibilityPermission
            if store.hasAccessibility {
                MouseEngine.shared.ensureEventTapState()
            }
            store.setPopoverVisible(true)
            popover.show(relativeTo: button.bounds, of: button, preferredEdge: .minY)
            NSApp.activate(ignoringOtherApps: true)
            clickOutsideMonitor = NSEvent.addGlobalMonitorForEvents(matching: [.leftMouseDown, .rightMouseDown]) { [weak self] _ in
                self?.closePopover()
            }
        }
    }

    private func closePopover() {
        popover.performClose(nil)
        store.setPopoverVisible(false)
        if let mon = clickOutsideMonitor {
            NSEvent.removeMonitor(mon)
            clickOutsideMonitor = nil
        }
    }

    nonisolated func popoverDidClose(_ notification: Notification) {
        Task { @MainActor in
            self.store.setPopoverVisible(false)
            if let mon = self.clickOutsideMonitor {
                NSEvent.removeMonitor(mon)
                self.clickOutsideMonitor = nil
            }
        }
    }
}

@main
struct BasiliskHubMain {
    static func main() {
        let app = NSApplication.shared
        let delegate = AppDelegate()
        app.delegate = delegate
        app.run()
    }
}
