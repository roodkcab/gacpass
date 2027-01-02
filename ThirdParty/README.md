# 第三方源码

| 目录 | 来源 | commit / 版本 | 取用内容 |
|---|---|---|---|
| `GacUI/` | https://github.com/vczh-libraries/wGac | `6c3fae06178481cb3800ee37df0970624ebeaaa5` | `Import/` 中运行时所需的文件，macOS 与 Linux 共用 |
| `GacUI/*.Windows.*` | https://github.com/vczh-libraries/Release | `db519b02c52e89aeea74f91909691706b19b827d` | `Import/` 中的 Vlpp、VlppOS、GacUI Windows 平台文件 |
| `wGac/WGac/` | https://github.com/vczh-libraries/wGac | `6c3fae06178481cb3800ee37df0970624ebeaaa5` | Wayland 平台层 |
| `iGac/Mac/` | https://github.com/vczh-libraries/iGac | `65ec6a03611fee3a9b1adf1d8cdd3cff4d93b3d8` | macOS 平台层 |
| `quirc/` | https://github.com/dlbeer/quirc | `92ebeb5430247769c13c7836e6855fd75b75c850` | lib/ 下的四个 C 文件和两个头文件，ISC 许可见 licenses/quirc.txt |

`Packaging/fonts/` 里的 Geist 和 Geist Mono 取自 https://github.com/vercel/geist-font 1.5.0，未做修改，SIL OFL 1.1 许可证见 `licenses/Geist-OFL-1.1.txt`。

与上述 Release 对比，共用源码沿用 wGac 版本的 TUI 文档图片标签和排版逻辑，以及下面的 RenderImmediately 补丁。Vlpp.h 一致。

除下面几处修复外，以上文件未做修改，编译所需的调整都写在根目录的 `CMakeLists.txt`。

- `iGac/Mac/NativeWindow/OSX/CocoaNativeController.mm`：应用代理把重新打开事件转为进程内通知，启动期间收到的事件等主窗口显示后再转发。补丁尚未合入上游。
- `GacUI/GacUI.Windows.cpp`：DirectWrite 段落设置 Geist 字体时，使用画布从程序资源加载的私有字体集合。否则输入框只能从系统查找字体。非交互窗口站无法创建 DXGI 交换链时改画到离屏位图，避免在 RebuildCanvas 中解引用空指针。
- `GacUI/GacUI.{h,cpp}`：`GuiGraphicsHost` 增加 `RenderImmediately`，窗口最小化、隐藏或还在等帧回调时也立即画出并提交一帧。锁定时靠它清掉窗口里的明文。补丁尚未合入上游。
- `iGac/Mac/NativeWindow/OSX/ServicesImpl/CocoaScreenService.{h,mm}`：窗口不在任何屏幕上时，`GetScreen` 依次改用父窗口所在的屏幕、主屏幕，不再返回空指针使下拉框崩溃；显示器变化时刷新屏幕列表，已交出去的屏幕指针保持有效。补丁尚未合入上游。
- `wGac/WGac/` 下的 `WGacNativeWindow.{h,cpp}`、`Wayland/WaylandDisplay.{h,cpp}`、`Services/WGacScreenService.cpp`：弹出菜单的位置改变后通知合成器，屏幕尺寸改读真实输出，使下拉框紧贴控件。取自 https://github.com/roodkcab/wGac 的 `fix/popup-position` 分支，commit `59528546b88d2539c25992586117f2897374d97a`，尚未合入上游。

- `iGac/Mac/GraphicsElement/CoreGraphics/GuiGraphicsLayoutProviderCoreText.mm`：文本框去掉 `NSTextContainer` 默认的 5 点边距，文字和提示文字才能对齐。补丁尚未合入上游。
- `iGac/Mac/GraphicsElement/CoreGraphics/GuiGraphicsLayoutProviderCoreText.mm`：`CoreTextParagraph` 释放自己创建的对象。原来析构函数是空的，输入框每次排版都漏掉一份文字，锁定后密码仍在内存里。释放后，系统有时会在中文、emoji 和后面的英文之间加 1/8 字宽的间距，所以排版时把语言固定为 `en`，保持原来的间距。补丁尚未合入上游。
- `iGac/Mac/NativeWindow/OSX/CocoaWindow.{h,mm}`：滚动量按 GacUI 一格 120 的约定换算，不足 1 的部分累计到下次；横向滚动改读横向的值，不再落进键盘分支。原来滚动距离太小，慢滚时完全不动。补丁尚未合入上游。
- `iGac/Mac/NativeWindow/OSX/ServicesImpl/CocoaInputService.{h,mm}`：增加 `SetTimerInterval`，可以临时调小全局定时器的间隔，默认仍是 16 毫秒。滚动动画期间靠它提高刷新率。补丁尚未合入上游。
- `iGac/Mac/NativeWindow/OSX/CocoaBaseView.{h,mm}`、`CocoaWindow.mm`：上字或候选清空后清掉组字状态，原来之后的退格、回车、Tab、方向键都被丢掉；窗口失去焦点时丢弃没上完的字，切换输入框时由 `View/CanvasQuartz.mm` 调用 `discardMarkedText`；输入法给出了字就输入这个字，不再按键位查美式键盘表，中文标点、大写锁定下的数字、Option 字符、小键盘 9 和非美式布局才不会输错或漏掉。补丁尚未合入上游。
- `wGac/WGac/WGacNativeWindow.{h,cpp}`：内容没有变化时不再每帧重绘，只在提交新内容时请求帧回调。原来窗口可见时一直在重绘，空闲时也占用 CPU。补丁尚未合入上游。
- `wGac/WGac/Services/WGacClipboardService.cpp`：写剪贴板时附带 `x-kde-passwordManagerHint`，剪贴板历史工具据此不记录密码。补丁尚未合入上游。

- 剪贴板读图在解压前用 `Lib/ClipboardImage.h` 限制大小。涉及 `GacUI.Windows.cpp`、`CocoaClipboardService.mm` 和 `WGacClipboardService.cpp`。`CocoaImageService.{h,mm}` 在图片销毁时释放 NSImage，借用的系统图标先 retain。Wayland 还限制图片传输时间，`WGacImageService.cpp` 在释放临时 RGBA 数据前清零。

升级 iGac 或 wGac 时，如果上游还没有这些修复，需要重新套用。

构建时下载并校验 SHA-256 的依赖：SQLite3MultipleCiphers 2.8.0；macOS 和 Windows 另有 OpenSSL 3.5.10（静态链接）。Windows 使用同一份源码和 `OpenSSL-Windows/` 里的预生成文件，不需要安装或运行 Perl。

许可证见 `licenses/`。GacUI、iGac、wGac 使用 Apache 2.0 加附加限制（`licenses/GacUI.md`）。
