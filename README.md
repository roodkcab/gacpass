# GacPass

GacPass是一个本地密码管理工具。
使用简单方便，支持增/删/改，以及通过website搜索。
当新增密码时，您可以方便的通过密码生成器生成复杂密码。
双击列表中一行，或在搜索框里用上下键选中后按回车，即可复制密码到剪贴板。

- 复制的内容 30 秒后从剪贴板清除，锁定和退出时立即清除；期间剪贴板被换成别的内容时不会动它。
- 删除后 6 秒内可以撤销，过后才真正删除并同步到其他设备。锁定或退出时，等待撤销的删除立即生效。
- 用标签整理条目：在详情里点“+ 标签”，或把条目拖到侧边栏的标签上。按住 ⌘（Linux 和 Windows 为 Ctrl）点击，可以多选条目或同时按几个标签筛选；搜索框里以 `#` 开头搜标签，`#分组/标签` 只搜这个分组里的，`#分组/` 搜分组里的任意标签。同一个分组里标签不能同名，不同分组可以；移到已有同名标签的分组会合并，可以撤销。
- 左下角可以切换深色和浅色、锁定、打开设置。

### 下载安装

从 [GitHub Releases](https://github.com/roodkcab/gacpass/releases) 下载，按同一发布中的 `SHA256SUMS.txt` 核对文件。首次放行、系统要求和 1.x 导入步骤见[发布说明](RELEASE.md)。旧库请在新建保险库前导入。

- Windows 10/11 x64 双击 `GacPass-2.0-windows-x64.exe`。
- Apple 芯片 Mac 解压 `GacPass-2.0-macos-arm64.zip`，把 `GacPass.app` 拖入“应用程序”后打开。
- Linux x86_64 Wayland 在空目录解压 `GacPass-2.0-linux-x86_64.tar.gz`，保留目录结构，运行 `./bin/GacPass`。

### 构建
支持 Windows 10/11（x64）、macOS（Apple Silicon）和 Linux（Wayland）。需要 CMake 3.25 以上，首次构建会联网下载 SQLite3MultipleCiphers（macOS 和 Windows 还会下载并编译 OpenSSL）。

macOS（安装 Xcode）：
```sh
cmake -S . -B build
cmake --build build -j8
ctest --test-dir build --output-on-failure
cp -R build/GacPass.app ~/Applications/
```

应用自带 Safari 扩展。默认使用 ad-hoc 签名。要用钥匙串中可用的签名身份，请在配置命令后加 `-DGACPASS_SIGN_IDENTITY="<签名身份>"`，在能访问对应私钥的登录会话中构建。签名失败会中止构建。自行编译不包含证书、描述文件或公证。

Linux（需要 clang 23 或相近的新版本，不能用 gcc；另需 OpenSSL 3.5 以上，以及 wayland、xkbcommon、cairo、pango、fontconfig、glib2、libdecor、libX11、libXfixes、liburing 的开发包）：
```sh
CC=clang CXX=clang++ cmake -S . -B build
cmake --build build -j8
ctest --test-dir build --output-on-failure
cmake --install build --prefix ~/.local
```

界面代码在 `View/`，颜色只在 `View/Theme.cpp` 里定义。

Windows 10/11 x64 使用 Visual Studio 2026，安装“使用 C++ 的桌面开发”，包含 MSVC、Windows SDK 和 CMake 工具。选择“打开文件夹”打开仓库根目录，选择 `windows` 预设和 `GacPass` 目标，或在开发人员命令提示符中运行

```bat
cmake --preset windows
cmake --build --preset windows
ctest --test-dir out/windows -C Release --output-on-failure
```

只需复制 `out/windows/Release/GacPass.exe`。旧的 `Gacpass.sln` 编不出新版。Windows 版的浏览器桥接和插件文件都内嵌在这个程序里。

### 数据
数据目录：Windows 为 `%LOCALAPPDATA%\GacPass`，macOS 为 `~/Library/Application Support/GacPass`，Linux 为 `${XDG_DATA_HOME:-~/.local/share}/GacPass`，可用环境变量 `GACPASS_HOME` 指定。
- `gacpass.db`：整库加密的数据库
- `vault.json`：用主密码加密的数据密钥，两个文件必须一起备份
- `theme`：选用的深色或浅色主题

忘记主密码无法找回数据。空闲 10 分钟自动锁定，可在设置中修改。已加密的新版保险库可以直接打开。第一次解锁时，有“服务器”或“数据库”类型网址的条目会加上同名标签。

### 导入旧版数据库
先关闭 GacPass。旧库只读打开，旧的登录密码成为新的主密码；已有保险库时拒绝导入。
```sh
GacPass --import <旧库路径> [--set-username <旧id>=<值>]...
GacPass --verify-import <旧库路径>
```
核对结果只输出条数和不一致的旧 id、字段名；退出码 0 为完全一致，3 为有差异（用 `--set-username` 改过的字段也会列出）。
macOS 上的程序路径是 `GacPass.app/Contents/MacOS/GacPass`。

### 多设备同步
设备之间直接同步，不经过服务器。每台设备有自己的保险库和主密码，两端都解锁时才会同步。

1. 两台设备都打开“设备”页，打开“同步”开关。默认监听 TCP 端口 21847，防火墙要放行。macOS 询问是否允许访问本地网络时选择允许。
2. 一台点“等对方连接这台电脑”，另一台填入它的地址（如 `192.0.2.1:21847`）后点“连接”。
3. 两端显示的 6 位短码一致时，才在两端都点“两边一致”。

配对后自动同步，断线后每 10 秒重连一次。需要知道的行为：
- 配对的设备要一起升级。同步协议版本不同的设备之间不同步，数据不受影响，都升级后自动恢复。
- 地址只能填数字 IP，不支持域名。只有填地址的一端会主动连接；对方 IP 变了，重新配对一次即可更新。
- 同一条目的不同字段分别合并，同一字段以较晚的修改为准，被覆盖的值留在历史里。
- 一端删除、另一端修改时，不论先后都算删除。
- 不要把保险库复制到另一台设备再配对，会被拒绝；要在第二台新建保险库。
- 从旧备份恢复后，要先同步再编辑，否则备份之后的部分旧改动可能补不回来。
- 比本机时间快 24 小时以上的改动会被拒收。设备时钟曾经快过这么多并改过数据的，调准后它的新改动仍会被拒收，直到其他设备的时间追上。
- 单个字段不能超过 1 MiB。

### 浏览器插件

**Safari（macOS）**

1. 把 `GacPass.app` 放入“应用程序”并打开一次。在 Safari → 设置 → 扩展启用 GacPass，按提示允许访问要填写的登录页。无需运行 Chrome 的安装脚本。
2. 对于 ad-hoc 签名的本地构建，在 Safari → 设置 → 高级打开“显示网页开发者功能”，再在“开发者”中勾选“允许未签名的扩展”。每次退出 Safari 后需要重新勾选。旧版 Safari 如果不支持按文档标识注入脚本或检查输入框可见性，可能无法填充。
3. 按下方“配对与移除”操作。在登录页按 ⌘Y 或点工具栏图标打开弹窗。把两个窗口并排放好，核对时保持弹窗打开。

**Windows 上的 Edge 和 Chrome**

1. 解锁 GacPass，在“设备”页的“浏览器”栏点“连接 Edge 和 Chrome”。这会为当前用户登记两个浏览器。移动或升级程序后，打开一次新位置的 GacPass 即可更新路径和插件文件。
2. 点“打开插件文件夹”，复制文件夹路径。在 `edge://extensions` 或 `chrome://extensions` 开启开发人员模式，选择“加载解压缩的扩展”，选中这个文件夹。更新后在扩展页重新加载插件。
3. 按下方步骤配对。要停止使用，先移除已配对的浏览器，在扩展页删除插件，再回到“设备”页点“取消登记”。取消登记同时适用于 Edge 和 Chrome。

**macOS 和 Linux 上的 Chrome 系浏览器**

1. 运行安装脚本，为当前用户注册桥接程序（macOS 支持 Chrome、Edge，Linux 支持 Chrome、Chromium）。移动 GacPass 后要重新运行；加 `--uninstall` 卸载。
   - macOS：`GacPass.app/Contents/Resources/install-native-host.sh`
   - Linux 下载包：`./share/gacpass/install-native-host.sh`，本地构建安装后为 `~/.local/share/gacpass/install-native-host.sh`
2. 在浏览器的扩展管理页打开开发者模式，选择“加载已解压的扩展程序”，指向解压目录或本仓库的 `Chrome` 目录。

**配对与移除（所有浏览器）**

1. 解锁 GacPass，在“设备”页点“配对浏览器”。在登录页打开插件，点“配对”。每个浏览器配置文件单独配对，无需打开设备同步。
2. 核对两端的 6 位短码。不同就取消。相同则先在插件里点“两边一致”，再切回 GacPass 点“两边一致”。确认前关掉弹窗会取消，确认后关掉不影响配对。重新打开插件查看结果。超时或锁定后请重新开始配对。
3. 在“设备”页的“浏览器”栏可以移除已配对的浏览器。移除会立即断开连接，之后需要重新配对。

Windows 和 macOS 上，如果 GacPass 已锁定或没运行，在登录页按 Ctrl+Y（macOS 为 Command+Y） 或点插件图标会自动打开 GacPass。每次打开弹窗只尝试一次，没看到窗口时可点“打开 GacPass”。请只在 GacPass 窗口里输入主密码。如果在 60 秒内一次解锁成功，焦点会回到浏览器。输错密码、切到别处或自己打开 GacPass 解锁时，焦点不会自动切回。

保持原弹窗打开，解锁后会自动接着填写。一条匹配直接填，多条匹配列出来供选择。点“打开 GacPass”会重新计时。关闭弹窗、刷新、跳转、切换标签页或等待 60 秒仍未解锁，都会停止等待。此时请重新按 Ctrl+Y（macOS 为 Command+Y）。Linux 上请先手动打开并解锁 GacPass。

GacPass 解锁后，在登录页按 Ctrl+Y（macOS 为 Command+Y）或点插件按钮填写。只填写主机名与条目网址相同、或是其子域的网站：条目写 `example.com` 时也用于 `login.example.com`，反过来不行。

- 公共后缀没有特殊处理：条目网址写成 `com` 或 `github.io` 时，会匹配它下面的所有网站。
- 中文等国际化域名要写成 `xn--` 开头的形式。
- 条目里的每个网址都参与匹配。
- 从浏览器取密码不算操作，不会推迟自动锁定。

### 安全设计
- **保险库**：数据库用 SQLite3MultipleCiphers 的 `sqlcipher` 方案整文件加密（AES-256 加 HMAC），密钥是随机生成的 256 位数据密钥。主密码经 Argon2id（256 MiB、3 次迭代）派生出的密钥以 AES-256-GCM 包裹数据密钥。不保存主密码，也不保存它的哈希；改主密码只重新包裹数据密钥。
- **锁定**：锁定时关闭数据库、断开同步，并清掉内存里的密钥和条目。系统字体库、图形库内部的文字副本清不到：macOS 的排版库会留着输入框里最后排版的一段文字，可能是密码，直到被后来排版的文字覆盖或退出程序。
- **同步**：每台设备有一张 ML-DSA-65 自签证书，私钥存在加密库内。连接只用 TLS 1.3，密钥交换只允许 `X25519MLKEM768`，双向认证并固定对方证书，未配对的设备一律拒绝。6 位短码由双方证书、先承诺后揭示的随机数和本次 TLS 会话算出，用来发现中间人。
- **浏览器**：网页脚本不连接端口。插件后台通过 native messaging 调用 Safari 原生扩展或 Chrome 桥接程序。GacPass 只在解锁期间监听 `127.0.0.1`，按顺序选用 21848–21851 中的第一个可用端口。全部被占用时，“设备”页会提示。原生客户端逐个尝试，用固定的证书指纹认出主程序。连接沿用同步的 TLS 1.3、混合密钥交换、双向认证和短码算法，使用独立的证书和 ALPN 用途。服务端私钥和已配对的浏览器证书保存在本机加密库内，不参与同步。桥接私钥和服务端指纹保存在数据目录的 `browser-<配置文件标识>` 文件中，Windows 限当前用户、SYSTEM 和管理员组访问，其他系统权限为 600。Safari 的私钥和指纹以同样的权限保存在扩展自己的沙盒容器内。未配对不能查询条目，取密码时主程序会再次核对主机名。
- **不能防范**：已经以你的用户身份运行的恶意程序，以及被攻破的操作系统。

### 已知限制
- macOS 只支持 Apple Silicon，Linux 只支持 Wayland。

### 路线图
- [x] 设置主密码/登录验证
- [x] 密码的增删改查
- [x] 密码生成器
- [x] 一个密码多个站点
- [x] google authenticator 
- [x] aes加密数据库文件
- [x] chrome/edge插件
  - [x] 自动填写密码
  - [x] 自动填写用户名
- [ ] iTerm/Windows Terminal插件
- [x] OSX
- [x] Linux
- [ ] iOS/Android
- [ ] 多语言
- [x] ui
- [x] 多设备同步

# GacPass
GacPass is a local password management software for Windows, macOS and Linux.
GacPass associates one website and one password as an entry, allowing to be added/removed/edited and search by website.
When adding password, one can easily generate complex code using code generator.
Copying a password is as simple as double clicking an entry, or selecting it with the arrow keys in the search box and pressing Enter.

- Copied text is cleared from the clipboard after 30 seconds, and immediately when locking or quitting, unless something else has been copied since.
- Deleting an entry can be undone for 6 seconds; only then is it really deleted and synced. Locking or quitting completes a pending deletion at once.
- Entries are organized with tags: click “+ 标签” in an entry, or drag entries onto a tag in the sidebar. ⌘-click (Ctrl-click on Linux and Windows) selects several entries or filters by several tags; a search starting with `#` looks for tags, `#group/tag` only looks in that group, and `#group/` finds any tag in it. Tag names are unique within a group but may repeat across groups; moving a tag to a group that already has the name merges the two, which can be undone.
- The buttons at the bottom left switch between the dark and light theme, lock the vault and open the settings.

### Download and install

Download from [GitHub Releases](https://github.com/roodkcab/gacpass/releases) and check your file against the matching `SHA256SUMS.txt`. See the [release notes](RELEASE.md) for requirements, first-launch warnings and 1.x import instructions. Import an old database before creating a vault.

- Windows 10/11 x64 — Double-click `GacPass-2.0-windows-x64.exe`.
- Apple Silicon Mac — Unzip `GacPass-2.0-macos-arm64.zip`, move `GacPass.app` to Applications and open it.
- Linux x86_64 Wayland — Extract `GacPass-2.0-linux-x86_64.tar.gz` into an empty folder, keep the directory structure and run `./bin/GacPass`.

### Building
Windows 10/11 (x64), macOS (Apple Silicon) and Linux (Wayland) are supported. CMake 3.25 or later is required. The first build downloads SQLite3MultipleCiphers (and builds OpenSSL on macOS and Windows).

macOS (with Xcode):
```sh
cmake -S . -B build
cmake --build build -j8
ctest --test-dir build --output-on-failure
cp -R build/GacPass.app ~/Applications/
```

The app includes a Safari extension. The default signature is ad hoc. To use a signing identity in your keychain, add `-DGACPASS_SIGN_IDENTITY="<signing identity>"` to the CMake configuration command in a session with access to its private key. Signing errors stop the build. Self-builds do not include certificates, provisioning profiles or notarization.

Linux (requires clang 23 or a similarly recent version, gcc does not work; OpenSSL 3.5 or later; development packages of wayland, xkbcommon, cairo, pango, fontconfig, glib2, libdecor, libX11, libXfixes and liburing):
```sh
CC=clang CXX=clang++ cmake -S . -B build
cmake --build build -j8
ctest --test-dir build --output-on-failure
cmake --install build --prefix ~/.local
```

The user interface is in `View/`; colors are defined only in `View/Theme.cpp`. It is available in Chinese only.

On Windows 10/11 x64, install Visual Studio 2026 with Desktop development with C++, including MSVC, the Windows SDK and the CMake tools. Use Open Folder on the repository root, select the `windows` preset and build the `GacPass` target. From a Developer Command Prompt you can also run

```bat
cmake --preset windows
cmake --build --preset windows
ctest --test-dir out/windows -C Release --output-on-failure
```

Copy just `out/windows/Release/GacPass.exe`. The old `Gacpass.sln` cannot build this version. The Windows executable includes the browser bridge and extension files.

### Data
Data directory: `%LOCALAPPDATA%\GacPass` on Windows, `~/Library/Application Support/GacPass` on macOS, `${XDG_DATA_HOME:-~/.local/share}/GacPass` on Linux, or `GACPASS_HOME` if set.
- `gacpass.db`: the fully encrypted database
- `vault.json`: the data key encrypted by the master password; always back up both files together
- `theme`: the chosen dark or light theme

Data cannot be recovered without the master password. The vault locks after 10 idle minutes, which can be changed in the settings (设置). Existing encrypted vaults open directly. On the first unlock, entries with a website of the server or database type get a tag of that name (服务器, 数据库).

### Importing an old database
Close GacPass first. The old database is opened read-only and its login password becomes the new master password. Importing is refused if a vault already exists.
```sh
GacPass --import <old database> [--set-username <old id>=<value>]...
GacPass --verify-import <old database>
```
Verification prints only counts and the old ids and field names that differ. The exit code is 0 if everything matches and 3 if there are differences (fields changed by `--set-username` are listed too).
On macOS the program is `GacPass.app/Contents/MacOS/GacPass`.

### Syncing devices
Devices sync directly with each other, without a server. Each device has its own vault and master password, and syncing happens only while both are unlocked.

1. Open the devices page (设备) on both devices and turn on syncing (同步). The default TCP port is 21847, which firewalls must allow. If macOS asks for access to the local network, allow it.
2. Click "等对方连接这台电脑" (wait for the other device) on one device. On the other, enter the address of the first one (like `192.0.2.1:21847`) and click "连接" (connect).
3. Click "两边一致" (codes match, pair) on both devices only if both show the same 6-digit code.

Paired devices sync automatically and reconnect every 10 seconds after a disconnection. Good to know:
- Upgrade all paired devices together. Devices with different versions of the sync protocol do not sync; no data is affected, and syncing resumes once all are upgraded.
- Addresses must be numeric IPs; host names are not supported. Only the device on which the address was entered connects actively. Pair again if the IP of the other device changes.
- Different fields of an entry are merged separately. For the same field the later change wins, and the overwritten value is kept in the history.
- If one device deletes an entry and another edits it, it is deleted, regardless of the order.
- Do not copy a vault to another device and pair them, this is refused. Create a new vault on the second device.
- After restoring an old backup, sync before editing; otherwise some changes made after the backup may not come back.
- Changes dated more than 24 hours ahead of the local time are rejected. If the clock of a device was ahead by that much while data was edited, its new changes stay rejected even after the clock is corrected, until the time of the other devices catches up.
- A field cannot be larger than 1 MiB.

### Browser extension

**Safari (macOS)**

1. Move `GacPass.app` to Applications and open it once. Enable GacPass in Safari → Settings → Extensions and allow access to the login page when prompted. Skip the Chrome installer.
2. For an ad-hoc build, turn on “Show features for web developers” under Safari → Settings → Advanced and select “Allow unsigned extensions” under Developer. Repeat the latter after quitting Safari. Older Safari versions without document targeting or input visibility checks may be unable to fill forms.
3. Follow “Pairing and removal” below. On a login page, press ⌘Y or click the toolbar icon. Place the windows side by side and keep the popup open while comparing codes.

**Edge and Chrome on Windows**

1. Unlock GacPass and go to “设备” (Devices) → “浏览器” (Browsers). Click “连接 Edge 和 Chrome” to register both browsers for your Windows account. After moving or upgrading GacPass, open the new executable once to refresh the path and extension files.
2. Click “打开插件文件夹” (Open extension folder) and copy the folder path. Enable Developer mode at `edge://extensions` or `chrome://extensions`, choose “Load unpacked” and select that folder. Reload the extension there after upgrading.
3. Follow the pairing instructions below. To disconnect, revoke the paired browsers, remove the extension from each browser and click “取消登记” (Unregister) on the Devices page. This unregisters both browsers.

**Chromium browsers on macOS and Linux**

1. Run the install script to register the bridge program for the current user (Chrome and Edge on macOS, Chrome and Chromium on Linux). Run it again after moving GacPass; use `--uninstall` to remove it.
   - macOS: `GacPass.app/Contents/Resources/install-native-host.sh`
   - Linux: `./share/gacpass/install-native-host.sh` in the download or `~/.local/share/gacpass/install-native-host.sh`
2. Turn on developer mode on the extensions page of the browser, choose "Load unpacked" and select the `Chrome` directory in the extracted package or this repository.

**Pairing and removal (all browsers)**

1. Unlock GacPass and click “配对浏览器” (Pair browser) under “设备” (Devices). Open the extension on a login page and click “配对” (Pair). Pair each browser profile separately. Device sync can stay off.
2. Compare the two six-digit codes. Cancel if they differ. If they match, click “两边一致” (Codes match) in the popup first, then in GacPass. Closing the popup before confirming cancels pairing. After confirming, you can close it and reopen it to see the result. If pairing times out or the vault locks, start pairing again.
3. To revoke a browser, choose “移除” (Remove) under “浏览器” (Browsers) on the Devices page. This disconnects it immediately. It must pair again before it can reconnect.

On Windows or macOS, press Ctrl+Y (Command+Y on macOS) or click the extension on a login page to bring up GacPass if it is locked or closed. The popup tries once each time it opens. Click “打开 GacPass” (Open GacPass) to retry. Enter the master password only in the GacPass window. Unlock on the first try within 60 seconds and focus returns to the browser. If you enter a wrong password, switch away or open GacPass yourself, focus stays where you put it.

Keep the popup open. Once you unlock GacPass, it fills a single match automatically or lists multiple matches for you to choose from. Clicking “打开 GacPass” restarts the 60-second wait. If you close the popup, reload, navigate away, switch tabs or leave GacPass locked for 60 seconds, the popup stops waiting. Press Ctrl+Y (Command+Y on macOS) again to fill. On Linux, open and unlock GacPass manually first.

With GacPass unlocked, press Ctrl+Y (Command+Y on macOS) or click the extension button on a login page. Only sites whose host name equals the website of an entry, or is a subdomain of it, are filled: an entry for `example.com` also works on `login.example.com`, but not the other way round.

- Public suffixes are not treated specially: a website stored as `com` or `github.io` matches every site below it.
- Internationalized domain names must be stored in their `xn--` form.
- Every website of an entry is matched.
- Filling from the browser does not count as activity and does not postpone the auto lock.

### Security design
- **Vault**: the whole database file is encrypted with the `sqlcipher` scheme of SQLite3MultipleCiphers (AES-256 with HMAC), using a random 256-bit data key. The data key is wrapped with AES-256-GCM by a key derived from the master password with Argon2id (256 MiB, 3 iterations). Neither the master password nor a hash of it is stored. Changing the master password only wraps the data key again.
- **Locking**: closes the database, disconnects syncing and wipes keys and entries from memory. Copies of text inside the font and graphics libraries of the system cannot be wiped: on macOS the layout library keeps the last text laid out in an input box, possibly a password, until later text overwrites it or GacPass quits.
- **Sync**: each device has a self-signed ML-DSA-65 certificate, whose private key is stored in the encrypted database. Connections use TLS 1.3 only, with `X25519MLKEM768` as the only key exchange, mutual authentication and pinned certificates. Devices that are not paired are refused. The 6-digit code is computed from both certificates, random numbers that are committed before being revealed, and the TLS session, in order to detect a man in the middle.
- **Browser**: the background script uses native messaging to reach the Safari native extension or the Chrome bridge. Web scripts never connect to the port. Only while unlocked, GacPass listens on `127.0.0.1` on the first available port from 21848 to 21851. Devices shows a warning if all are busy. The native client tries each port and identifies GacPass by its pinned certificate fingerprint. Connections use the same TLS 1.3 hybrid key exchange, mutual authentication and pairing code algorithm as device sync, with separate certificates and ALPN protocols. The server key and paired browser certificates stay in the local encrypted vault and are never synced. The bridge stores its private key and the server fingerprint in `browser-<profile ID>` in the data directory. Windows restricts access to the current user, SYSTEM and Administrators. Other platforms use mode 600. Safari stores its private key and server fingerprint with the same permissions in the extension’s own sandbox container. Only paired browsers can query entries. GacPass checks the host name again before returning a password.
- **Not protected against**: malware already running as your user, or a compromised operating system.

### Known limitations
- Only Apple Silicon is supported on macOS, and only Wayland on Linux.

### Roadmap
- [x] register/login
- [x] add/delete/edit/search code
- [x] code generator
- [x] one password multiple site
- [x] google authenticator 
- [x] aes encrypt db file
- [x] chrome/edge plugin
  - [x] input password automatically
  - [x] input username automatically
- [ ] iTerm/Windows Terminal plugin
- [x] OSX
- [x] Linux
- [ ] iOS/Android
- [ ] multi language
- [x] ui
- [x] sync on multiple device

