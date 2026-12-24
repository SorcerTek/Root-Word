// Waymarks, the map pictures: land, sea, hills and rivers as small square tiles,
// without names (Root Word writes those itself, so they stay sharp at any size).
//
//   swiftc -O make_maptiles.swift -o make_maptiles     (macOS)
//   ./make_maptiles <Natural Earth folder> <terrain.bin> <out waymarks.map> [preview folder]
//
// The Natural Earth folder (public domain, naturalearthdata.com) holds the unzipped
// 1:10m sets ne_10m_coastline, ne_10m_lakes, ne_10m_rivers_lake_centerlines and SR_HR,
// each in a folder of its own name. terrain.bin is from make_terrain.py.
//
// Tiles are 256 x 256 JPEGs in the usual web map squares (Web Mercator). FORMAT.md
// describes waymarks.map.
import AppKit
import ImageIO
import UniformTypeIdentifiers

let args = CommandLine.arguments
let ne = args[1]
func read(_ p: String) -> Data { try! Data(contentsOf: URL(fileURLWithPath: p), options: .alwaysMapped) }

// ---- Natural Earth shapes: lists of (lon, lat) ----
struct Shape { var parts: [[(Double, Double)]]; var fields: [String: String] }
func shapes(_ name: String) -> [Shape] {
  let b = read("\(ne)/\(name)/\(name).shp"), d = read("\(ne)/\(name)/\(name).dbf")
  func le32(_ x: Data, _ o: Int) -> Int { Int(x.subdata(in: o..<o + 4).withUnsafeBytes { $0.loadUnaligned(as: Int32.self) }) }
  func be32(_ o: Int) -> Int { Int(b.subdata(in: o..<o + 4).withUnsafeBytes { Int32(bigEndian: $0.loadUnaligned(as: Int32.self)) }) }
  func dbl(_ o: Int) -> Double { b.subdata(in: o..<o + 8).withUnsafeBytes { $0.loadUnaligned(as: Double.self) } }
  let head = Int(d[8]) | Int(d[9]) << 8, size = Int(d[10]) | Int(d[11]) << 8
  var cols: [(String, Int, Int)] = [], at = 1, o = 32
  while d[o] != 13 {
    let n = String(decoding: d[o..<o + 11].prefix { $0 != 0 }, as: UTF8.self)
    cols.append((n.lowercased(), at, Int(d[o + 16]))); at += Int(d[o + 16]); o += 32
  }
  var out: [Shape] = [], p = 100, i = 0
  while p < b.count {
    let len = be32(p + 4) * 2, q = p + 8
    var s = Shape(parts: [], fields: [:])
    if le32(b, q) != 0 {
      let np = le32(b, q + 36), n = le32(b, q + 40), pts = q + 44 + np * 4
      for k in 0..<np {
        let a = le32(b, q + 44 + k * 4), z = k + 1 < np ? le32(b, q + 48 + k * 4) : n
        s.parts.append((a..<z).map { (dbl(pts + $0 * 16), dbl(pts + $0 * 16 + 8)) })
      }
    }
    for (n, a, l) in cols {
      let r = head + i * size + a
      s.fields[n] = String(decoding: d[r..<r + l], as: UTF8.self).trimmingCharacters(in: .whitespaces)
    }
    out.append(s); p = q + len; i += 1
  }
  return out
}
let coast = shapes("ne_10m_coastline"), lakes = shapes("ne_10m_lakes"), rivers = shapes("ne_10m_rivers_lake_centerlines")

