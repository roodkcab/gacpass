# GacPass

GacPass是一个本地密码管理工具。
使用简单方便，支持增/删/改，以及通过website搜索。
当新增密码时，您可以方便的通过密码生成器生成复杂密码。
双击密码本列表中一行即可复制密码到剪贴板。

### 构建
支持 macOS（Apple Silicon）和 Linux（Wayland）。需要 CMake 3.25 以上，首次构建会联网下载 SQLite3MultipleCiphers（macOS 还会下载并编译 OpenSSL）。

macOS（安装 Xcode）：
```sh
cmake -S . -B build
cmake --build build -j8
ctest --test-dir build --output-on-failure
cp -R build/GacPass.app ~/Applications/
```

Linux（需要 clang 23 或相近的新版本，不能用 gcc；另需 OpenSSL 3.5 以上，以及 wayland、xkbcommon、cairo、pango、fontconfig、glib2、libdecor、libX11、libXfixes、liburing 的开发包）：
```sh
CC=clang CXX=clang++ cmake -S . -B build
cmake --build build -j8
ctest --test-dir build --output-on-failure
cmake --install build --prefix ~/.local
```

`UI/Source` 由 GacGen 根据 `UI/Resource.xml` 生成，修改 `UI/*.xml` 后需要用 [Release](https://github.com/vczh-libraries/Release) 中的 GacGen 重新生成，版本见 `ThirdParty/README.md`。

Windows 工程（`Gacpass.sln` 等）仅保留，不再维护，不保证能编译。

### 数据
数据目录：macOS 为 `~/Library/Application Support/GacPass`，Linux 为 `${XDG_DATA_HOME:-~/.local/share}/GacPass`，可用环境变量 `GACPASS_HOME` 指定。
- `gacpass.db`：整库加密的数据库
- `vault.json`：用主密码加密的数据密钥，两个文件必须一起备份

忘记主密码无法找回数据。空闲 10 分钟自动锁定，可在 Settings 中修改。

### 导入旧版数据库
先关闭 GacPass。旧库只读打开，旧的登录密码成为新的主密码；已有保险库时拒绝导入。
```sh
GacPass --import <旧库路径> [--set-username <旧id>=<值>]...
GacPass --verify-import <旧库路径>
```
核对结果只输出条数和不一致的旧 id、字段名；退出码 0 为完全一致，3 为有差异（用 `--set-username` 改过的字段也会列出）。
macOS 上的程序路径是 `GacPass.app/Contents/MacOS/GacPass`。

### 浏览器插件
1. 运行安装脚本，为当前用户注册桥接程序（macOS 支持 Chrome、Edge，Linux 支持 Chrome、Chromium）。移动 GacPass 后要重新运行；加 `--uninstall` 卸载。
   - macOS：`GacPass.app/Contents/Resources/install-native-host.sh`
   - Linux：`~/.local/share/gacpass/install-native-host.sh`
2. 在浏览器的扩展管理页打开开发者模式，选择“加载已解压的扩展程序”，指向本仓库的 `Chrome` 目录。

GacPass 解锁后，在登录页按 Ctrl+Y（macOS 为 Command+Y）或点插件按钮填写。只填写主机名与条目网址相同、或是其子域的网站：条目写 `example.com` 时也用于 `login.example.com`，反过来不行。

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
- [ ] ui
- [ ] 多设备同步

# GacPass
GacPass is a local password management software for macOS and Linux.
GacPass associates one website and one password as an entry, allowing to be added/removed/edited and search by website.
When adding password, one can easily generate complex code using code generator.
Copying a password is as simple as double clicking an entry.

### Building
macOS (Apple Silicon) and Linux (Wayland) are supported. CMake 3.25 or later is required. The first build downloads SQLite3MultipleCiphers (and builds OpenSSL on macOS).

macOS (with Xcode):
```sh
cmake -S . -B build
cmake --build build -j8
ctest --test-dir build --output-on-failure
cp -R build/GacPass.app ~/Applications/
```

Linux (requires clang 23 or a similarly recent version, gcc does not work; OpenSSL 3.5 or later; development packages of wayland, xkbcommon, cairo, pango, fontconfig, glib2, libdecor, libX11, libXfixes and liburing):
```sh
CC=clang CXX=clang++ cmake -S . -B build
cmake --build build -j8
ctest --test-dir build --output-on-failure
cmake --install build --prefix ~/.local
```

`UI/Source` is generated from `UI/Resource.xml` by GacGen in [Release](https://github.com/vczh-libraries/Release). Regenerate it after changing `UI/*.xml`; see `ThirdParty/README.md` for the version.

The Windows project files (`Gacpass.sln` etc.) are kept but no longer maintained.

### Data
Data directory: `~/Library/Application Support/GacPass` on macOS, `${XDG_DATA_HOME:-~/.local/share}/GacPass` on Linux, or `GACPASS_HOME` if set.
- `gacpass.db`: the fully encrypted database
- `vault.json`: the data key encrypted by the master password; always back up both files together

Data cannot be recovered without the master password. The vault locks after 10 idle minutes, which can be changed in Settings.

### Importing an old database
Close GacPass first. The old database is opened read-only and its login password becomes the new master password. Importing is refused if a vault already exists.
```sh
GacPass --import <old database> [--set-username <old id>=<value>]...
GacPass --verify-import <old database>
```
Verification prints only counts and the old ids and field names that differ. The exit code is 0 if everything matches and 3 if there are differences (fields changed by `--set-username` are listed too).
On macOS the program is `GacPass.app/Contents/MacOS/GacPass`.

### Browser extension
1. Run the install script to register the bridge program for the current user (Chrome and Edge on macOS, Chrome and Chromium on Linux). Run it again after moving GacPass; use `--uninstall` to remove it.
   - macOS: `GacPass.app/Contents/Resources/install-native-host.sh`
   - Linux: `~/.local/share/gacpass/install-native-host.sh`
2. Turn on developer mode on the extensions page of the browser, choose "Load unpacked" and select the `Chrome` directory of this repository.

With GacPass unlocked, press Ctrl+Y (Command+Y on macOS) or click the extension button on a login page. Only sites whose host name equals the website of an entry, or is a subdomain of it, are filled: an entry for `example.com` also works on `login.example.com`, but not the other way round.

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
- [ ] ui
- [ ] sync on multiple device

![gacpas](https://user-images.githubusercontent.com/1700820/89509953-89b38800-d802-11ea-9aec-39b655940736.gif)
