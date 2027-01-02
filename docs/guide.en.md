# User guide

[← Back to the README](../README.en.md) · [中文](guide.md)

- [Everyday use](#everyday-use)
- [Syncing devices](#syncing-devices)
- [Browser extension](#browser-extension)
- [Data and backup](#data-and-backup)
- [Importing a 1.x database](#importing-a-1x-database)

Choose **Settings → Language** to follow the system or select English, Simplified Chinese, Japanese, French, German, Spanish or Arabic. The extension follows your browser’s language.

## Everyday use

**New entries.** Click **+** beside the search box. The password is already filled in. Enter a name or leave it blank to use a name based on the first website. Use **Add website** for another address. For an existing account, replace the generated password with your actual password.

**Tagging an entry.** When adding or editing an entry, click **+ Tag**. Pick from the list or type the full name. Moving to another field or saving accepts that name even without Enter. If several tags share a name, the first in sidebar order wins. Pick a different one explicitly if needed. Tags are saved with the entry.

**Editing.** Click the pencil in the details pane. Focus the password field to reveal or edit it. Clearing it and saving leaves the entry without a password. Click the circular arrows to generate another password. Use the sliders to adjust the length and number of symbols. Each adjustment generates a new password. The strength indicator is advisory.

**Restoring a password.** Before saving, click the restore link below the password field to cycle through the original password, passwords you typed and generated passwords you copied. Saving, discarding changes or locking clears these temporary copies. Editing an entry does not change your password on the website.

**Two-factor key (Google Authenticator).** From the site’s two-factor setup page, copy the key, a screenshot of the QR code or an `otpauth://totp/` link. Click the key field and press Ctrl+V (⌘V on macOS). For a screenshot, copy the image itself. GacPass reads it locally and fills in just the key. Check the six-digit code and countdown, complete setup on the site and save the entry.

GacPass supports six-digit SHA1 codes that refresh every 30 seconds. An unreadable image or unsupported format leaves the existing key unchanged. If you keep passwords and two-factor keys in the same vault, a leaked master password can expose both.

**Save or cancel.** Click **Save** or press Ctrl+S (⌘S on macOS). Enter also saves in the name, user name, password, two-factor key and website fields. In the tag field, Enter selects a tag. Press Esc or click **Cancel** to leave. For unsaved changes, choose **Keep editing** or **Discard changes**. Locking or quitting clears drafts immediately.

**Copying.** Double-click an entry, or select it in the search box with the arrow keys and press Enter, to copy the password. Copied text leaves the clipboard after 30 seconds, and immediately when GacPass locks or quits. If you have copied something else in the meantime, GacPass leaves it alone.

**Deleting.** A deletion can be undone for 6 seconds; only then is it final and synced to other devices. Locking or quitting completes a pending deletion at once.

**Tags.** Click “+ Tag” in an entry, or drag entries onto a tag in the sidebar. <kbd>⌘</kbd>-click (<kbd>Ctrl</kbd>-click on Windows and Linux) selects several entries or filters by several tags. Tag names are unique within a group but may repeat across groups. Moving a tag to a group that already has the name merges the two, which can be undone.

**Searching tags**

| Type | To find |
|---|---|
| `#tag` | the tag in any group |
| `#group/tag` | the tag in that group only |
| `#group/` | any tag in that group |

**Locking.** The vault locks after 10 idle minutes; you can change this in Settings. The buttons at the bottom left switch between the dark and light theme, lock the vault and open the settings.

## Syncing devices

Devices sync directly with each other, without a server. Each device has its own vault and master password, and syncing happens only while both are unlocked.

1. Unlock both computers and choose Devices → Add device on each. The default TCP port is 21847, which firewalls must allow. If macOS asks for access to the local network, allow it.
2. Select “Show this address” on one computer. On the other, select “Enter the other address”, type the address shown, for example `192.0.2.1:21847`, and click “Connect”.
3. Compare all six digits. If they differ, select “No, cancel”. If they match, click “Codes match” on both devices, then “Done”. If the code changes, compare it again.

Showing an address or clicking “Connect” turns on sync. If sync was off, leaving without pairing turns it off again. Paired devices sync automatically and reconnect every 10 seconds after a disconnection.

> [!WARNING]
> Do not copy a vault to another device and pair the two; this is refused. Create a new vault on the second device.

<details>
<summary><b>Sync rules and limits</b></summary>

- **Versions.** Upgrade all paired devices together. In 2.1, pressing the confirmation button for one code cannot confirm a replacement code. Devices with different versions of the sync protocol do not sync; no data is affected, and syncing resumes once all are upgraded.
- **Addresses.** Only numeric IP addresses work, not host names. Only the device on which the address was entered connects actively. Pair again if the other device's IP changes.
- **Merging.** Different fields of an entry are merged separately. For the same field the later change wins, and the overwritten value is kept in the history.
- **Deleting.** If one device deletes an entry and another edits it, it is deleted, regardless of the order.
- **Restoring a backup.** Sync before you edit anything; otherwise some changes made after the backup may not come back.
- **Clocks.** Changes dated more than 24 hours ahead of the local time are rejected. If a device's clock was ahead by that much while data was edited, its new changes stay rejected even after the clock is corrected, until the time of the other devices catches up.
- **Size.** A field cannot be larger than 1 MiB.

</details>

## Browser extension

**Upgrading from 2.0 or 2.1.** Quit GacPass and replace the application. Keep the same data directory and browser profile. On Windows, launch the new app once to refresh an existing registration and extension files. On macOS or Linux, replace the unpacked `Chrome` folder in place and rerun the registration script if you moved the app. Then click Reload on the Chromium browser’s extensions page. For Safari, restart the browser and allow unsigned extensions again. Your existing pairings carry over.

**First setup.** Unlock GacPass and select Devices → Add browser. On macOS, choose “Safari” or “Chrome and Edge”. Follow the steps for your platform.

### Edge and Chrome on Windows

1. Click “Connect” to register both browsers for your Windows account. After moving or upgrading GacPass, open the new executable once and reload the extension in your browser.
2. Visit `edge://extensions` or `chrome://extensions` and enable Developer mode. Click “Open folder” in GacPass to locate the extension, choose “Load unpacked” and select that folder in the browser, then click “Loaded” in GacPass.
3. Adding another browser starts at the loading step. To stop using the extension, remove the pairing and uninstall the extension, then select “…” beside Browser autofill → Disconnect Edge and Chrome.

### Installing: Safari

1. Move `GacPass.app` to Applications and open it once.
2. GacPass has no paid signature, so unsigned extensions must be allowed first: turn on “Show features for web developers” under Safari → Settings → Advanced, then select “Allow unsigned extensions” under Developer. **Repeat the second step each time you quit Safari.**
3. Enable GacPass under Safari → Settings → Extensions, and allow access to the login pages when prompted. Click “Done” in GacPass.

Older Safari versions without document targeting or input visibility checks may be unable to fill forms.

### Chromium browsers on macOS and Linux

1. Run the install script to register the bridge program for the current user. It supports Chrome and Edge on macOS, and Chrome and Chromium on Linux.

   | System | Script |
   |---|---|
   | macOS | `GacPass.app/Contents/Resources/install-native-host.sh` |
   | Linux download | `./share/gacpass/install-native-host.sh` |
   | Linux, own build | `~/.local/share/gacpass/install-native-host.sh` |

   Click “Done” in GacPass after running the command. Run it again after moving GacPass. Use `--uninstall` to remove it.
2. Turn on developer mode on the browser's extensions page, choose “Load unpacked” and select the `Chrome` directory in the download or in this repository. Click “Loaded” in GacPass.

### Pairing

Each browser profile is paired separately. Device sync can stay off.

1. Complete the steps above in “Add browser”. GacPass starts waiting automatically when “Pair” opens.
2. On any page, press <kbd>⌘</kbd><kbd>Y</kbd> (<kbd>Ctrl</kbd><kbd>Y</kbd> on Windows and Linux) or click the GacPass toolbar icon, then click “Pair”. Place the two windows side by side and keep the popup open while you compare.
3. Compare the two 6-digit codes. **Cancel if they differ.** If they match, click “Codes match” in the popup first, then in GacPass.

After pairing, click “Continue filling” if it appears. Otherwise, go to the website’s login page and use the shortcut to fill in your details.

Closing the popup before confirming cancels pairing. After confirming you can close it, and reopen it to see the result. If pairing times out or the vault locks, start again.

To remove a browser, hover over its row under Devices → Browser autofill or press Tab to reach “Remove”. Select it and confirm. It is disconnected immediately and must pair again.

### Filling

Press <kbd>⌘</kbd><kbd>Y</kbd> (<kbd>Ctrl</kbd><kbd>Y</kbd> on Windows and Linux) on a login page, or click the extension icon.

**On Windows and macOS**, the extension brings up GacPass if it is locked or not running. Enter the master password only in the GacPass window. Keep the popup open: after you unlock, it fills a single match or lists several for you to choose from. **On Linux**, open and unlock GacPass yourself first.

<details>
<summary><b>How filling continues after unlocking</b></summary>

- The popup tries to bring up GacPass once each time it opens. If you see no window, click “Open GacPass”, which also restarts the timer.
- If you unlock on the first try within 60 seconds, focus returns to the browser. If you enter a wrong password, switch away or open GacPass yourself, focus stays where you put it.
- Closing the popup, reloading, navigating away, switching tabs or leaving GacPass locked for 60 seconds stops the wait. Use the shortcut again.

</details>

<details>
<summary><b>Which sites match</b></summary>

Only sites whose host name equals the website of an entry, or is a subdomain of it, are filled. An entry for `example.com` also works on `login.example.com`, but not the other way round.

- Every website of an entry is matched.
- Public suffixes are not treated specially: a website stored as `com` or `github.io` matches every site below it.
- Internationalized domain names must be stored in their `xn--` form.
- Filling from the browser does not count as activity and does not postpone the auto lock.

</details>

## Data and backup

| System | Data directory |
|---|---|
| Windows | `%LOCALAPPDATA%\GacPass` |
| macOS | `~/Library/Application Support/GacPass` |
| Linux | `${XDG_DATA_HOME:-~/.local/share}/GacPass` |

Set the environment variable `GACPASS_HOME` to use another location.

| File | Contents |
|---|---|
| `gacpass.db` | the fully encrypted database |
| `vault.json` | the data key, encrypted with the master password |
| `theme` | the chosen dark or light theme |
| `language` | preferred interface language |

> [!IMPORTANT]
> Always back up `gacpass.db` and `vault.json` **together**; neither opens without the other. Data cannot be recovered without the master password.

Existing encrypted vaults open directly. On the first unlock, entries with a website of the server or database type get the corresponding legacy tag. Existing tag names are preserved.

## Importing a 1.x database

**Import before you create a vault**; importing is refused if one already exists. The old database is opened read-only and not changed. Its login password becomes the new master password.

1. Back up the old database and quit GacPass.
2. Run the import command. **On Windows, PowerShell may return to the prompt early. Wait for both `Imported entries` and `Imported references` before running the verification command.**

   ```sh
   GacPass --import <old database> [--set-username <old id>=<value>]...
   GacPass --verify-import <old database>
   ```

Replace `GacPass` with the program on your system:

| System | Program |
|---|---|
| Windows | `.\GacPass-VERSION-windows-x64.exe` in PowerShell, replacing VERSION with the downloaded version |
| macOS | `GacPass.app/Contents/MacOS/GacPass` |
| Linux | `./bin/GacPass` |

Verification prints only counts and the old ids and field names that differ. The exit code is 0 if everything matches and 3 if there are differences; fields changed by `--set-username` are listed too.