// The coast comes in pieces; join each to the nearest loose end until it closes.
// Asia runs on past 180 degrees rather than jumping to -180.
let outlines: [[(Double, Double)]] = {
  typealias P = (Double, Double)
  func off(_ a: P, _ b: P) -> (Double, Double) {   // distance, and the turn of the world that brings b beside a
    let turn = ((a.0 - b.0) / 360).rounded() * 360
    return (hypot(a.0 - b.0 - turn, a.1 - b.1), turn)
  }
  var loose: [[P]] = [], done: [[P]] = []
  for c in coast { for p in c.parts where p.count > 1 && p[0].1 > -60 {
    if off(p.first!, p.last!).0 < 1e-6 { done.append(p) } else { loose.append(p) }
  } }
  while var line = loose.popLast() {
    while !loose.isEmpty {
      let end = line.last!, own = off(end, line.first!).0
      let best = loose.indices.flatMap { i in [(off(end, loose[i].first!).0, i, false), (off(end, loose[i].last!).0, i, true)] }.min { $0.0 < $1.0 }!
      if own <= best.0 { break }
      let next = best.2 ? loose.remove(at: best.1).reversed() : loose.remove(at: best.1), turn = off(end, next.first!).1
      line += next.map { ($0.0 + turn, $0.1) }
    }
    done.append(line)
  }
  return done
}()

// ---- Shaded relief of the world, 60 dots to a degree ----
let srW = 21600, srH = 10800
let srFile = read("\(ne)/SR_HR/SR_HR.tif")
let sr: [UInt8] = {   // uncompressed, one strip per row
  func le(_ o: Int, _ n: Int) -> Int { (0..<n).reduce(0) { $0 | Int(srFile[o + $1]) << (8 * $1) } }
  let ifd = le(4, 4); var strips = 0
  for i in 0..<le(ifd, 2) where le(ifd + 2 + i * 12, 2) == 273 { strips = le(ifd + 10 + i * 12, 4) }
  var a = [UInt8](repeating: 0, count: srW * srH)
  for y in 0..<srH { let o = le(strips + y * 4, 4); srFile.copyBytes(to: &a[y * srW], from: o..<o + srW) }
  return a
}()
func relief(_ lon: Double, _ lat: Double) -> Double {
  let x = (lon + 180) * 60 - 0.5, y = (90 - lat) * 60 - 0.5
  let i = Int(x), j = Int(y), u = x - Double(i), v = y - Double(j)
  func g(_ a: Int, _ b: Int) -> Double { Double(sr[min(max(b, 0), srH - 1) * srW + min(max(a, 0), srW - 1)]) }
  return (g(i, j) * (1 - u) + g(i + 1, j) * u) * (1 - v) + (g(i, j + 1) * (1 - u) + g(i + 1, j + 1) * u) * v
}

// ---- The Holy Land's heights ----
struct Grid { var w: Int, h: Int, step: Double, z: [Float], wet: [Float] }
let tb = read(args[2])
func ti(_ o: Int) -> Int { Int(tb.subdata(in: o..<o + 4).withUnsafeBytes { $0.loadUnaligned(as: Int32.self) }) }
let west = Double(ti(4)), north = Double(ti(8)), tw = ti(12), th = ti(16)
let east = west + Double(tw) / 1200, south = north - Double(th) / 1200
var pyramid: [Grid] = {
  var z = [Float](repeating: 0, count: tw * th), wet = z
  let h: [Int16] = tb.subdata(in: 20..<20 + tw * th * 2).withUnsafeBytes { $0.bindMemory(to: Int16.self).map { $0 == -32768 ? 0 : $0 } }   // no square: open sea
  for y in 0..<th { for x in 0..<tw {
    let i = y * tw + x, v = h[i]
    z[i] = Float(v) / 10
    let lon = west + Double(x) / 1200, lat = north - Double(y) / 1200
    // The Dead Sea has shrunk in the last century; draw it at its older, fuller level.
    if lon > 35.3 && lon < 35.62 && lat > 30.95 && lat < 31.82 && v < -3910 { wet[i] = 1; continue }
    // Water was levelled in the heights, so it is perfectly flat there.
    if v == 0 || v < -1900 {
      var flat = true
      for b in max(y - 1, 0)...min(y + 1, th - 1) { for a in max(x - 1, 0)...min(x + 1, tw - 1) where h[b * tw + a] != v { flat = false } }
      if flat { wet[i] = 1 }
    }
  } }
  var out = [Grid(w: tw, h: th, step: 1.0 / 1200, z: z, wet: wet)]
  for _ in 0..<3 {
    let g = out.last!, w = g.w / 2, hh = g.h / 2
    var a = [Float](repeating: 0, count: w * hh), b = a
    for y in 0..<hh { for x in 0..<w {
      let i = 2 * y * g.w + 2 * x
      a[y * w + x] = (g.z[i] + g.z[i + 1] + g.z[i + g.w] + g.z[i + g.w + 1]) / 4
      b[y * w + x] = (g.wet[i] + g.wet[i + 1] + g.wet[i + g.w] + g.wet[i + g.w + 1]) / 4
    } }
    out.append(Grid(w: w, h: hh, step: g.step * 2, z: a, wet: b))
  }
  return out
}()

