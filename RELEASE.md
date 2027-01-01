## GacPass 2.1 中文说明

### 新增和修复

- Windows 上可在“设备”→“添加浏览器”连接 Edge 和 Chrome。在登录页按 Ctrl+Y，插件会在需要时叫出 GacPass。只在程序窗口输入主密码，保持弹窗打开，解锁后继续填写。
- 在“设置”→“语言”选择跟随系统或七种语言之一。插件跟随浏览器语言。
- 新的“设备”页分开显示电脑和浏览器，逐步引导配对。未配对的插件先显示配对入口。在扩展管理页或新标签页配对后也能显示浏览器名称。
- 修复了核对六位数字期间配对请求变化可能误确认的问题。数字变化后，请重新逐位核对，只有完全相同才在两端确认。
- 修正网址中相邻阿拉伯文片段和数字的显示顺序，复制内容不变。打开设备页时侧栏只高亮“设备”。Windows 加强了启动时系统 DLL 的加载限制。

### 从 2.0 升级

**建议所有同步设备一起升级**，让每一端都用上核对数字的修复。退出 GacPass，直接替换程序，保留原数据目录。保险库和已有配对继续使用，无需导入或重新配对。

用 Chrome 系插件时，请在原位置更新解压的 `Chrome` 目录，在扩展管理页点“重新加载”。移动了 macOS 或 Linux 程序时，重新运行登记脚本。使用 Safari 时，重启浏览器并重新允许扩展。Windows 首次使用插件请按“添加浏览器”的提示操作。

### 下载和首次打开

先用 `SHA256SUMS.txt` 核对文件。仅在信任来源且校验一致时放行。

- **Windows 10（1607 起）/11 x64**　双击 `GacPass-2.1-windows-x64.exe`。程序未签名。若 SmartScreen 拦截且允许继续，选“更多信息”→“仍要运行”。
- **Apple 芯片 Mac**　解压 `GacPass-2.1-macos-arm64.zip`，把 `GacPass.app` 拖到“应用程序”。部署目标为 macOS 13.3。应用只有临时签名，未经公证。首次打开被拦截时，到“系统设置”→“隐私与安全性”点“仍要打开”并确认。
- **Linux x86_64**　将 `GacPass-2.1-linux-x86_64.tar.gz` 解压到空目录，保留目录结构，运行 `./bin/GacPass`。面向 Ubuntu 24.04 Wayland 桌面，需 glibc 2.38 或更新版本、libdecor 及其插件、Wayland、xkbcommon、Cairo、Pango、Fontconfig、GLib、X11 和 Xfixes。

### 从 1.x 导入

备份旧库，退出 GacPass。**在创建保险库前**，在终端运行对应程序，加上 `--import "旧库完整路径"`。导入完成后，改用 `--verify-import "旧库完整路径"` 核对。**Windows 的 PowerShell 可能提前返回提示符。请等 Imported entries 和 Imported references 两行统计都出现，再核对。**

- Windows 下载目录　`.\GacPass-2.1-windows-x64.exe`
- macOS　`/Applications/GacPass.app/Contents/MacOS/GacPass`
- Linux　`./bin/GacPass`

导入只读旧库，不覆盖已有保险库。旧登录密码成为主密码。**忘记主密码无法找回数据。**

### 已知限制

Chrome 系插件需开启开发者模式并手动加载。Linux 要先手动打开并解锁 GacPass。Safari 需在“设置”→“高级”显示网页开发者功能，在“开发者”中允许未签名的扩展，再到“扩展”启用 GacPass。每次退出 Safari 后都要重新允许。设备同步要求两端能直接连接且都已解锁。

## GacPass 2.1 in English

### What’s new and fixed

- On Windows, connect Edge and Chrome under Devices → Add browser. Press Ctrl+Y on a login page to bring up GacPass when needed. Enter your master password only in the GacPass window and keep the popup open to resume filling after unlock.
- Choose Follow system or one of seven languages in Settings → Language. The extension follows your browser’s language.
- Devices now lists computers and browsers separately and guides you through pairing. An unpaired extension shows pairing first. Pairing on an extensions page or a new tab now shows the browser name too.
- A change of pairing request while you were comparing the six digits could confirm the wrong request. This is fixed. If the code changes, compare it again. Confirm on both sides only if all six digits match.
- Addresses with adjacent Arabic components and numbers display in the correct order without changing copied text. Only Devices is highlighted while that page is open. Windows now restricts where system DLLs are loaded from at startup.

### Upgrading from 2.0

**Update all synced devices** so each gets the pairing fix. Quit GacPass and replace the application. Keep the same data directory. Your vault and pairings carry over without importing or pairing again.

For Chromium browsers, replace the unpacked `Chrome` folder in place and click Reload on the extensions page. Run the registration script again if you moved GacPass on macOS or Linux. Restart Safari and allow the extension again. To set up Windows browser support for the first time, follow Add browser.

### Download and first launch

Check your file against `SHA256SUMS.txt`. Proceed past a warning only if you trust the source and the checksum matches.

- **Windows 10 (1607 or later) / 11 x64** — Double-click `GacPass-2.1-windows-x64.exe`. The executable is unsigned. If SmartScreen blocks it and offers the option, select More info → Run anyway.
- **Apple silicon Mac** — Unzip `GacPass-2.1-macos-arm64.zip` and move `GacPass.app` to Applications. The deployment target is macOS 13.3. The app has an ad hoc signature and has not been notarized. If the first launch is blocked, go to System Settings → Privacy & Security → Open Anyway and confirm.
- **Linux x86_64** — Extract `GacPass-2.1-linux-x86_64.tar.gz` into an empty folder, keep the folders together and run `./bin/GacPass`. Built for an Ubuntu 24.04 Wayland desktop with glibc 2.38 or later, libdecor and a plugin, Wayland, xkbcommon, Cairo, Pango, Fontconfig, GLib, X11 and Xfixes.

### Importing from 1.x

Back up the old database and quit GacPass. **Before creating a vault**, run the program below with `--import "full path to old database"`. After it finishes, run it with `--verify-import "full path to old database"`. **Windows PowerShell may show its prompt early. Wait for both Imported entries and Imported references before verifying.**

- Windows PowerShell in the download folder — `.\GacPass-2.1-windows-x64.exe`
- macOS — `/Applications/GacPass.app/Contents/MacOS/GacPass`
- Linux — `./bin/GacPass`

Import reads the old file without changing it and refuses to overwrite an existing vault. Your old login password becomes your master password. **If you forget it, your data cannot be recovered.**

### Known limitations

Chromium browsers require Developer mode and manual loading. On Linux, open and unlock GacPass yourself. In Safari, show web developer features under Settings → Advanced, allow unsigned extensions under Developer, then enable GacPass under Extensions. Allow unsigned extensions again each time you quit Safari. Device sync requires a direct connection with both vaults unlocked.
