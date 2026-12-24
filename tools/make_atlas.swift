// Root Word - Waymarks: the old maps, from George Adam Smith's Atlas of the Historical
// Geography of the Holy Land (1915; public domain), scanned by the Internet Archive.
//
//   xcrun swiftc -O tools/make_atlas.swift -o make_atlas
//   ./make_atlas <folder of the scan's .jp2 pages> <output folder> [preview folder]
//
// Writes atlas.map (the pictures, cut into tiles) and atlas.txt (a line for each
// map: title|years|width|height). tools/FORMAT.md describes both.
import AppKit
import ImageIO

struct Plate { let page: Int; let part: (Double, Double, Double, Double); let title, years: String; var long = 2816 }
let all = (0.0, 0.0, 1.0, 1.0), left = (0.0, 0.0, 0.504, 1.0), right = (0.496, 0.0, 0.504, 1.0)
let plates = [
  Plate(page: 61, part: all, title: "Egypt and Sinai", years: "The Exodus", long: 3584),
  Plate(page: 71, part: all, title: "The land and its roads", years: "Hills, valleys and roads", long: 3456),
  Plate(page: 117, part: left, title: "Before the coming of Israel", years: "1500 to 1250 B.C."),
  Plate(page: 117, part: right, title: "The settlement and the Judges", years: "Before 1050 B.C."),
  Plate(page: 121, part: left, title: "In the time of Saul", years: "About 1020 B.C."),
  Plate(page: 121, part: right, title: "Under David and Solomon", years: "About 1015 to 930 B.C."),
  Plate(page: 125, part: left, title: "In the times of Elijah and Elisha", years: "About 860 to 800 B.C."),
  Plate(page: 125, part: right, title: "From 720 B.C. to the exile of Judah", years: "720 to 586 B.C."),
  Plate(page: 129, part: left, title: "Under the Persians", years: "Ezra and Nehemiah, 538 to 332 B.C."),
  Plate(page: 129, part: right, title: "In the time of the Maccabees", years: "Between the Testaments, 168 to 135 B.C."),
  Plate(page: 137, part: right, title: "Under Herod the Great", years: "When Jesus was born, 31 to 4 B.C."),
  Plate(page: 141, part: left, title: "In the time of Christ", years: "4 B.C. to 37 A.D."),
  Plate(page: 145, part: left, title: "Under the Roman procurators", years: "The book of Acts, 6 to 70 A.D."),
  Plate(page: 149, part: all, title: "Jerusalem at different periods", years: "From David to Herod", long: 3840),
  Plate(page: 157, part: (0, 0, 1, 0.503), title: "St. Paul\u{2019}s travels", years: "The book of Acts", long: 3400),
  Plate(page: 157, part: (0, 0.497, 1, 0.503), title: "Asia Minor and the seven churches", years: "Revelation 2 and 3", long: 3400),
]

let a = CommandLine.arguments, levels = 5, tile = 256
let cs = CGColorSpace(name: CGColorSpace.sRGB)!
func draw(_ img: CGImage, _ w: Int, _ h: Int, canvas: (Int, Int)? = nil) -> CGImage {
  let (cw, ch) = canvas ?? (w, h)
  let c = CGContext(data: nil, width: cw, height: ch, bitsPerComponent: 8, bytesPerRow: 0, space: cs, bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)!
  c.interpolationQuality = .high
  c.setFillColor(red: 0.93, green: 0.88, blue: 0.77, alpha: 1); c.fill(CGRect(x: 0, y: 0, width: cw, height: ch))
  c.draw(img, in: CGRect(x: 0, y: ch - h, width: w, height: h))
  return c.makeImage()!
}
func jpeg(_ img: CGImage, _ q: Double) -> Data {
  let d = NSMutableData(), t = CGImageDestinationCreateWithData(d, "public.jpeg" as CFString, 1, nil)!
  CGImageDestinationAddImage(t, img, [kCGImageDestinationLossyCompressionQuality: q] as CFDictionary)
  CGImageDestinationFinalize(t); return d as Data
}
var tiles = [(UInt32, Data)](), text = "", lock = NSLock()
var lines = [String](repeating: "", count: plates.count)
DispatchQueue.concurrentPerform(iterations: plates.count) { n in
  let p = plates[n], path = a[1] + String(format: "/atlasofhistorica00smit_%04d.jp2", p.page)
  guard let s = CGImageSourceCreateWithURL(URL(fileURLWithPath: path) as CFURL, nil), let page = CGImageSourceCreateImageAtIndex(s, 0, nil) else { fatalError("cannot read " + path) }
  let W = Double(page.width), H = Double(page.height)
  let cut = page.cropping(to: CGRect(x: p.part.0 * W, y: p.part.1 * H, width: p.part.2 * W, height: p.part.3 * H).integral)!
  let k = min(1, Double(p.long) / Double(max(cut.width, cut.height)))
  let w = Int(Double(cut.width) * k) / 16 * 16, h = Int(Double(cut.height) * k) / 16 * 16
  var mine = [(UInt32, Data)]()
  let full = draw(cut, w, h)
  for level in 0..<levels {
    let d = 1 << (levels - 1 - level), lw = w / d, lh = h / d
    let nx = (lw + tile - 1) / tile, ny = (lh + tile - 1) / tile
    let img = draw(full, lw, lh, canvas: (nx * tile, ny * tile))
    for y in 0..<ny { for x in 0..<nx {
      let t = img.cropping(to: CGRect(x: x * tile, y: y * tile, width: tile, height: tile))!
      mine.append((UInt32(n * 8 + level) << 24 | UInt32(x) << 12 | UInt32(y), jpeg(t, 0.62)))
    } }
  }
  lock.lock(); tiles += mine; lines[n] = "\(p.title)|\(p.years)|\(w)|\(h)\n"; lock.unlock()
  if a.count > 3 { try! jpeg(draw(full, w / 2, h / 2), 0.8).write(to: URL(fileURLWithPath: a[3] + String(format: "/plate%02d.jpg", n))) }
}
tiles.sort { $0.0 < $1.0 }
var out = Data("SKW1".utf8), at = UInt32(8 + 12 * tiles.count)
func put(_ v: UInt32) { withUnsafeBytes(of: v.littleEndian) { out.append(contentsOf: $0) } }
put(UInt32(tiles.count))
for t in tiles { put(t.0); put(at); put(UInt32(t.1.count)); at += UInt32(t.1.count) }
for t in tiles { out.append(t.1) }
try! out.write(to: URL(fileURLWithPath: a[2] + "/atlas.map"))
try! lines.joined().write(toFile: a[2] + "/atlas.txt", atomically: true, encoding: .utf8)
print("\(plates.count) maps, \(tiles.count) tiles, \(out.count / 1024) KB")
