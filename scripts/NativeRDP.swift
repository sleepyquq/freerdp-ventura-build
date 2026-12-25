import AppKit
import Security

enum LaunchError: Error { case reason(String), cancel }

func requestPassword(_ account: String) throws -> Data {
    let alert = NSAlert()
    alert.messageText = "登录 " + account
    alert.informativeText = "输入 Windows 密码，保存到这台 Mac 的登录钥匙串。按住 Option 启动可更新密码。"
    let input = NSSecureTextField(frame: NSRect(x: 0, y: 0, width: 330, height: 26))
    alert.accessoryView = input
    alert.addButton(withTitle: "保存并连接")
    alert.addButton(withTitle: "取消")
    alert.window.initialFirstResponder = input
    NSApp.activate(ignoringOtherApps: true)
    guard alert.runModal() == .alertFirstButtonReturn, !input.stringValue.isEmpty else {
        throw LaunchError.cancel
    }
    defer { input.stringValue = "" }
    return Data(input.stringValue.utf8)
}

func password(_ account: String, host: String) throws -> Data {
    let item: [String: Any] = [
        kSecClass as String: kSecClassGenericPassword,
        kSecAttrService as String: "FreeRDP Ventura – " + host,
        kSecAttrAccount as String: account
    ]
    var query = item
    query[kSecReturnData as String] = true
    var result: CFTypeRef?
    let status = SecItemCopyMatching(query as CFDictionary, &result)
    if status == errSecSuccess, let data = result as? Data, !NSEvent.modifierFlags.contains(.option) {
        return data
    }
    guard status == errSecSuccess || status == errSecItemNotFound else {
        throw LaunchError.reason("钥匙串读取失败（\(status)）")
    }
    let data = try requestPassword(account)
    let value = [kSecValueData as String: data]
    let saved: OSStatus
    if status == errSecItemNotFound {
        saved = SecItemAdd(item.merging(value) { _, b in b } as CFDictionary, nil)
    } else {
        saved = SecItemUpdate(item as CFDictionary, value as CFDictionary)
    }
    guard saved == errSecSuccess else { throw LaunchError.reason("钥匙串保存失败（\(saved)）") }
    return data
}

// Emit only fixed diagnostic labels. Never persist client output or authentication data.
func record(_ stream: FileHandle, into file: FileHandle) {
    let markers = ["VideoToolbox H.264 decoder: hardware", "VideoToolbox H.264 decoder: software",
                   "VideoToolbox H.264 session creation failed", "Loaded avfoundation HAL for ecam",
                   "First camera sample", "Microphone access denied", "Camera access denied",
                   "Audio Format", "Loaded mac backend for rdpsnd", "Loaded mac backend for audin",
                   "AVC not disabled by server", "AVC disabled by server", "Created renderer: metal",
                   "ERRCONNECT_LOGON_FAILURE", "ERRCONNECT_CONNECT_FAILED", "ERRCONNECT_TLS_CONNECT_FAILED",
                   "ERRCONNECT_AUTHENTICATION_FAILED", "ERRCONNECT_PASSWORD_EXPIRED",
                   "Update size to 2304x1440", "Update size to 2880x1800",
                   "ERRCONNECT_TRANSPORT_FAILED", "Failed to load channel", "AudioQueueStart failed",
                   "audin.client", "rdpsnd.client", "rdpecam.client", "cliprdr.client", "rdpdr.client"]
    var seen = Set<String>()
    var tail = ""
    while true {
        let data = stream.availableData
        if data.isEmpty { break }
        let text = tail + String(decoding: data, as: UTF8.self)
        for marker in markers where !seen.contains(marker) && text.contains(marker) {
            file.write(Data((marker + "\n").utf8))
            seen.insert(marker)
        }
        tail = String(text.suffix(96))
    }
}

func commandOutput(_ path: String, _ args: [String]) throws -> String {
    let task = Process()
    task.executableURL = URL(fileURLWithPath: path)
    task.arguments = args
    let pipe = Pipe()
    task.standardOutput = pipe
    try task.run()
    let data = pipe.fileHandleForReading.readDataToEndOfFile()
    task.waitUntilExit()
    guard task.terminationStatus == 0 else { throw LaunchError.reason("请确认 Tailscale 已连接。") }
    return String(decoding: data, as: UTF8.self).trimmingCharacters(in: .whitespacesAndNewlines)
}

// Subnet destinations can also exist on the current Wi-Fi. Check the actual route before login.
func requireTailscale(_ host: String) throws {
    let ip = try commandOutput("/Applications/Tailscale.app/Contents/MacOS/Tailscale", ["ip", "-4"])
    let route = try commandOutput("/sbin/route", ["-n", "get", host])
    let fields = route.split(whereSeparator: { $0.isWhitespace })
    guard !ip.isEmpty, let key = fields.firstIndex(of: "interface:"), key + 1 < fields.count,
          fields[key + 1].hasPrefix("utun") else {
        throw LaunchError.reason("目标未通过 Tailscale 路由，请先连接 Tailscale。")
    }
    let info = try commandOutput("/sbin/ifconfig", [String(fields[key + 1])])
    guard info.contains("inet " + ip + " ") else {
        throw LaunchError.reason("目标使用了其他网络接口，请检查 Tailscale 路由。")
    }
}

