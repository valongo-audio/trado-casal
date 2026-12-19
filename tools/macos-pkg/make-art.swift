// Regenerate the installer artwork and its first and last pages (run from the repo root):
//   swift tools/macos-pkg/make-art.swift
// The pages are single-file RTFD: Installer drops <img> from HTML pages, and productbuild rejects
// RTFD folders. Body text carries no colour, so Installer adapts it to light and dark.
import AppKit

let amber = NSColor(srgbRed: 0xe8/255.0, green: 0xa3/255.0, blue: 0x3d/255.0, alpha: 1)
let graphite = NSColor(srgbRed: 0x17/255.0, green: 0x17/255.0, blue: 0x1b/255.0, alpha: 1)
let outDir = "tools/macos-pkg/art"

// Draws in points and writes a 2x (144 dpi) PNG, so Installer shows it sharp on Retina.
func render(_ name: String, _ w: CGFloat, _ h: CGFloat, scale: CGFloat = 1, _ draw: () -> Void) {
    let rep = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: Int(w * scale * 2), pixelsHigh: Int(h * scale * 2),
        bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
        colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
    rep.size = NSSize(width: w * scale, height: h * scale)
    NSGraphicsContext.saveGraphicsState()
    let ctx = NSGraphicsContext(bitmapImageRep: rep)!
    ctx.imageInterpolation = .high
    NSGraphicsContext.current = ctx
    ctx.cgContext.scaleBy(x: scale, y: scale)
    draw()
    NSGraphicsContext.restoreGraphicsState()
    try! rep.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: "\(outDir)/\(name)"))
}

// The Valongo Audio mark (disc and V), from its 64-unit viewBox. AppKit's y axis points up.
func mark(x: CGFloat, y: CGFloat, size: CGFloat) {
    let s = size / 56
    func p(_ vx: CGFloat, _ vy: CGFloat) -> NSPoint { NSPoint(x: x + (vx - 4) * s, y: y + (60 - vy) * s) }
    amber.setFill()
    NSBezierPath(ovalIn: NSRect(x: x, y: y, width: size, height: size)).fill()
    let v = NSBezierPath()
    v.move(to: p(20, 22)); v.line(to: p(32, 44)); v.line(to: p(44, 22))
    v.lineWidth = 6 * s; v.lineCapStyle = .round; v.lineJoinStyle = .round
    graphite.setStroke(); v.stroke()
}

func text(_ s: String, x: CGFloat, y: CGFloat, size: CGFloat, weight: NSFont.Weight, color: NSColor, kern: CGFloat = 0) {
    (s as NSString).draw(at: NSPoint(x: x, y: y), withAttributes: [
        .font: NSFont.systemFont(ofSize: size, weight: weight), .foregroundColor: color, .kern: kern])
}

// Window background: only the bottom-left corner, under the list of steps.
for (name, ink) in [("background.png", graphite), ("background-dark.png", NSColor.white)] {
    render(name, 170, 190) {
        mark(x: 24, y: 58, size: 72)
        text("VALONGO AUDIO", x: 24, y: 30, size: 11, weight: .bold, color: ink, kern: 1.2)
    }
}

// Welcome banner: brand line and one card per plug-in, on the brand's dark ground (both appearances).
func card(_ file: String, crop: NSRect, frame: NSRect, name: String, line: String, stacked: Bool = false) {
    guard let img = NSImage(contentsOfFile: file), let rep = img.representations.first else {
        fatalError("missing screenshot: \(file)")
    }
    img.size = NSSize(width: rep.pixelsWide, height: rep.pixelsHigh)
    // crop is given from the top-left corner of the screenshot, in pixels.
    let from = NSRect(x: crop.minX, y: img.size.height - crop.maxY, width: crop.width, height: crop.height)
    NSGraphicsContext.saveGraphicsState()
    NSBezierPath(roundedRect: frame, xRadius: 6, yRadius: 6).addClip()
    img.draw(in: frame, from: from, operation: .sourceOver, fraction: 1)
    NSGraphicsContext.restoreGraphicsState()
    NSColor(white: 1, alpha: 0.14).setStroke()
    NSBezierPath(roundedRect: frame, xRadius: 6, yRadius: 6).stroke()
    text(name, x: frame.minX, y: frame.minY - 19, size: 12, weight: .bold, color: .white)
    if stacked {
        text(line, x: frame.minX, y: frame.minY - 34, size: 11, weight: .regular,
             color: NSColor(white: 0.66, alpha: 1))
        return
    }
    let nameWidth = (name as NSString).size(withAttributes: [.font: NSFont.systemFont(ofSize: 12, weight: .bold)]).width
    text(line, x: frame.minX + nameWidth + 6, y: frame.minY - 19, size: 11, weight: .regular,
         color: NSColor(white: 0.66, alpha: 1))
}

