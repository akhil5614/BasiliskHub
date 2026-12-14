import AppKit
import SwiftUI

private struct DpiHudView: View {
    let dpi: Int
    let stage: Int
    let stageCount: Int

    private let accent = Color(red: 0.08, green: 0.72, blue: 0.51)

    var body: some View {
        HStack(spacing: 10) {
            Image(systemName: "computermouse.fill")
                .font(.system(size: 14, weight: .semibold))
                .foregroundStyle(accent)

            VStack(alignment: .leading, spacing: 1) {
                Text("\(dpi) DPI")
                    .font(.system(size: 14, weight: .bold, design: .rounded))
                    .monospacedDigit()
                    .foregroundStyle(.primary)

                HStack(spacing: 4) {
                    ForEach(0..<max(1, stageCount), id: \.self) { idx in
                        Capsule()
                            .fill(idx == stage ? accent : Color.primary.opacity(0.2))
                            .frame(width: idx == stage ? 14 : 6, height: 4)
                    }
                }
            }
        }
        .padding(.horizontal, 16)
        .padding(.vertical, 10)
        .background(
            Capsule()
                .fill(.ultraThinMaterial)
                .shadow(color: .black.opacity(0.25), radius: 12, y: 4)
        )
        .overlay(
            Capsule()
                .stroke(Color.primary.opacity(0.12), lineWidth: 0.75)
        )
    }
}

@MainActor
final class DpiHudController {
    static let shared = DpiHudController()

    private var panel: NSPanel?
    private var hideWorkItem: DispatchWorkItem?

    func show(dpi: Int, stage: Int, stageCount: Int) {
        hideWorkItem?.cancel()

        let hosting = NSHostingView(rootView: DpiHudView(dpi: dpi, stage: stage, stageCount: stageCount))
        hosting.setFrameSize(hosting.fittingSize)

        let p: NSPanel
        if let existing = panel {
            p = existing
            p.contentView = hosting
            p.setContentSize(hosting.fittingSize)
        } else {
            p = NSPanel(
                contentRect: NSRect(origin: .zero, size: hosting.fittingSize),
                styleMask: [.borderless, .nonactivatingPanel],
                backing: .buffered,
                defer: false
            )
            p.isFloatingPanel = true
            p.level = .statusBar
            p.backgroundColor = .clear
            p.isOpaque = false
            p.hasShadow = false
            p.ignoresMouseEvents = true
            p.collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary, .transient]
            p.contentView = hosting
            panel = p
        }

        if let screen = NSScreen.main ?? NSScreen.screens.first {
            let vf = screen.visibleFrame
            let sz = p.frame.size
            let x = vf.midX - sz.width / 2
            let y = vf.minY + 64
            p.setFrameOrigin(NSPoint(x: x, y: y))
        }

        p.alphaValue = 1.0
        p.orderFrontRegardless()

        let work = DispatchWorkItem { [weak self] in
            guard let panel = self?.panel else { return }
            NSAnimationContext.runAnimationGroup({ ctx in
                ctx.duration = 0.22
                panel.animator().alphaValue = 0.0
            }, completionHandler: {
                panel.orderOut(nil)
            })
        }
        hideWorkItem = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 1.15, execute: work)
    }
}
