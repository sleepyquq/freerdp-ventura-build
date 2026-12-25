import Metal
import VideoToolbox
let d = MTLCreateSystemDefaultDevice()
print("metal:", d?.name ?? "none", "unified:", d?.hasUnifiedMemory ?? false)
print("h264 hardware decode:", VTIsHardwareDecodeSupported(kCMVideoCodecType_H264))
