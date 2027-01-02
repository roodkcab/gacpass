<div align="center">

<img src="docs/images/icon.png" width="112" alt="GacPass icon">

# GacPass

**Your passwords stay on your own devices**

An open-source, local password manager for Windows, macOS and Linux.<br>
No account, no server. Devices sync directly with each other, encrypted.

[![Latest release](https://img.shields.io/github/v/release/roodkcab/gacpass?style=flat-square&label=release&color=4f8fff)](https://github.com/roodkcab/gacpass/releases/latest)
[![License](https://img.shields.io/badge/license-Apache--2.0-12b596?style=flat-square)](LICENSE.md)

[**Download**](#download) · [User guide](docs/guide.en.md) · [Security design](docs/security.en.md) · [Privacy policy](docs/privacy.en.md) · [Building](docs/building.en.md) · [中文](README.md)

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/vault-dark-en.png">
  <img src="docs/images/vault-light-en.png" width="880" alt="The GacPass main window: tags on the left, entries in the middle, and the user name, password and one-time code on the right">
</picture>

</div>

## Features

| Feature | What it does |
|---|---|
| 🔒 **Fully encrypted vault** | The whole database file is encrypted with AES-256. Argon2id protects the key with your master password. Neither the password nor its hash is stored. |
| 🔄 **Direct device sync** | Compare a 6-digit code once and two devices sync directly, without any server. Connections use a post-quantum hybrid key exchange. |
| 🎲 **Password generator** | New entries start with a random password. Adjust its length and number of symbols or type your own. |
| 🌐 **Browser filling** | Press <kbd>⌘</kbd><kbd>Y</kbd> or <kbd>Ctrl</kbd><kbd>Y</kbd> on a login page to fill in the user name and password. Works with Safari and Chromium browsers. |
| ⏱️ **Built-in two-factor authentication** | Paste a screenshot of the site’s setup QR code to generate six-digit verification codes. |
| 🏷️ **Tags and groups** | Drag entries onto a tag, then find them with a search like `#work/mail`. |
| 🧹 **Cleans up after itself** | Copied passwords leave the clipboard after 30 seconds, and the vault locks after 10 idle minutes. |
| 🌍 **Seven languages** | Choose English, Simplified Chinese, Japanese, French, German, Spanish or Arabic in Settings → Language. |
| 🎨 **Native interface** | Written in C++ with [GacUI](https://github.com/vczh-libraries/GacUI), with no embedded browser. Comes with a dark and a light theme. |

<div align="center">
<img src="docs/images/devices-en.png" width="880" alt="Devices with separate sections for device sync and browser autofill">
</div>

## Download

Get the latest version from [GitHub Releases](https://github.com/roodkcab/gacpass/releases/latest).

| System | File | Install |
|---|---|---|
| **Windows** 10/11 x64 | `GacPass-*-windows-x64.exe` | Double-click to run, nothing to install |
| **macOS** 13.3+, Apple silicon | `GacPass-*-macos-arm64.zip` | Unzip and move to Applications |
| **Linux** x86_64, Wayland | `GacPass-*-linux-x86_64.tar.gz` | Extract and run `./bin/GacPass` |

> [!NOTE]
> The downloads have no paid code signature, so Windows and macOS may block the first launch. The [release notes](RELEASE.md) explain how to allow it and list the Linux dependencies. Check your file against `SHA256SUMS.txt` first.

## Quick start

1. **Set a master password.** Open GacPass, choose a master password and unlock the vault.
2. **Add an entry.** Click <kbd>+</kbd> next to search and enter a name or website. For an existing account, replace the random password with the one you already use. Click **Save**.
3. **Edit an entry.** Select it, click the pencil in the details pane, make your changes and click **Save**. [Changing and restoring passwords](docs/guide.en.md#everyday-use)
4. **Copy a password.** Double-click an entry, or select it in the search box and press Enter.
5. **Connect a browser or another device.** On Devices, select Add browser or Add device. Confirm only if both sides show the same 6-digit code. To pair a browser, follow the setup steps, then click the GacPass toolbar icon on any page and select “Pair”. Confirm in the extension first, then in GacPass.

> [!IMPORTANT]
> Your data **cannot be recovered** without the master password. Always back up `gacpass.db` and `vault.json` together; here is [where to find them](docs/guide.en.md#data-and-backup).

Upgrading from 1.x? [Import the old database](docs/guide.en.md#importing-a-1x-database) **before** you create a new vault.

Upgrading from 2.0 or 2.1? Quit GacPass, replace the app and update the [extension](docs/guide.en.md#browser-extension). Your vault and pairings carry over. If you skipped **Use** after generating a password, the entry may have an empty password. See the [release notes](RELEASE.md#gacpass-22-in-english) for what to check.

## Platform support

| | Windows | macOS | Linux |
|---|:---:|:---:|:---:|
| Passwords, one-time codes, tags | ✅ | ✅ | ✅ |
| Device sync | ✅ | ✅ | ✅ |
| Extension for Chromium browsers | ✅ | ✅ | ✅ |
| Safari extension | — | ✅ | — |
| Bringing up the GacPass window from the extension | ✅ | ✅ | — |

## Security

```mermaid
flowchart LR
    P([Master password]) -->|Argon2id| K[Wrapping key]
    K -->|AES-256-GCM| D[Random data key]
    D -->|AES-256 + HMAC| V[(gacpass.db)]
    V <-->|TLS 1.3 · X25519MLKEM768 · ML-DSA-65| O[(Your other device)]
```

- Changing the master password only wraps the data key again; the vault itself is not re-encrypted.
- Every device has its own certificate. Unpaired devices are refused, and the 6-digit code reveals a man in the middle.
- Locking closes the database, drops connections and wipes keys and entries from memory.

GacPass **cannot protect you** from malware already running as your user, or from a compromised operating system. The [security design](docs/security.en.md) has the details, including what cannot be wiped.

## Building

CMake 3.25 or later is required. On macOS, for example:

```sh
git clone https://github.com/roodkcab/gacpass.git
cd gacpass
cmake -S . -B build
cmake --build build -j8
ctest --test-dir build --output-on-failure
```

Windows and Linux need different toolchains; see [Building GacPass](docs/building.en.md).

## Roadmap

- [ ] iTerm and Windows Terminal plugins
- [ ] iOS and Android

Found a problem or have an idea? [Open an issue](https://github.com/roodkcab/gacpass/issues).

## Credits and license

GacPass is built on [GacUI](https://github.com/vczh-libraries/GacUI), [iGac](https://github.com/vczh-libraries/iGac), [wGac](https://github.com/vczh-libraries/wGac), [SQLite3 Multiple Ciphers](https://github.com/utelle/SQLite3MultipleCiphers), [OpenSSL](https://github.com/openssl/openssl) and the [Geist](https://github.com/vercel/geist-font) typeface.

The code is released under the [Apache License 2.0](LICENSE.md). Third-party licenses are in [`ThirdParty/licenses`](ThirdParty/licenses).
