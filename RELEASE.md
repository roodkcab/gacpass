## GacPass 2.0 中文说明

相比 1.3，新版为整个保险库加密，支持空闲自动锁定。你可以用标签整理条目，在两台都已解锁的设备间直接同步，不需要云端账号。新版还提供 macOS 和 Linux 下载。界面为中文。

### 下载与首次打开

请从本次发布下载，先用 `SHA256SUMS.txt` 核对文件。仅在确认来源和校验值后放行。

- **Windows 10/11 x64** 下载 `GacPass-2.0-windows-x64.exe`，直接双击。程序未签名。如果 SmartScreen 拦截且允许继续，点“更多信息”→“仍要运行”。Windows 暂不支持浏览器插件。
- **Apple 芯片 Mac** 下载 `GacPass-2.0-macos-arm64.zip`，部署目标为 macOS 13.3。解压后将 `GacPass.app` 拖入“应用程序”。应用仅有临时签名，未经公证。首次尝试打开被拦截时，在“系统设置”→“隐私与安全性”中点“仍要打开”，再确认。
- **Linux x86_64** 下载 `GacPass-2.0-linux-x86_64.tar.gz`，在空目录解压，保留目录结构并运行 `./bin/GacPass`。按 Ubuntu 24.04 的 Wayland 桌面环境构建，需要 glibc 2.38 或更高版本、libdecor 及其插件、Wayland、xkbcommon、Cairo、Pango、Fontconfig、GLib、X11 和 Xfixes。

Safari 用户先在“设置”→“高级”显示网页开发者功能，在“开发者”中勾选“允许未签名的扩展”，再在“扩展”中启用 GacPass。**每次退出 Safari 后都要重新允许未签名的扩展。**

Chrome 用户在 Mac 上运行 `/Applications/GacPass.app/Contents/Resources/install-native-host.sh`，在 Linux 上运行 `./share/gacpass/install-native-host.sh`。在浏览器扩展页开启开发者模式，加载解压出的 `Chrome` 目录。解锁 GacPass，在“设备”中点“配对浏览器”，从登录页打开插件配对，核对两边的六位短码后再确认。

### 从 1.x 导入

备份旧库并退出 GacPass。**在创建新保险库前**，用下列对应程序加上 `--import "旧库路径"`，把引号内的内容换成旧数据库文件的完整路径。导入后将参数换成 `--verify-import "旧库路径"` 进行核对。

- Windows PowerShell（在下载目录运行）`./GacPass-2.0-windows-x64.exe`
- macOS `/Applications/GacPass.app/Contents/MacOS/GacPass`
- Linux `./bin/GacPass`

旧库只读，已有保险库时拒绝导入。旧登录密码成为主密码。**忘记主密码无法找回数据。**

## GacPass 2.0 in English

Since 1.3, GacPass has added full-vault encryption, automatic locking when idle, tags and direct sync between unlocked devices without a cloud account. Mac and Linux downloads are now available. The interface is in Chinese.

### Download and first launch

Download from this release and check your file against `SHA256SUMS.txt`. Proceed past a warning only if you trust the source and the checksum matches.

- **Windows 10/11 x64** — Double-click `GacPass-2.0-windows-x64.exe`. The executable is unsigned. If SmartScreen blocks it and offers the option, select More info → Run anyway. Browser extensions are unavailable on Windows.
- **Apple Silicon Mac** — Unzip `GacPass-2.0-macos-arm64.zip` and move `GacPass.app` to Applications. The deployment target is macOS 13.3. The app has an ad hoc signature and has not been notarized. If the first launch is blocked, go to System Settings → Privacy & Security → Open Anyway and confirm.
- **Linux x86_64** — Extract `GacPass-2.0-linux-x86_64.tar.gz` into an empty directory. Keep the folders together and run `./bin/GacPass`. Built for an Ubuntu 24.04 Wayland desktop with glibc 2.38 or later, libdecor and a plugin, Wayland, xkbcommon, Cairo, Pango, Fontconfig, GLib, X11 and Xfixes.

For Safari, show web developer features in Settings → Advanced, select Allow unsigned extensions under Developer, then enable GacPass under Extensions. **Allow unsigned extensions again each time you quit Safari.**

For Chrome, run `/Applications/GacPass.app/Contents/Resources/install-native-host.sh` on macOS or `./share/gacpass/install-native-host.sh` on Linux. Enable developer mode on the extensions page and load the unpacked `Chrome` folder. Unlock GacPass, choose 设备 → 配对浏览器, open the extension on a login page and pair. Compare both six-digit codes before confirming.

### Import from 1.x

Back up the old database and quit GacPass. **Before creating a vault**, run the appropriate command below with `--import "path to old database"`, substituting the full path to your file. Repeat with `--verify-import "path to old database"` to check the import.

- Windows PowerShell (from the download folder) `./GacPass-2.0-windows-x64.exe`
- macOS `/Applications/GacPass.app/Contents/MacOS/GacPass`
- Linux `./bin/GacPass`

Import reads the old file without changing it and refuses to overwrite an existing vault. Your old login password becomes your master password. **If you forget it, your data cannot be recovered.**
