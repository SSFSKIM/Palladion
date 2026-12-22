// Decodes every video frame of a movie with AVFoundation (AVAssetReader -> VideoToolbox) and prints
// one line per frame: "<pts value>/<timescale> <md5 of Y,U,V planes, 8-bit 4:2:0, no padding>",
// the same digest ffmpeg's framemd5 gives for -pix_fmt yuv420p. Used by prove.py (case "avf").
//   swiftc -O avf_frames.swift -o avf_frames && ./avf_frames movie.mp4
// Hardware decode: run only under tools/env with the machine's one-minute load below 30.
import AVFoundation
import CryptoKit
import Foundation

let url = URL(fileURLWithPath: CommandLine.arguments[1])
let asset = AVURLAsset(url: url)
let sema = DispatchSemaphore(value: 0)
var track: AVAssetTrack?
Task {
    track = try? await asset.loadTracks(withMediaType: .video).first
    sema.signal()
}
sema.wait()
guard let track else { FileHandle.standardError.write("no video track\n".data(using: .utf8)!); exit(2) }
let reader = try AVAssetReader(asset: asset)
let out = AVAssetReaderTrackOutput(track: track, outputSettings: [
    kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_420YpCbCr8Planar,
])
out.alwaysCopiesSampleData = false
reader.add(out)
guard reader.startReading() else {
    FileHandle.standardError.write("startReading failed: \(String(describing: reader.error))\n".data(using: .utf8)!)
    exit(3)
}
while let sb = out.copyNextSampleBuffer() {
    guard let pb = CMSampleBufferGetImageBuffer(sb) else { continue }
    let pts = CMSampleBufferGetPresentationTimeStamp(sb)
    CVPixelBufferLockBaseAddress(pb, .readOnly)
    var md5 = Insecure.MD5()
    for p in 0..<CVPixelBufferGetPlaneCount(pb) {
        let base = CVPixelBufferGetBaseAddressOfPlane(pb, p)!.assumingMemoryBound(to: UInt8.self)
        let w = CVPixelBufferGetWidthOfPlane(pb, p)
        let h = CVPixelBufferGetHeightOfPlane(pb, p)
        let stride = CVPixelBufferGetBytesPerRowOfPlane(pb, p)
        for y in 0..<h {
            md5.update(bufferPointer: UnsafeRawBufferPointer(start: base + y * stride, count: w))
        }
    }
    CVPixelBufferUnlockBaseAddress(pb, .readOnly)
    let hex = md5.finalize().map { String(format: "%02x", $0) }.joined()
    print("\(pts.value)/\(pts.timescale) \(hex)")
}
if reader.status == .failed {
    FileHandle.standardError.write("reader failed: \(String(describing: reader.error))\n".data(using: .utf8)!)
    exit(4)
}