func run() throws {
    let app = Bundle.main
    let arguments = CommandLine.arguments
    let selected = arguments.firstIndex(of: "--profile")
    let profile: [String: Any]
    if let index = selected {
        guard index + 1 < arguments.count,
              let entries = app.object(forInfoDictionaryKey: "RDPProfiles") as? [String: [String: Any]],
              let entry = entries[arguments[index + 1]] else {
            throw LaunchError.reason("找不到指定的远程桌面配置。")
        }
        profile = entry
    } else {
        profile = app.infoDictionary ?? [:]
    }
    guard app.bundleURL.resolvingSymlinksInPath().path == "/Applications/NativeRDP.app",
          let host = profile["RDPHost"] as? String,
          let user = profile["RDPUser"] as? String,
          let fingerprint = profile["RDPCertificate"] as? String,
          fingerprint.count == 64, fingerprint.allSatisfy({ $0.isHexDigit }) else {
        throw LaunchError.reason("请核对应用安装路径和主机配置。")
    }
    let domain = profile["RDPDomain"] as? String ?? ""
    let account = domain.isEmpty ? user : domain + "\\" + user
    let client = app.bundleURL.appendingPathComponent("Contents/Helpers/FreeRDP.app/Contents/MacOS/sdl-freerdp")
    let process = Process()
    process.executableURL = client
    if app.object(forInfoDictionaryKey: "RDPRequireTailscale") as? Bool == true {
        try requireTailscale(host)
    }
    // Only the signed local configuration may bind different PCs to one Keychain item.
    let credentialHost = profile["RDPCredentialHost"] as? String ?? host
    let credentialAccount = profile["RDPCredentialAccount"] as? String ?? account
    if arguments.contains("--check") {
        print(host, credentialHost)
        return
    }
    var options = ["/v:" + host, "/u:" + user, "/from-stdin:force",
        "/cert:fingerprint:sha256:" + fingerprint, "/sec:nla", "/f", "/size:2304x1440",
        "/scale-desktop:160", "/scale-device:100", "-dynamic-resolution", "/multitransport:udp",
        "/gfx:AVC420,AVC444,thin-client:on", "/sound:sys:mac", "/audio-mode:0",
        "+clipboard", "/printer", "/smartcard",
        "/log-level:INFO", "/log-filters:com.freerdp.codec:DEBUG"]
    if !domain.isEmpty { options.append("/d:" + domain) }
    if profile["RDPMicrophone"] as? Bool ?? true { options.append("/microphone:sys:mac") }
    if profile["RDPCamera"] as? Bool ?? true { options.append("/dvc:rdpecam,sys:avfoundation") }
    process.arguments = options
    let input = Pipe()
    let output = Pipe()
    process.standardInput = input
    process.standardOutput = output
    process.standardError = output
    let log = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Library/Logs/NativeRDP-status.log")
    try Data().write(to: log, options: .atomic)
    let file = try FileHandle(forWritingTo: log)
    defer { file.closeFile() }
    var secret = try password(credentialAccount, host: credentialHost)
    defer { secret.resetBytes(in: 0..<secret.count) }
    let display = CGMainDisplayID()
    let displayOptions = [kCGDisplayShowDuplicateLowResolutionModes as String: true] as CFDictionary
    guard let original = CGDisplayCopyDisplayMode(display),
          let modes = CGDisplayCopyAllDisplayModes(display, displayOptions) as? [CGDisplayMode],
          let native = modes.first(where: { $0.isUsableForDesktopGUI() && $0.width == 1152 &&
              $0.height == 720 && $0.pixelWidth == 2304 && $0.pixelHeight == 1440 }),
          CGDisplaySetDisplayMode(display, native, nil) == .success else {
        throw LaunchError.reason("无法切换到 2304 × 1440 HiDPI。")
    }
    defer {
        if CGDisplaySetDisplayMode(display, original, nil) != .success {
            file.write(Data("display restore failed\n".utf8))
        }
    }
    try process.run()
    secret.append(10)
    try input.fileHandleForWriting.write(contentsOf: secret)
    input.fileHandleForWriting.closeFile()
    secret.resetBytes(in: 0..<secret.count)
    let logger = DispatchGroup()
    logger.enter()
    DispatchQueue.global(qos: .utility).async {
        record(output.fileHandleForReading, into: file)
        logger.leave()
    }
    while process.isRunning {
        RunLoop.current.run(until: Date(timeIntervalSinceNow: 0.5))
    }
    process.waitUntilExit()
    logger.wait()
    file.write(Data("exit \(process.terminationStatus)\n".utf8))
    if process.terminationStatus != 0 && process.terminationStatus != 1 &&
        process.terminationStatus != 2 && process.terminationStatus != 11 && process.terminationStatus != 12 {
        throw LaunchError.reason("连接已结束（\(process.terminationStatus)）。如需更新密码，请按住 Option 再次打开。")
    }
}

_ = NSApplication.shared
NSApp.setActivationPolicy(.accessory)
signal(SIGPIPE, SIG_IGN)
do {
    try run()
} catch LaunchError.cancel {
    exit(0)
} catch {
    let alert = NSAlert()
    if case LaunchError.reason(let reason) = error { alert.messageText = reason }
    else { alert.messageText = error.localizedDescription }
    NSApp.activate(ignoringOtherApps: true)
    alert.runModal()
    exit(1)
}
