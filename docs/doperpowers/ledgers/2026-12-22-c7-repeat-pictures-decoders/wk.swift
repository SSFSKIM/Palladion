// The system WebKit (Safari's engine) in a process with no Dock icon and no visible window. wk URL LIMIT_SECONDS
import Cocoa
import WebKit
let app = NSApplication.shared
app.setActivationPolicy(.prohibited)
let cfg = WKWebViewConfiguration()
cfg.websiteDataStore = .nonPersistent()
cfg.mediaTypesRequiringUserActionForPlayback = []
cfg.preferences.inactiveSchedulingPolicy = .none
let act = ProcessInfo.processInfo.beginActivity(options: [.userInitiated, .latencyCritical], reason: "test")
let web = WKWebView(frame: NSRect(x: 0, y: 0, width: 800, height: 600), configuration: cfg)
let win = NSWindow(contentRect: NSRect(x: -4000, y: -4000, width: 800, height: 600), styleMask: .borderless, backing: .buffered, defer: false)
win.contentView = web
win.ignoresMouseEvents = true
if CommandLine.arguments.count > 3 { win.orderBack(nil) }  // optional: ordered, but outside every display
web.load(URLRequest(url: URL(string: CommandLine.arguments[1])!))
let limit = Double(CommandLine.arguments[2])!
Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { _ in
    if web.title == "c7 done" { DispatchQueue.main.asyncAfter(deadline: .now() + 1) { exit(0) } }
}
Timer.scheduledTimer(withTimeInterval: limit, repeats: false) { _ in print("limit, title:", web.title ?? "-"); exit(3) }
app.run()
