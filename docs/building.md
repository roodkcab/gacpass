# 从源码构建

[← 返回首页](../README.md) · [English](building.en.md)

支持 Windows 10/11（x64）、macOS（Apple 芯片）和 Linux（Wayland）。需要 CMake 3.25 以上。首次构建会联网下载 SQLite3 Multiple Ciphers，macOS 和 Windows 还会下载并编译 OpenSSL。

## Windows

安装 Visual Studio 2026，勾选“使用 C++ 的桌面开发”，包含 MSVC、Windows SDK 和 CMake 工具。

在 Visual Studio 里选“打开文件夹”打开仓库根目录，选择 `windows` 预设和 `GacPass` 目标。也可以在开发人员命令提示符里运行：

```bat
cmake --preset windows
cmake --build --preset windows
ctest --test-dir out/windows -C Release --output-on-failure
```

成品只有 `out/windows/Release/GacPass.exe` 一个文件。

> [!NOTE]
> 仓库里旧的 `Gacpass.sln` 编不出新版。Windows 版的浏览器桥接程序和插件文件都内嵌在 GacPass.exe 中。

## macOS

安装 Xcode，然后运行：

```sh
cmake -S . -B build
cmake --build build -j8
ctest --test-dir build --output-on-failure
cp -R build/GacPass.app ~/Applications/
```

应用自带 Safari 扩展，默认使用 ad-hoc 签名。要用钥匙串里的签名身份，在配置命令后加上 `-DGACPASS_SIGN_IDENTITY="<签名身份>"`，并在能访问对应私钥的登录会话里构建。签名失败会中止构建。自行编译不包含证书、描述文件和公证。

## Linux

需要：

- clang 23 或相近的新版本，不能用 gcc
- OpenSSL 3.5 以上
- 以下库的开发包：wayland、xkbcommon、cairo、pango、fontconfig、glib2、libdecor、libX11、libXfixes、liburing

```sh
CC=clang CXX=clang++ cmake -S . -B build
cmake --build build -j8
ctest --test-dir build --output-on-failure
cmake --install build --prefix ~/.local
```

## 代码结构

| 目录 | 内容 |
|---|---|
| `View/` | 界面，颜色只在 `View/Theme.cpp` 里定义 |
| `ViewModel/` | 界面背后的状态和操作 |
| `Lib/` | 保险库、验证码、密码生成等，不依赖界面 |
| `Sync/` | 设备同步和加密连接 |
| `Bridge/`、`Chrome/`、`Safari/` | 浏览器插件和桥接程序 |
| `Packaging/` | 图标、字体和打包脚本 |
| `tests/` | 测试 |
| `ThirdParty/` | 第三方源码，来源和改动见 [`ThirdParty/README.md`](../ThirdParty/README.md) |