// ---- Colours ----
typealias RGB = (Double, Double, Double)
func mix(_ a: RGB, _ b: RGB, _ t: Double) -> RGB { (a.0 + (b.0 - a.0) * t, a.1 + (b.1 - a.1) * t, a.2 + (b.2 - a.2) * t) }
let sea: RGB = (176, 203, 209), parchment: RGB = (238, 227, 196)
let tints: [(Double, RGB)] = [(-430, (196, 209, 172)), (-150, (209, 217, 180)), (0, (218, 223, 187)), (250, (231, 226, 191)),
                              (600, (238, 224, 188)), (1000, (230, 208, 169)), (1600, (214, 188, 151)), (2300, (226, 213, 194)), (2900, (250, 249, 246))]
func tint(_ z: Double) -> RGB {
  for i in 1..<tints.count where z < tints[i].0 { return mix(tints[i - 1].1, tints[i].1, max(0, (z - tints[i - 1].0) / (tints[i].0 - tints[i - 1].0))) }
  return tints.last!.1
}

// ---- One zoom level ----
func mx(_ lon: Double, _ n: Double) -> Double { (lon + 180) / 360 * n }
func my(_ lat: Double, _ n: Double) -> Double { (1 - asinh(tan(lat * .pi / 180)) / .pi) / 2 * n }
var tiles: [(UInt32, Data)] = []

