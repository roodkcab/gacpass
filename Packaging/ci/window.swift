import AppKit

// Match the launched process, never another application with the same name.
let pid = pid_t(CommandLine.arguments[1])!
for _ in 0..<100 {
    let windows = CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements],
                                             kCGNullWindowID) as? [[String: Any]] ?? []
    for window in windows {
        guard window[kCGWindowOwnerPID as String] as? pid_t == pid,
              window[kCGWindowLayer as String] as? Int == 0,
              let bounds = window[kCGWindowBounds as String] as? [String: CGFloat],
              (bounds["Width"] ?? 0) > 100, (bounds["Height"] ?? 0) > 100 else { continue }
        print("GacPass window visible")
        guard NSRunningApplication(processIdentifier: pid)?.terminate() == true else {
            fatalError("Quit request failed")
        }
        exit(0)
    }
    Thread.sleep(forTimeInterval: 0.2)
}
fatalError("No visible GacPass window")
