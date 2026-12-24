# 第三方源码

| 目录 | 来源 | commit / 版本 | 取用内容 |
|---|---|---|---|
| `GacUI/` | https://github.com/vczh-libraries/wGac | `6c3fae06178481cb3800ee37df0970624ebeaaa5` | `Import/` 中运行时所需的文件和 DarkSkin，macOS 与 Linux 共用 |
| `wGac/WGac/` | https://github.com/vczh-libraries/wGac | `6c3fae06178481cb3800ee37df0970624ebeaaa5` | Wayland 平台层 |
| `iGac/Mac/` | https://github.com/vczh-libraries/iGac | `65ec6a03611fee3a9b1adf1d8cdd3cff4d93b3d8` | macOS 平台层 |

`UI/Source` 由 https://github.com/vczh-libraries/Release `db519b02c52e89aeea74f91909691706b19b827d` 的 GacGen 生成。

以上文件未做修改，编译所需的调整都写在根目录的 `CMakeLists.txt`。

构建时下载并校验 SHA-256 的依赖：SQLite3MultipleCiphers 2.8.0；macOS 另有 OpenSSL 3.5.10（静态链接）。

许可证见 `licenses/`。GacUI、iGac、wGac 使用 Apache 2.0 加附加限制（`licenses/GacUI.md`）。
