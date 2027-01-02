## GacPass 2.3 中文说明

### 两步验证

- 在编辑页的「两步验证密钥（Google Authenticator）」栏粘贴密钥、二维码截图或 `otpauth://totp/` 链接。GacPass 在本机识别图片，不保存图片。填好密钥后就能预览六位验证码和倒计时。
- 支持 SHA1、六位、30 秒的 TOTP。认不出二维码或格式不受支持时会提示，原密钥不变。密码和两步验证密钥放在同一个库里，主密码泄露时，两者可能一起泄露。
- Windows 和 Linux 用 Ctrl+V。Mac 上所有输入框现在都可以用 ⌘V 粘贴文字。
- GacPass 能识别 Chrome 和 Edge 商店版插件。macOS 和 Linux 用户需重新运行一次登记脚本。

**请检查旧版中新建的条目。** 以前生成密码后，如果没点“使用”就保存，原本空白的密码栏会存成空密码。升级不会补回漏存的密码。请核对这些条目，如果已经无法登录，请通过网站的密码重置流程找回账号，再更新条目。

### 从 2.0、2.1 或 2.2 升级

退出 GacPass，替换程序并保留数据目录。原保险库和配对继续使用，无需导入或重新配对。建议所有同步设备一起升级，尤其是仍在用 2.0 的设备，以获得 2.1 的配对核码修复。

- Windows 上打开一次新版以刷新已有的 Edge 和 Chrome 登记和插件文件，再到扩展页点“重新加载”。首次设置请到“设备”→“添加浏览器”。
- macOS 和 Linux 上使用 Chrome 系浏览器时，原地替换解压的 `Chrome` 目录，在扩展页点“重新加载”。使用商店版插件或移动过程序，请重新运行 `install-native-host.sh`。Safari 用户请重启浏览器并重新允许扩展。

### 下载和首次打开

先用 `SHA256SUMS.txt` 核对文件。仅在信任来源且校验一致时放行。

- **Windows 10（1607 起）/11 x64**　双击 `GacPass-2.3-windows-x64.exe`。程序未签名。若 SmartScreen 拦截且允许继续，选“更多信息”→“仍要运行”。
- **Apple 芯片 Mac**　解压 `GacPass-2.3-macos-arm64.zip`，把 `GacPass.app` 拖到“应用程序”。部署目标为 macOS 13.3。应用只有临时签名，未经公证。首次打开被拦截时，到“系统设置”→“隐私与安全性”点“仍要打开”并确认。
- **Linux x86_64**　将 `GacPass-2.3-linux-x86_64.tar.gz` 解压到空目录，保留目录结构，运行 `./bin/GacPass`。面向 Ubuntu 24.04 Wayland 桌面，需 glibc 2.38 或更新版本、libdecor 及其插件、Wayland、xkbcommon、Cairo、Pango、Fontconfig、GLib、X11 和 Xfixes。

### 从 1.x 导入

备份旧库，退出 GacPass。**在创建保险库前**，在终端运行对应程序，加上 `--import "旧库完整路径"`。导入完成后，改用 `--verify-import "旧库完整路径"` 核对。**Windows 的 PowerShell 可能提前返回提示符。请等 Imported entries 和 Imported references 两行统计都出现，再核对。**

- Windows 下载目录　`.\GacPass-2.3-windows-x64.exe`
- macOS　`/Applications/GacPass.app/Contents/MacOS/GacPass`
- Linux　`./bin/GacPass`

导入只读旧库，不覆盖已有保险库。旧登录密码成为主密码。**忘记主密码无法找回数据。**

### 已知限制

手动加载 Chrome 系插件需开启开发者模式。Linux 要先手动打开并解锁 GacPass。Safari 需在“设置”→“高级”显示网页开发者功能，在“开发者”中允许未签名的扩展，再到“扩展”启用 GacPass。每次退出 Safari 后都要重新允许。设备同步要求两端能直接连接且都已解锁。

## GacPass 2.3 in English

### Two-factor authentication

- Paste a key, a QR screenshot or an `otpauth://totp/` link into **Two-factor key (Google Authenticator)** when editing an entry. GacPass reads the image locally, discards it and shows the six-digit code and countdown.
- Supported TOTP settings are SHA1, six digits and a 30-second period. If the QR code cannot be read or the format is unsupported, GacPass displays a message and keeps the existing key. If passwords and two-factor keys share a vault, a leaked master password can expose both.
- Use Ctrl+V on Windows and Linux. On Mac, ⌘V now pastes text in all input fields.
- GacPass recognizes the Chrome Web Store and Microsoft Edge Add-ons versions of the extension. On macOS and Linux, run the registration script again.

**Check entries you created in earlier versions.** If you generated a password and saved without clicking **Use**, an empty password field stayed empty. Upgrading cannot recover a password that was never saved. Check those entries. If you can no longer sign in, use the website’s password reset process and update the entry.

### Upgrading from 2.0, 2.1 or 2.2

Quit GacPass and replace the app. Keep the data directory. Your vault and pairings carry over without importing or pairing again. Update all synced devices together, especially those on 2.0, to get the pairing code fix introduced in 2.1.

- On Windows, launch the new app once to refresh existing Edge and Chrome registrations and extension files. Click Reload on the extensions page. For first-time setup, go to Devices → Add browser.
- For Chromium browsers on macOS and Linux, replace the unpacked `Chrome` folder in place and click Reload on the extensions page. Rerun `install-native-host.sh` for store extensions or if you moved the app. For Safari, restart the browser and allow the extension again.

### Download and first launch

Check your file against `SHA256SUMS.txt`. Proceed past a warning only if you trust the source and the checksum matches.

- **Windows 10 (1607 or later) / 11 x64** — Double-click `GacPass-2.3-windows-x64.exe`. The executable is unsigned. If SmartScreen blocks it and offers the option, select More info → Run anyway.
- **Apple silicon Mac** — Unzip `GacPass-2.3-macos-arm64.zip` and move `GacPass.app` to Applications. The deployment target is macOS 13.3. The app has an ad hoc signature and has not been notarized. If the first launch is blocked, go to System Settings → Privacy & Security → Open Anyway and confirm.
- **Linux x86_64** — Extract `GacPass-2.3-linux-x86_64.tar.gz` into an empty folder, keep the folders together and run `./bin/GacPass`. Built for an Ubuntu 24.04 Wayland desktop with glibc 2.38 or later, libdecor and a plugin, Wayland, xkbcommon, Cairo, Pango, Fontconfig, GLib, X11 and Xfixes.

### Importing from 1.x

Back up the old database and quit GacPass. **Before creating a vault**, run the program below with `--import "full path to old database"`. After it finishes, run it with `--verify-import "full path to old database"`. **Windows PowerShell may show its prompt early. Wait for both Imported entries and Imported references before verifying.**

- Windows PowerShell in the download folder — `.\GacPass-2.3-windows-x64.exe`
- macOS — `/Applications/GacPass.app/Contents/MacOS/GacPass`
- Linux — `./bin/GacPass`

Import reads the old file without changing it and refuses to overwrite an existing vault. Your old login password becomes your master password. **If you forget it, your data cannot be recovered.**

### Known limitations

Loading an unpacked Chromium extension requires Developer mode. On Linux, open and unlock GacPass yourself. In Safari, show web developer features under Settings → Advanced, allow unsigned extensions under Developer, then enable GacPass under Extensions. Allow unsigned extensions again each time you quit Safari. Device sync requires a direct connection with both vaults unlocked.
