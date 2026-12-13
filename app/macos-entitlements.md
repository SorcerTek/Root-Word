# macOS entitlements

Root Word reads the `rootword` folder wherever it is (its own data folder, or
another folder chosen in Settings) and writes bookmarks, notes and highlights there. The App Sandbox
would block that, so the app is built without it (it is not sold in the Mac
App Store). After `flutter create`, set both
`macos/Runner/DebugProfile.entitlements` and `macos/Runner/Release.entitlements` to:

```xml
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>com.apple.security.app-sandbox</key>
	<false/>
	<key>com.apple.security.cs.allow-jit</key>
	<true/>
	<key>com.apple.security.network.server</key>
	<true/>
</dict>
</plist>
```

(`allow-jit` and `network.server` are only needed in DebugProfile, for hot reload.)