// Scaled so it fits the width of Installer's page.
render("banner.png", 400, 168, scale: 0.96) {
    graphite.setFill()
    NSBezierPath(roundedRect: NSRect(x: 0, y: 0, width: 400, height: 168), xRadius: 10, yRadius: 10).fill()
    mark(x: 14, y: 136, size: 20)
    text("Valongo Audio", x: 42, y: 138, size: 13, weight: .bold, color: .white)
    // Both crops share the cards' 180:96 ratio.
    card("docs/img/trado-drummer.png", crop: NSRect(x: 0, y: 150, width: 900, height: 480),
         frame: NSRect(x: 14, y: 30, width: 180, height: 96), name: "Trado", line: "drum sequencer")
    card("docs/img/casal-screen.png", crop: NSRect(x: 0, y: 390, width: 1640, height: 875),
         frame: NSRect(x: 206, y: 30, width: 180, height: 96), name: "Casal", line: "chords & bass")
}

// The Reza package uses three narrower cards, with the descriptions on their own lines.
render("banner-reza.png", 400, 180, scale: 0.96) {
    graphite.setFill()
    NSBezierPath(roundedRect: NSRect(x: 0, y: 0, width: 400, height: 180), xRadius: 10, yRadius: 10).fill()
    mark(x: 14, y: 148, size: 20)
    text("Valongo Audio", x: 42, y: 150, size: 13, weight: .bold, color: .white)
    // Each crop has the same 116:80 aspect ratio as its frame.
    card("docs/img/trado-drummer.png", crop: NSRect(x: 0, y: 150, width: 870, height: 600),
         frame: NSRect(x: 14, y: 58, width: 116, height: 80), name: "Trado", line: "drum sequencer", stacked: true)
    card("docs/img/casal-screen.png", crop: NSRect(x: 0, y: 300, width: 1450, height: 1000),
         frame: NSRect(x: 142, y: 58, width: 116, height: 80), name: "Casal", line: "chords & bass", stacked: true)
    card("docs/img/reza-kit.png", crop: NSRect(x: 20, y: 240, width: 1160, height: 800),
         frame: NSRect(x: 270, y: 58, width: 116, height: 80), name: "Reza", line: "drum synth", stacked: true)
}

// Pages ----------------------------------------------------------------------

let body = NSFont.systemFont(ofSize: 13), bold = NSFont.systemFont(ofSize: 13, weight: .bold)
let small = NSFont.systemFont(ofSize: 11), mono = NSFont.monospacedSystemFont(ofSize: 10, weight: .regular)
let muted = NSColor(srgbRed: 0.52, green: 0.52, blue: 0.54, alpha: 1)
let accent = NSColor(srgbRed: 0.76, green: 0.49, blue: 0.09, alpha: 1)  // readable on light and dark

func run(_ s: String, _ font: NSFont = body, _ extra: [NSAttributedString.Key: Any] = [:]) -> NSAttributedString {
    NSAttributedString(string: s, attributes: extra.merging([.font: font]) { a, _ in a })
}

func paragraph(_ runs: [NSAttributedString], after: CGFloat = 9, indent: CGFloat = 0) -> NSAttributedString {
    let p = NSMutableAttributedString()
    runs.forEach { p.append($0) }
    p.append(run("\n"))
    let style = NSMutableParagraphStyle()
    style.paragraphSpacing = after
    style.headIndent = indent
    style.tabStops = [NSTextTab(textAlignment: .left, location: indent)]
    p.addAttribute(.paragraphStyle, value: style, range: NSRange(location: 0, length: p.length))
    return p
}

func save(_ name: String, _ parts: [NSAttributedString]) {
    let doc = NSMutableAttributedString()
    parts.forEach { doc.append($0) }
    let data = try! doc.data(from: NSRange(location: 0, length: doc.length),
                             documentAttributes: [.documentType: NSAttributedString.DocumentType.rtfd])
    try! data.write(to: URL(fileURLWithPath: "\(outDir)/\(name)"))
}

