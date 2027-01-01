<div align="center">

<img src="docs/images/icon.png" width="112" alt="GacPass 图标">

# GacPass

**密码只存在你自己的设备上**

开源的本地密码管理器，支持 Windows、macOS 和 Linux。<br>
没有账号，没有服务器，设备之间直接加密同步。

[![最新版本](https://img.shields.io/github/v/release/roodkcab/gacpass?style=flat-square&label=%E6%9C%80%E6%96%B0%E7%89%88%E6%9C%AC&color=4f8fff)](https://github.com/roodkcab/gacpass/releases/latest)
[![构建状态](https://img.shields.io/github/actions/workflow/status/roodkcab/gacpass/release.yml?branch=master&style=flat-square&label=%E6%9E%84%E5%BB%BA)](https://github.com/roodkcab/gacpass/actions/workflows/release.yml)
[![许可证](https://img.shields.io/badge/%E8%AE%B8%E5%8F%AF%E8%AF%81-Apache--2.0-12b596?style=flat-square)](LICENSE.md)

[**下载**](#下载) · [使用指南](docs/guide.md) · [安全设计](docs/security.md) · [从源码构建](docs/building.md) · [English](README.en.md)

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/vault-dark.png">
  <img src="docs/images/vault-light.png" width="880" alt="GacPass 主界面：左侧是标签，中间是条目列表，右侧是用户名、密码和验证码">
</picture>

</div>

## 特点

| 功能 | 说明 |
|---|---|
| 🔒 **整库加密** | 整个数据库文件都用 AES-256 加密，密钥由主密码通过 Argon2id 保护。主密码和它的哈希都不保存。 |
| 🔄 **直连同步** | 两台设备核对 6 位短码后直接同步，不经过任何服务器。连接使用抗量子的混合密钥交换。 |
| 🌐 **浏览器填写** | 在登录页按 <kbd>⌘</kbd><kbd>Y</kbd> 或 <kbd>Ctrl</kbd><kbd>Y</kbd> 填入用户名和密码。支持 Safari 和 Chrome 系浏览器。 |
| ⏱️ **动态验证码** | 两步验证码和密码放在一起，点一下就能复制。 |
| 🏷️ **标签和分组** | 拖动条目就能打标签，搜索 `#工作/开发` 直接定位。 |
| 🧹 **不留痕迹** | 复制的密码 30 秒后从剪贴板清除，空闲 10 分钟自动锁定。 |
| **七种语言** | 在“设置”→“语言”选择简体中文、英语、日语、法语、德语、西班牙语或阿拉伯语。 |
| 🎨 **原生界面** | 用 C++ 和 [GacUI](https://github.com/vczh-libraries/GacUI) 编写，不内嵌浏览器。有深色和浅色两套主题。 |

<div align="center">
<img src="docs/images/unlock.webp" width="720" alt="解锁动画：一根光丝依次勾勒出整个界面">
<br><sub>解锁时，一根光丝勾勒出整个界面</sub>
</div>

## 下载

从 [GitHub Releases](https://github.com/roodkcab/gacpass/releases/latest) 下载最新版本。

| 系统 | 文件 | 安装 |
|---|---|---|
| **Windows** 10/11 x64 | `GacPass-*-windows-x64.exe` | 双击运行，不用安装 |
| **macOS** 13.3+，Apple 芯片 | `GacPass-*-macos-arm64.zip` | 解压后拖入“应用程序” |
| **Linux** x86_64，Wayland | `GacPass-*-linux-x86_64.tar.gz` | 解压后运行 `./bin/GacPass` |

> [!NOTE]
> 安装包没有付费签名，Windows 和 macOS 首次打开时可能会拦截。放行方法和 Linux 的依赖见[发布说明](RELEASE.md)，放行前请先用 `SHA256SUMS.txt` 核对文件。

## 快速上手

1. **设置主密码**　打开 GacPass，设置主密码并解锁。
2. **添加条目**　点 <kbd>+</kbd> 填写网址、用户名和密码，密码可以自动生成。
3. **复制密码**　双击条目，或在搜索框里选中后按回车。
4. **连接浏览器或其他设备**　在“设备”页点“添加浏览器”或“添加设备”，两边的 6 位短码完全相同才确认。添加浏览器时，按向导操作，在任意页面点工具栏上的 GacPass 图标，选择“配对”。先在插件里确认，再在 GacPass 里确认。

> [!IMPORTANT]
> 忘记主密码，数据就**无法找回**。备份时要同时备份 `gacpass.db` 和 `vault.json`，[数据目录在这里](docs/guide.md#数据和备份)。

从 1.x 升级，请在新建保险库**之前**[导入旧数据库](docs/guide.md#导入-1x-数据库)。

从 2.0 升级时，先退出再替换程序，重新加载[浏览器插件](docs/guide.md#浏览器插件)。保险库和配对保留。建议所有同步设备一起升级，以获得配对修复。

<img src="docs/images/devices.png" width="880" alt="设备页分别列出设备同步和浏览器填写的状态及添加入口">

## 平台支持

| | Windows | macOS | Linux |
|---|:---:|:---:|:---:|
| 密码、验证码、标签 | ✅ | ✅ | ✅ |
| 设备同步 | ✅ | ✅ | ✅ |
| Chrome 系浏览器插件 | ✅ | ✅ | ✅ |
| Safari 插件 | — | ✅ | — |
| 锁定时从插件叫出窗口 | ✅ | ✅ | — |

## 安全

```mermaid
flowchart LR
    P([主密码]) -->|Argon2id| K[包裹密钥]
    K -->|AES-256-GCM| D[随机数据密钥]
    D -->|AES-256 + HMAC| V[(gacpass.db)]
    V <-->|TLS 1.3 · X25519MLKEM768 · ML-DSA-65| O[(你的另一台设备)]
```

- 改主密码只会重新包裹数据密钥，不用重新加密整个库。
- 每台设备有自己的证书，未配对的设备一律拒绝；短码用来发现中间人。
- 锁定时关闭数据库、断开连接，并清掉内存里的密钥和条目。

GacPass **防不住**已经以你的身份运行的恶意程序，也防不住被攻破的操作系统。完整设计和清理不到的部分见[安全设计](docs/security.md)。

## 从源码构建

需要 CMake 3.25 以上。以 macOS 为例：

```sh
git clone https://github.com/roodkcab/gacpass.git
cd gacpass
cmake -S . -B build
cmake --build build -j8
ctest --test-dir build --output-on-failure
```

Windows 和 Linux 的工具链要求不同，见[构建文档](docs/building.md)。

## 路线图

- [ ] iTerm 和 Windows Terminal 插件
- [ ] iOS 和 Android

发现问题或有想法，欢迎[提 issue](https://github.com/roodkcab/gacpass/issues)。

## 致谢与许可

GacPass 基于 [GacUI](https://github.com/vczh-libraries/GacUI)、[iGac](https://github.com/vczh-libraries/iGac)、[wGac](https://github.com/vczh-libraries/wGac)、[SQLite3 Multiple Ciphers](https://github.com/utelle/SQLite3MultipleCiphers)、[OpenSSL](https://github.com/openssl/openssl) 和 [Geist](https://github.com/vercel/geist-font) 字体。

代码以 [Apache License 2.0](LICENSE.md) 发布，第三方组件的许可证见 [`ThirdParty/licenses`](ThirdParty/licenses)。
