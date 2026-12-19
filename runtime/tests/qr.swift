// Independent macOS round-trip check for the exact pixels sent to UiCanvas.
import CoreImage
import Foundation

let bytes = try Data(contentsOf: URL(fileURLWithPath: CommandLine.arguments[1]))
precondition(bytes.count == 624 * 400)
let frame = CIImage(bitmapData: bytes, bytesPerRow: 624, size: CGSize(width: 624, height: 400),
                    format: .L8, colorSpace: CGColorSpaceCreateDeviceGray())
let detector = CIDetector(ofType: CIDetectorTypeQRCode, context: nil,
                          options: [CIDetectorAccuracy: CIDetectorAccuracyHigh])!
let qr = detector.features(in: frame).first as? CIQRCodeFeature
precondition(qr?.messageString == "https://example.com/login?ticket=Q1")
print("Independent QR decode passed")