func banner(_ file: String, height: CGFloat) -> NSTextAttachment {
    let data = try! Data(contentsOf: URL(fileURLWithPath: "\(outDir)/\(file)"))
    let wrapper = FileWrapper(regularFileWithContents: data)
    wrapper.preferredFilename = file
    let attachment = NSTextAttachment(fileWrapper: wrapper)
    attachment.bounds = NSRect(x: 0, y: 0, width: 384, height: 384 * height / 400)
    return attachment
}

// The installer built with Reza (--reza-build) shows welcome-reza.rtfd and conclusion-reza.rtfd; without Reza, the originals.
func welcomeHead(reza: Bool) -> [NSAttributedString] { [
    paragraph([NSAttributedString(attachment: banner(reza ? "banner-reza.png" : "banner.png", height: reza ? 180 : 168))], after: 12),
    paragraph([run(reza ? "Free, open-source plug-ins for your DAW. " : "Two free, open-source MIDI plug-ins for your DAW. "), run("Trado", bold),
               run(" plays your drum instrument and "), run("Casal", bold),
               run(" plays your synth or piano, as VST3 and Audio Unit MIDI FX.")]),
] }
let welcomeTail = [
    paragraph([run("Pazo", bold), run(" is optional: it connects your AI assistant to both. It needs internet "
               + "and may make the progress bar pause for a few minutes while it downloads.")]),
    paragraph([run("Apple Silicon and Intel · macOS 10.15 or later", small, [.foregroundColor: muted])]),
]
save("welcome.rtfd", welcomeHead(reza: false) + welcomeTail)
save("welcome-reza.rtfd", welcomeHead(reza: true) + [
    paragraph([run("Reza", bold), run(" is a drum synthesizer with five engines, installed with Trado and Casal "
               + "(untick it on the Customize screen if you do not want it). Guide: "),
               run("valongoaudio.com/docs/reza", body, [.link: URL(string: "https://valongoaudio.com/docs/reza/")!])]),
] + welcomeTail)

func step(_ n: Int, _ runs: [NSAttributedString]) -> NSAttributedString {
    paragraph([run("\(n)", bold, [.foregroundColor: accent]), run("\t")] + runs, indent: 18)
}
func command(_ label: String, _ line: String) -> [NSAttributedString] {
    [paragraph([run(label, small, [.foregroundColor: muted])], after: 1),
     paragraph([run(line, mono)], after: 7)]
}

func conclusionPages(reza: Bool) -> [NSAttributedString] {
    [paragraph([run("The plug-ins are installed", NSFont.systemFont(ofSize: 17, weight: .semibold))], after: 12),
     step(1, [run("Restart your DAW", bold), run(" so it finds them. In Logic Pro they are in the MIDI FX slot, "
              + "under Audio Units → Valongo Audio.")]),
     step(2, [run("Put "), run("Trado", bold), run(" before your drum instrument or "), run("Casal", bold),
              run(" before your synth, turn on Sync and press play.")])]
    + (reza ? [step(3, [run("If you kept Reza selected", bold), run(", load it as an instrument on a MIDI track. Its factory kits "
                 + "and voices are also copied to Valongo Audio/Reza in your Application Support folder.")])] : [])
    + [step(reza ? 4 : 3, [run("If you kept Pazo selected", bold), run(", restart your AI app and ask it to run "),
              run("doctor", mono), run(". If its setup could not finish, a note opens on screen.")]),
       paragraph([run("Guides: "), run("valongoaudio.com/docs", body, [.link: URL(string: "https://valongoaudio.com/docs/")!])]
                 + (reza ? [run(" · Reza: "), run("valongoaudio.com/docs/reza", body, [.link: URL(string: "https://valongoaudio.com/docs/reza/")!])] : []),
                 after: 12)]
    + command("To run Pazo setup again, in Terminal:",
              "bash \"/Library/Application Support/Valongo Audio/pazo/install-pazo.sh\"")
    + command("To uninstall (your songs, kits, " + (reza ? "voices, " : "") + "presets and settings are kept):",
              "sudo bash \"/Library/Application Support/Valongo Audio/uninstall.sh\"")
}
save("conclusion.rtfd", conclusionPages(reza: false))
save("conclusion-reza.rtfd", conclusionPages(reza: true))
