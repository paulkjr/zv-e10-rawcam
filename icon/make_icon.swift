// Draws the RawCam icon: a metal lens with aperture blades, red light in the glass, and half of Paul's Okie dial around it.
// make_icon.swift <out folder>   writes dial.png, lens.png, iris.png, dot.png (layers) and icon_1024.png (all together)
import AppKit
import CoreImage
let N: CGFloat = 1024, C = CGPoint(x: 512, y: 516), out = CommandLine.arguments.count > 1 ? CommandLine.arguments[1] : "."
let cs = CGColorSpace(name: CGColorSpace.sRGB)!, ci = CIContext()
let RED = 0xFF453A, TICK = 0xEBC8D0, all = CGRect(x: 0, y: 0, width: N, height: N)
func rgb(_ v: Int, _ a: CGFloat = 1) -> CGColor { CGColor(colorSpace: cs, components: [CGFloat(v >> 16) / 255, CGFloat(v >> 8 & 255) / 255, CGFloat(v & 255) / 255, a])! }
func grey(_ g: CGFloat, _ a: CGFloat = 1) -> CGColor { CGColor(colorSpace: cs, components: [g, g * 1.005, g * 1.03, a])! }
func layer(_ f: (CGContext) -> Void) -> CGImage {
    let c = CGContext(data: nil, width: Int(N), height: Int(N), bitsPerComponent: 8, bytesPerRow: 0, space: cs, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    c.setLineCap(.round); c.setLineJoin(.round); f(c); return c.makeImage()!
}
func blur(_ i: CGImage, _ r: CGFloat) -> CGImage { let q = CIImage(cgImage: i); return ci.createCGImage(q.clampedToExtent().applyingGaussianBlur(sigma: r).cropped(to: q.extent), from: q.extent, format: .RGBA8, colorSpace: cs)! }
func grad(_ s: [(CGColor, CGFloat)]) -> CGGradient { CGGradient(colorsSpace: cs, colors: s.map { $0.0 } as CFArray, locations: s.map { $0.1 })! }
func circle(_ r: CGFloat, _ c: CGPoint = C) -> CGRect { CGRect(x: c.x - r, y: c.y - r, width: 2 * r, height: 2 * r) }
func pol(_ r: CGFloat, _ deg: CGFloat, _ c: CGPoint = C) -> CGPoint { CGPoint(x: c.x + cos(deg * .pi / 180) * r, y: c.y + sin(deg * .pi / 180) * r) }
let FULL: CGGradientDrawingOptions = [.drawsBeforeStartLocation, .drawsAfterEndLocation]

let back = layer { c in c.drawLinearGradient(grad([(rgb(0x33353C), 0), (rgb(0x1C1E23), 0.5), (rgb(0x131518), 1)]), start: CGPoint(x: 400, y: N), end: CGPoint(x: 620, y: 0), options: FULL) }

// ---- half of the dial: red rim, pink ticks inside it, every 5th is long
let A0: CGFloat = 221, A1: CGFloat = 50, RIM: CGFloat = 412, steps = 35
let rim = layer { c in c.setStrokeColor(rgb(RED)); c.setLineWidth(17); c.addArc(center: C, radius: RIM, startAngle: A0 * .pi / 180, endAngle: A1 * .pi / 180, clockwise: true); c.strokePath() }
let dial = layer { c in
    c.setAlpha(0.55); c.draw(blur(rim, 30), in: all); c.setAlpha(0.6); c.draw(blur(rim, 9), in: all); c.setAlpha(1); c.draw(rim, in: all)
    for i in 0...steps { let long = i % 5 == 0, a = A0 + (A1 - A0) * CGFloat(i) / CGFloat(steps)
        c.setStrokeColor(rgb(TICK, long ? 1 : 0.6)); c.setLineWidth(long ? 11 : 8); c.move(to: pol(long ? 322 : 345, a)); c.addLine(to: pol(382, a)); c.strokePath() }
}
let P = pol(450, 43.5), spot = layer { c in c.setFillColor(rgb(0xFF5A4E)); c.fillEllipse(in: circle(23, P)) }
let dot = layer { c in c.setAlpha(0.75); c.draw(blur(spot, 24), in: all); c.setAlpha(1); c.draw(spot, in: all) }

// ---- the metal ring
let OUT: CGFloat = 288, IN: CGFloat = 226, GLASS: CGFloat = 209
func ringPath(_ a: CGFloat, _ b: CGFloat) -> CGPath { let p = CGMutablePath(); p.addEllipse(in: circle(a)); p.addEllipse(in: circle(b)); return p }
let lens = layer { c in
    c.saveGState(); c.setShadow(offset: CGSize(width: 0, height: -26), blur: 60, color: rgb(0, 0.8)); c.setFillColor(rgb(0x0A0B0D)); c.fillEllipse(in: circle(OUT)); c.restoreGState()
    c.saveGState(); c.addPath(ringPath(OUT, IN)); c.clip(using: .evenOdd)
    let g: [(CGFloat, CGFloat)] = [(0.13, 0), (0.17, 0.08), (0.44, 0.18), (0.60, 0.24), (0.34, 0.30), (0.14, 0.40), (0.10, 0.50), (0.14, 0.60), (0.36, 0.69), (0.66, 0.76), (0.30, 0.83), (0.14, 0.92), (0.13, 1)]
    c.setLineCap(.butt); c.setLineWidth(OUT - IN + 4)
    for i in 0..<1440 { let t = CGFloat(i) / 1440, k = max(1, g.firstIndex { $0.1 >= t } ?? 1), f = (t - g[k - 1].1) / (g[k].1 - g[k - 1].1), e = f * f * (3 - 2 * f); c.setStrokeColor(grey(g[k - 1].0 + (g[k].0 - g[k - 1].0) * e)); c.addArc(center: C, radius: (OUT + IN) / 2, startAngle: t * 2 * .pi, endAngle: (t + 1.6 / 1440) * 2 * .pi, clockwise: false); c.strokePath() }      // light that runs around the ring
    var seed: UInt32 = 7; func rnd() -> CGFloat { seed = seed &* 1664525 &+ 1013904223; return CGFloat(seed >> 8) / CGFloat(1 << 24) }
    var r = IN; while r < OUT { let v = rnd(); c.setStrokeColor(v > 0.5 ? grey(1, (v - 0.5) * 0.13) : rgb(0, (0.5 - v) * 0.34)); c.setLineWidth(1.3); c.strokeEllipse(in: circle(r)); r += 1.3 }      // brushed metal
    c.drawRadialGradient(grad([(rgb(0, 0.45), 0), (rgb(0, 0), 0.3), (rgb(0, 0), 0.72), (rgb(0, 0.4), 1)]), startCenter: C, startRadius: IN, endCenter: C, endRadius: OUT, options: [])
    c.restoreGState()
    c.setLineWidth(3.5); c.saveGState(); c.addPath(ringPath(OUT, OUT - 4)); c.clip(using: .evenOdd); c.drawLinearGradient(grad([(grey(1, 0.62), 0), (grey(1, 0.12), 0.5), (grey(1, 0.34), 1)]), start: CGPoint(x: 512, y: C.y + OUT), end: CGPoint(x: 512, y: C.y - OUT), options: FULL); c.restoreGState()
    c.saveGState(); c.addPath(ringPath(IN + 5, IN)); c.clip(using: .evenOdd); c.drawLinearGradient(grad([(grey(1, 0.10), 0), (grey(1, 0.16), 0.55), (grey(1, 0.85), 1)]), start: CGPoint(x: 512, y: C.y + IN), end: CGPoint(x: 512, y: C.y - IN), options: FULL); c.restoreGState()
    c.setFillColor(rgb(0x050506)); c.fillEllipse(in: circle(IN)); c.setStrokeColor(rgb(0xFF453A, 0.20)); c.setLineWidth(3); c.strokeEllipse(in: circle(GLASS + 3))
}

// ---- six blades around a six-sided opening: blade i lies on blade i-1, its straight edge runs from the rim (R) past V[i] to V[i+1]
let H: CGFloat = 111, V = (0..<6).map { pol(H, 118 - 60 * CGFloat($0)) }
let R: [CGPoint] = (0..<6).map { i in let a = V[i], b = V[(i + 1) % 6], L = hypot(a.x - b.x, a.y - b.y), u = CGPoint(x: (a.x - b.x) / L, y: (a.y - b.y) / L), q = CGPoint(x: a.x - C.x, y: a.y - C.y), k = q.x * u.x + q.y * u.y, t = -k + sqrt(k * k - (q.x * q.x + q.y * q.y) + GLASS * GLASS); return CGPoint(x: a.x + u.x * t, y: a.y + u.y * t) }
func ang(_ p: CGPoint) -> CGFloat { atan2(p.y - C.y, p.x - C.x) }
func blade(_ i: Int) -> CGPath { let j = (i + 1) % 6, p = CGMutablePath(); p.move(to: R[i]); p.addLine(to: V[j]); p.addLine(to: R[j]); p.addArc(center: C, radius: GLASS, startAngle: ang(R[j]), endAngle: ang(R[i]), clockwise: false); p.closeSubpath(); return p }
let lit: [CGFloat] = [0.56, 0.62, 0.50, 0.66, 0.56, 0.52]
let iris = layer { c in
    c.addEllipse(in: circle(GLASS)); c.clip()
    c.setFillColor(rgb(0x070506)); c.fill(all)
    let g = CGPoint(x: C.x + 28, y: C.y - 46); c.drawRadialGradient(grad([(rgb(0xFF4A3A, 0.95), 0), (rgb(0xD8261C, 0.78), 0.28), (rgb(0x7A100C, 0.38), 0.62), (rgb(0x300505, 0), 1)]), startCenter: g, startRadius: 0, endCenter: g, endRadius: 104, options: [])      // red light deep in the lens
    for i in 0..<6 { let j = (i + 1) % 6, m = CGPoint(x: (V[i].x + V[j].x) / 2, y: (V[i].y + V[j].y) / 2), o = CGPoint(x: C.x + (m.x - C.x) / hypot(m.x - C.x, m.y - C.y) * (GLASS + 10), y: C.y + (m.y - C.y) / hypot(m.x - C.x, m.y - C.y) * (GLASS + 10))
        c.saveGState(); c.addPath(blade(i)); c.clip(); c.drawLinearGradient(grad([(grey(lit[i]), 0), (grey(lit[i] * 0.55), 0.42), (grey(lit[i] * 0.22), 1)]), start: m, end: o, options: FULL)
        let s = layer { d in d.setStrokeColor(rgb(0, 1)); d.setLineWidth(20); d.move(to: R[j]); d.addLine(to: V[j]); d.strokePath() }; c.setAlpha(0.62); c.draw(blur(s, 13), in: all); c.setAlpha(1)      // shadow of the next blade
        c.restoreGState() }
    for i in 0..<6 { let j = (i + 1) % 6; c.setLineCap(.butt); c.setStrokeColor(rgb(0, 0.55)); c.setLineWidth(5); c.move(to: R[i]); c.addLine(to: V[j]); c.strokePath(); c.setStrokeColor(grey(0.93, 0.85)); c.setLineWidth(2.4); c.move(to: R[i]); c.addLine(to: V[j]); c.strokePath() }
    c.setBlendMode(.plusLighter); c.drawRadialGradient(grad([(rgb(0xFF3A2C, 0.16), 0), (rgb(0xFF3A2C, 0.12), 0.5), (rgb(0xFF3A2C, 0), 1)]), startCenter: CGPoint(x: C.x + 24, y: C.y - 40), startRadius: 0, endCenter: CGPoint(x: C.x + 24, y: C.y - 40), endRadius: 170, options: [])      // the light also touches the blades
    c.setBlendMode(.normal); c.drawRadialGradient(grad([(rgb(0, 0), 0), (rgb(0, 0.12), 0.7), (rgb(0x080304, 0.72), 1)]), startCenter: C, startRadius: 60, endCenter: C, endRadius: GLASS, options: FULL)
    // reflection top left, like the picture, in red
    c.setBlendMode(.screen)
    let wide = layer { d in d.setStrokeColor(rgb(0xFF3B2E, 0.95)); d.setLineWidth(58); d.addArc(center: C, radius: 158, startAngle: .pi * 0.61, endAngle: .pi * 0.80, clockwise: false); d.strokePath() }
    let core = layer { d in d.setStrokeColor(rgb(0xFFD9D0, 0.95)); d.setLineWidth(22); d.addArc(center: C, radius: 172, startAngle: .pi * 0.645, endAngle: .pi * 0.765, clockwise: false); d.strokePath() }
    c.draw(blur(wide, 21), in: all); c.draw(blur(core, 10), in: all); c.setBlendMode(.normal)
    c.setStrokeColor(rgb(0, 0.7)); c.setLineWidth(9); c.strokeEllipse(in: circle(GLASS - 2))
}
func save(_ i: CGImage, _ n: String) { let d = CGImageDestinationCreateWithURL(URL(fileURLWithPath: out + "/" + n) as CFURL, "public.png" as CFString, 1, nil)!; CGImageDestinationAddImage(d, i, nil); CGImageDestinationFinalize(d) }
for (i, n) in [(dial, "dial.png"), (lens, "lens.png"), (iris, "iris.png"), (dot, "dot.png")] { save(i, n) }
save(layer { c in for i in [back, dial, dot, lens, iris] { c.draw(i, in: all) } }, "icon_1024.png")
