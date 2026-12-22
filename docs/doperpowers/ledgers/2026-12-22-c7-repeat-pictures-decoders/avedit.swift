// What macOS editors do through AVFoundation: trims, joins, speed changes, exact frame grabs. avedit IN.mp4 A B OUTPREFIX  (the run is frames A...B)
import AVFoundation
import CoreGraphics
let a = CommandLine.arguments, asset = AVURLAsset(url: URL(fileURLWithPath: a[1])), A = Int64(a[2])!, B = Int64(a[3])!, out = a[4]
func t(_ n: Int64) -> CMTime { CMTime(value: n, timescale: 60) }
func export(_ x: AVAsset, _ preset: String, _ range: CMTimeRange?, _ name: String, _ comp: AVVideoComposition? = nil) async {
    let url = URL(fileURLWithPath: "\(out)-\(name).mp4"); try? FileManager.default.removeItem(at: url)
    guard let s = AVAssetExportSession(asset: x, presetName: preset) else { print("\(name) no session"); return }
    if let range { s.timeRange = range }; if let comp { s.videoComposition = comp }
    do { try await s.export(to: url, as: .mp4); print("\(name) done") } catch { print("\(name) FAILED \(error)") }
}
let M = (A + B) / 2
await export(asset, AVAssetExportPresetPassthrough, CMTimeRange(start: t(M), end: t(M + 100)), "pass-start-in-run")
await export(asset, AVAssetExportPresetPassthrough, CMTimeRange(start: .zero, end: t(M)), "pass-end-in-run")
await export(asset, AVAssetExportPresetHighestQuality, CMTimeRange(start: t(M), end: t(B + 20)), "enc-start-in-run")
let v = try await asset.loadTracks(withMediaType: .video)[0]
let join = AVMutableComposition(); let jt = join.addMutableTrack(withMediaType: .video, preferredTrackID: 1)!
try jt.insertTimeRange(CMTimeRange(start: .zero, end: t(M)), of: v, at: .zero)            // cut out the middle of the run
try jt.insertTimeRange(CMTimeRange(start: t(B - 2), end: t(B + 20)), of: v, at: t(M))
await export(join, AVAssetExportPresetHighestQuality, nil, "enc-join-in-run")
for (name, num, den) in [("enc-speed-x2", Int64(1), Int64(2)), ("enc-speed-x0.5", 2, 1)] {
    let c = AVMutableComposition(); let ct = c.addMutableTrack(withMediaType: .video, preferredTrackID: 1)!
    let r = CMTimeRange(start: .zero, end: t(min(B + 21, 240))); try ct.insertTimeRange(r, of: v, at: .zero)
    c.scaleTimeRange(r, toDuration: CMTime(value: r.duration.value * num, timescale: r.duration.timescale * Int32(den)))
    let vc = try await AVMutableVideoComposition.videoComposition(withPropertiesOf: c); vc.frameDuration = t(1)
    await export(c, AVAssetExportPresetHighestQuality, nil, name, vc)
}
let g = AVAssetImageGenerator(asset: asset); g.requestedTimeToleranceBefore = .zero; g.requestedTimeToleranceAfter = .zero
var ids: [String] = []
for n in [M, A, B, B + 1, B, A, A - 1, M, A - 1, 0] {
    let (im, at) = try await g.image(at: CMTime(value: n * 2 + 1, timescale: 120))
    let c = CGContext(data: nil, width: 1920, height: 1080, bitsPerComponent: 8, bytesPerRow: 7680, space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)!
    c.draw(im, in: CGRect(x: 0, y: 0, width: 1920, height: 1080)); let p = c.data!.bindMemory(to: UInt8.self, capacity: 7680 * 1080)
    var id = 0; for b in 2..<14 { id = id * 2 + (p[1040 * 7680 + (40 + 64 * b) * 4] > 128 ? 1 : 0) }
    ids.append("\(n):\(id)@\(Int((at.seconds * 60).rounded()))")
}
print("grabs", ids.joined(separator: " "))
