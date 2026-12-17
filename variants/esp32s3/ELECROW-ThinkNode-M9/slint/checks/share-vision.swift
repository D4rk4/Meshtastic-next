import Foundation
import CoreGraphics
import Vision

for path in CommandLine.arguments.dropFirst() {
    let file = try Data(contentsOf: URL(fileURLWithPath: path))
    guard let first = file.firstIndex(of: 10),
          let second = file[(first + 1)...].firstIndex(of: 10),
          let side = Int(String(decoding: file[..<first], as: UTF8.self)),
          let provider = CGDataProvider(data: file[(second + 1)...] as CFData),
          let image = CGImage(width: side, height: side, bitsPerComponent: 8, bitsPerPixel: 8,
                              bytesPerRow: side, space: CGColorSpaceCreateDeviceGray(),
                              bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.none.rawValue),
                              provider: provider, decode: nil, shouldInterpolate: false, intent: .defaultIntent)
    else { fatalError("Invalid synthetic QR image") }
    let expected = String(decoding: file[(first + 1)..<second], as: UTF8.self)
    let request = VNDetectBarcodesRequest()
    request.symbologies = [.qr]
    try VNImageRequestHandler(cgImage: image).perform([request])
    guard request.results?.first?.payloadStringValue == expected else { fatalError("QR round-trip failed") }
}
