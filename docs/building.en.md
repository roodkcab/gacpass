# Building GacPass

[← Back to the README](../README.en.md) · [中文](building.md)

Windows 10/11 (x64), macOS (Apple silicon) and Linux (Wayland) are supported. CMake 3.25 or later is required. The first build downloads SQLite3 Multiple Ciphers; on macOS and Windows it also downloads and builds OpenSSL.

## Windows

Install Visual Studio 2026 with the "Desktop development with C++" workload, including MSVC, the Windows SDK and the CMake tools.

Use Open Folder on the repository root, then select the `windows` preset and the `GacPass` target. Or run this in a Developer Command Prompt:

```bat
cmake --preset windows
cmake --build --preset windows
ctest --test-dir out/windows -C Release --output-on-failure
```

The result is a single file, `out/windows/Release/GacPass.exe`.

> [!NOTE]
> The old `Gacpass.sln` in the repository cannot build this version. Browser extensions and the browser bridge are not available on Windows yet.

## macOS

Install Xcode, then run:

```sh
cmake -S . -B build
cmake --build build -j8
ctest --test-dir build --output-on-failure
cp -R build/GacPass.app ~/Applications/
```

The app includes a Safari extension and is signed ad hoc by default. To use a signing identity from your keychain, add `-DGACPASS_SIGN_IDENTITY="<signing identity>"` to the configuration command and build in a login session that can access its private key. Signing errors stop the build. Your own builds do not include certificates, provisioning profiles or notarization.

## Linux

You need:

- clang 23 or a similarly recent version; gcc does not work
- OpenSSL 3.5 or later
- development packages of wayland, xkbcommon, cairo, pango, fontconfig, glib2, libdecor, libX11, libXfixes and liburing

```sh
CC=clang CXX=clang++ cmake -S . -B build
cmake --build build -j8
ctest --test-dir build --output-on-failure
cmake --install build --prefix ~/.local
```

## Source layout

| Directory | Contents |
|---|---|
| `View/` | The interface; colors are defined only in `View/Theme.cpp` |
| `ViewModel/` | State and actions behind the interface |
| `Lib/` | Vault, one-time codes, password generator and more, independent of the interface |
| `Sync/` | Device sync and encrypted connections |
| `Bridge/`, `Chrome/`, `Safari/` | Browser extensions and the bridge program |
| `Packaging/` | Icons, fonts and packaging scripts |
| `tests/` | Tests |
| `ThirdParty/` | Third-party sources; origins and changes are listed in [`ThirdParty/README.md`](../ThirdParty/README.md) |