func level(_ zoom: Int, _ w: Double, _ s: Double, _ e: Double, _ nth: Double, fine: Bool) {
  let n = Double(256 << zoom)
  let x0 = Int(mx(w, n)) / 256 * 256, x1 = (Int(mx(e, n)) + 255) / 256 * 256
  let y0 = Int(my(nth, n)) / 256 * 256, y1 = (Int(my(s, n)) + 255) / 256 * 256
  let W = x1 - x0, H = y1 - y0
  func pt(_ p: (Double, Double)) -> CGPoint { CGPoint(x: mx(p.0, n) - Double(x0), y: Double(H) - (my(min(max(p.1, -85), 85), n) - Double(y0))) }
  func path(_ parts: [[(Double, Double)]], close: Bool) -> CGPath {
    let c = CGMutablePath()
    for p in parts { c.addLines(between: p.map(pt)); if close { c.closeSubpath() } }
    return c
  }
  // land (closed coast lines) minus lakes
  let gray = CGContext(data: nil, width: W, height: H, bitsPerComponent: 8, bytesPerRow: W, space: CGColorSpaceCreateDeviceGray(), bitmapInfo: 0)!
  gray.setFillColor(gray: 0, alpha: 1); gray.fill(CGRect(x: 0, y: 0, width: W, height: H))
  gray.setFillColor(gray: 1, alpha: 1)
  gray.addPath(path(outlines, close: true)); gray.fillPath(using: .evenOdd)   // the Caspian is a hole in Asia
  gray.setFillColor(gray: 0, alpha: 1)
  for l in lakes where !["Reservoir"].contains(l.fields["featurecla"] ?? "") { gray.addPath(path(l.parts, close: true)); gray.fillPath(using: .evenOdd) }
  let land = gray.data!.assumingMemoryBound(to: UInt8.self)

  let deg = 360 / n                                            // one dot, in degrees
  let g = pyramid[min(3, max(0, Int(log2(deg * 1200) + 0.5)))]
  var px = [UInt8](repeating: 255, count: W * H * 4)
  px.withUnsafeMutableBufferPointer { out in
    let out = out
    DispatchQueue.concurrentPerform(iterations: H) { y in
      let lat = atan(sinh(.pi * (1 - 2 * (Double(y + y0) + 0.5) / n))) * 180 / .pi
      for x in 0..<W {
        let lon = (Double(x + x0) + 0.5) * deg - 180
        // far view: parchment with the world's shaded relief
        let shade = min(1.12, max(0.55, 1 + (relief(lon, lat) - 206) / 150))
        let k = Double(land[y * W + x]) / 255
        var c: RGB = mix(sea, (parchment.0 * shade, parchment.1 * shade, parchment.2 * shade), k)
        // near view: the Holy Land from its heights, fading in at the edge of the squares
        let edge = min(lon - west, east - lon, lat - south, north - lat)
        if fine && edge > 0.02 {
          let gx = (lon - west) / g.step - 0.5, gy = (north - lat) / g.step - 0.5
          let i = min(max(Int(gx), 1), g.w - 3), j = min(max(Int(gy), 1), g.h - 3), u = Float(gx - Double(i)), v = Float(gy - Double(j))
          func at(_ a: [Float], _ dx: Int, _ dy: Int) -> Float {
            let o = (j + dy) * g.w + i + dx
            return (a[o] * (1 - u) + a[o + 1] * u) * (1 - v) + (a[o + g.w] * (1 - u) + a[o + g.w + 1] * u) * v
          }
          let m = Float(g.step * 111320)
          let dx = (at(g.z, 1, 0) - at(g.z, -1, 0)) / (2 * m * Float(cos(lat * .pi / 180))), dy = (at(g.z, 0, 1) - at(g.z, 0, -1)) / (2 * m)
          let up: Float = 2.2 + Float(log2(g.step * 1200)) * 0.5     // hills are drawn steeper from far away
          let nx = -dx * up, ny = -dy * up, len = sqrt(nx * nx + ny * ny + 1)
          let light = Double((-0.5 * nx - 0.5 * ny + 0.7071) / len) / 0.7071   // from the north-west; 1 on level ground
          let s = min(1.16, max(0.5, 1 + (light - 1) * 0.75))
          let t = tint(Double(at(g.z, 0, 0)))
          let near = mix((t.0 * s, t.1 * s, t.2 * s), sea, Double(min(1, max(0, at(g.wet, 0, 0)))))
          c = mix(c, near, min(1, (edge - 0.02) / 0.6))
        }
        let o = (y * W + x) * 4
        out[o] = UInt8(min(255, max(0, c.0))); out[o + 1] = UInt8(min(255, max(0, c.1))); out[o + 2] = UInt8(min(255, max(0, c.2)))
      }
    }
  }
  let cs = CGColorSpace(name: CGColorSpace.sRGB)!
  let ctx = CGContext(data: &px, width: W, height: H, bitsPerComponent: 8, bytesPerRow: W * 4, space: cs, bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)!
  ctx.setLineJoin(.round); ctx.setLineCap(.round)
  // rivers
  ctx.setStrokeColor(red: 0.49, green: 0.66, blue: 0.71, alpha: 1)
  for r in rivers {
    let f = r.fields, cls = f["featurecla"] ?? "", rank = Double(f["scalerank"] ?? "9") ?? 9
    // Canals are modern (the Suez Canal, and one near it that is not marked as a canal).
    let modern = r.parts.allSatisfy { $0.allSatisfy { $0.0 > 31.15 && $0.0 < 32.75 && $0.1 > 29.85 && $0.1 < 31.35 } } && !(f["name"] ?? "").contains("Nile") && !(f["name"] ?? "").contains("Damietta")
    let holyLand = fine && r.parts.joined().contains { $0.0 > west && $0.0 < east && $0.1 > south && $0.1 < north }
    // The Jordan's line goes on through the Dead Sea; leave that piece out.
    let parts = r.parts.filter { !$0.allSatisfy { $0.0 > 35.3 && $0.0 < 35.62 && $0.1 > 30.95 && $0.1 < 31.8 } }
    if cls.contains("Canal") || modern || (holyLand && cls.contains("Lake Centerline")) || rank > Double(zoom) + 3 { continue }
    ctx.setLineWidth(max(0.7, min(4, (Double(zoom) - 1) * 0.36 - rank * 0.13)))
    ctx.addPath(path(parts, close: false)); ctx.strokePath()
  }
  // Rivers run on through today's reservoirs, which are left out, but not through lakes.
  ctx.setFillColor(red: sea.0 / 255, green: sea.1 / 255, blue: sea.2 / 255, alpha: 1)
  for l in lakes where l.fields["featurecla"] != "Reservoir" && !(fine && l.parts.joined().contains { $0.0 > west && $0.0 < east && $0.1 > south && $0.1 < north }) {
    ctx.addPath(path(l.parts, close: true)); ctx.fillPath(using: .evenOdd)
  }
  // a thin shore line for the far view
  ctx.setStrokeColor(red: 0.42, green: 0.55, blue: 0.58, alpha: 0.75); ctx.setLineWidth(0.8)
  if !fine { for c in coast { ctx.addPath(path(c.parts, close: false)) }; for l in lakes where l.fields["featurecla"] != "Reservoir" { ctx.addPath(path(l.parts, close: true)) }; ctx.strokePath() }

  let whole = ctx.makeImage()!
  if args.count > 4 {
    let u = URL(fileURLWithPath: "\(args[4])/z\(zoom).png")
    let d = CGImageDestinationCreateWithURL(u as CFURL, UTType.png.identifier as CFString, 1, nil)!
    CGImageDestinationAddImage(d, whole, nil); CGImageDestinationFinalize(d)
  }
  var made = [(UInt32, Data)?](repeating: nil, count: W / 256 * (H / 256))
  made.withUnsafeMutableBufferPointer { made in
    let made = made
    DispatchQueue.concurrentPerform(iterations: made.count) { i in
      let tx = i % (W / 256), ty = i / (W / 256)
      let d = NSMutableData(), im = whole.cropping(to: CGRect(x: tx * 256, y: ty * 256, width: 256, height: 256))!
      let to = CGImageDestinationCreateWithData(d, UTType.jpeg.identifier as CFString, 1, nil)!
      CGImageDestinationAddImage(to, im, [kCGImageDestinationLossyCompressionQuality: 0.72] as CFDictionary)
      CGImageDestinationFinalize(to)
      made[i] = (UInt32(zoom) << 24 | UInt32(x0 / 256 + tx) << 12 | UInt32(y0 / 256 + ty), d as Data)
    }
  }
  tiles += made.map { $0! }
  print("zoom \(zoom): \(W) x \(H), \(made.count) tiles, \(made.reduce(0) { $0 + $1!.1.count } / 1024) KB")
}

// The whole Bible world, from Spain to India, then the Holy Land close up.
for z in 3...7 { level(z, -10, 8, 74, 50, fine: z == 7) }
for z in 8...11 { level(z, west + 0.02, south + 0.02, east - 0.02, north - 0.02, fine: true) }

tiles.sort { $0.0 < $1.0 }
var file = Data("SKW1".utf8), at = UInt32(8 + tiles.count * 12)
func put(_ v: UInt32) { withUnsafeBytes(of: v.littleEndian) { file.append(contentsOf: $0) } }
put(UInt32(tiles.count))
for (k, d) in tiles { put(k); put(at); put(UInt32(d.count)); at += UInt32(d.count) }
for (_, d) in tiles { file.append(d) }
try! file.write(to: URL(fileURLWithPath: args[3]))
print("\(tiles.count) tiles, \(file.count / 1024) KB")
