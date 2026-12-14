#!/bin/bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
APP_OUT="${APP_OUT:-/Applications/BasiliskHub.app}"
cd "$ROOT"

echo "==> Building BasiliskHub (Universal Release: arm64 + x86_64)..."
if swift build -c release --triple arm64-apple-macosx13.0 && swift build -c release --triple x86_64-apple-macosx13.0; then
  ARM_BIN="$ROOT/.build/arm64-apple-macosx/release/BasiliskHub"
  X86_BIN="$ROOT/.build/x86_64-apple-macosx/release/BasiliskHub"
  BIN="$ROOT/.build/BasiliskHub-universal"
  lipo -create "$ARM_BIN" "$X86_BIN" -output "$BIN"
else
  echo "==> Universal cross-build unavailable on this toolchain; building native release..."
  swift build -c release
  BIN="$ROOT/.build/release/BasiliskHub"
fi

if [[ ! -f "$BIN" ]]; then
  echo "ERROR: Binary not found at $BIN"
  exit 1
fi

echo "==> Binary architectures:"
lipo -info "$BIN" || true

echo "==> Generating minimalist app icon..."
ICONSET="$ROOT/.build/BasiliskHub.iconset"
rm -rf "$ICONSET"
mkdir -p "$ICONSET"

swift - "$ICONSET" <<'SWIFT'
import AppKit
import CoreGraphics

let outDir = CommandLine.arguments[1]
let sizes: [(Int, String)] = [
    (16, "icon_16x16.png"),
    (32, "icon_16x16@2x.png"),
    (32, "icon_32x32.png"),
    (64, "icon_32x32@2x.png"),
    (128, "icon_128x128.png"),
    (256, "icon_128x128@2x.png"),
    (256, "icon_256x256.png"),
    (512, "icon_256x256@2x.png"),
    (512, "icon_512x512.png"),
    (1024, "icon_512x512@2x.png"),
]

for (px, name) in sizes {
    let s = CGFloat(px)
    let rep = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: px, pixelsHigh: px,
                               bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true,
                               isPlanar: false, colorSpaceName: .deviceRGB,
                               bytesPerRow: 0, bitsPerPixel: 0)!
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: rep)
    let ctx = NSGraphicsContext.current!.cgContext

    // Minimal macOS squircle dark charcoal background
    let inset = s * 0.08
    let rect = CGRect(x: inset, y: inset, width: s - 2*inset, height: s - 2*inset)
    let path = CGPath(roundedRect: rect, cornerWidth: s * 0.21, cornerHeight: s * 0.21, transform: nil)
    ctx.addPath(path)
    ctx.clip()

    let colors = [
        CGColor(srgbRed: 0.12, green: 0.14, blue: 0.17, alpha: 1.0),
        CGColor(srgbRed: 0.06, green: 0.08, blue: 0.10, alpha: 1.0),
    ] as CFArray
    let grad = CGGradient(colorsSpace: CGColorSpaceCreateDeviceRGB(), colors: colors, locations: [0, 1])!
    ctx.drawLinearGradient(grad, start: CGPoint(x: s/2, y: s), end: CGPoint(x: s/2, y: 0), options: [])

    // Subtle crisp border
    ctx.addPath(path)
    ctx.setStrokeColor(CGColor(srgbRed: 1, green: 1, blue: 1, alpha: 0.10))
    ctx.setLineWidth(max(1.0, s * 0.015))
    ctx.strokePath()

    // Minimalist mouse silhouette in center
    let mw = s * 0.36
    let mh = s * 0.54
    let mx = (s - mw) / 2
    let my = (s - mh) / 2
    let mRect = CGRect(x: mx, y: my, width: mw, height: mh)
    let mPath = CGPath(roundedRect: mRect, cornerWidth: mw * 0.48, cornerHeight: mw * 0.48, transform: nil)
    ctx.addPath(mPath)
    ctx.setFillColor(CGColor(srgbRed: 0.94, green: 0.96, blue: 0.98, alpha: 0.95))
    ctx.fillPath()

    // Calm emerald scroll wheel accent
    let ww = mw * 0.18
    let wh = mh * 0.20
    let wRect = CGRect(x: (s - ww)/2, y: my + mh * 0.62, width: ww, height: wh)
    let wPath = CGPath(roundedRect: wRect, cornerWidth: ww/2, cornerHeight: ww/2, transform: nil)
    ctx.addPath(wPath)
    ctx.setFillColor(CGColor(srgbRed: 0.08, green: 0.72, blue: 0.51, alpha: 1.0))
    ctx.fillPath()

    NSGraphicsContext.restoreGraphicsState()
    let data = rep.representation(using: .png, properties: [:])!
    try data.write(to: URL(fileURLWithPath: "\(outDir)/\(name)"))
}
SWIFT

iconutil -c icns "$ICONSET" -o "$ROOT/.build/AppIcon.icns"

echo "==> Packaging $APP_OUT..."
rm -rf "$APP_OUT"
mkdir -p "$APP_OUT/Contents/MacOS" "$APP_OUT/Contents/Resources"
cp "$BIN" "$APP_OUT/Contents/MacOS/BasiliskHub"
cp "$ROOT/.build/AppIcon.icns" "$APP_OUT/Contents/Resources/AppIcon.icns"

cat > "$APP_OUT/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleDevelopmentRegion</key>
    <string>en</string>
    <key>CFBundleExecutable</key>
    <string>BasiliskHub</string>
    <key>CFBundleIconFile</key>
    <string>AppIcon</string>
    <key>CFBundleIdentifier</key>
    <string>com.basiliskhub.app</string>
    <key>CFBundleInfoDictionaryVersion</key>
    <string>6.0</string>
    <key>CFBundleName</key>
    <string>BasiliskHub</string>
    <key>CFBundleDisplayName</key>
    <string>BasiliskHub</string>
    <key>CFBundlePackageType</key>
    <string>APPL</string>
    <key>CFBundleShortVersionString</key>
    <string>2.0.0</string>
    <key>CFBundleVersion</key>
    <string>2</string>
    <key>LSMinimumSystemVersion</key>
    <string>13.0</string>
    <key>LSUIElement</key>
    <true/>
    <key>NSHighResolutionCapable</key>
    <true/>
    <key>NSPrincipalClass</key>
    <string>NSApplication</string>
</dict>
</plist>
PLIST

codesign --force --deep --sign - "$APP_OUT"
ls -lh "$APP_OUT/Contents/MacOS/BasiliskHub"
echo "==> Done: $APP_OUT"
