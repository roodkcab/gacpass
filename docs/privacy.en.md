# Privacy policy

[← Back to the README](../README.en.md) · [中文](privacy.md)

Effective January 2, 2027. This policy covers the GacPass desktop app and the GacPass browser extension.

**GacPass does not collect any of your data.** There is no account, no server, no telemetry, no analytics and no advertising. Neither the app nor the extension uploads any data to the developer or to third-party servers.

## Data kept on your computer

- The names, user names, passwords, two-factor keys, websites and tags you enter are stored in an encrypted vault on your computer. Neither the master password nor a hash of it is stored.
- GacPass reads QR images pasted into the two-factor key field on your device. It never saves or uploads the images. Saving the entry stores the key in the encrypted vault.
- The data directory also holds a few files outside the vault: the data key, encrypted with your master password; your theme and language preferences; and local identity files for paired browsers, which only your user, the system and administrators can read and which contain none of your passwords.
- The [user guide](guide.en.md#data-and-backup) explains where the data directory is and how to back it up. Uninstalling GacPass does not delete it. To erase your data, delete that directory and any backups you made.

## Device sync

Nothing syncs by default. Only after you pair two devices and compare their codes do they connect directly to each other, on your local network or at the address you enter, with end-to-end encryption and no relay server. Devices that are not paired are always refused.

## Browser extension

- The extension can look up entries in an unlocked GacPass only after you authorize it by pairing. It does so through native messaging on your computer.
- When you open the extension, it reads the address of the current tab to find matching entries, and fills the user name and password into that page.
- The extension sends nothing to external networks and keeps no browsing history. It stores only a random identifier in the browser. What you fill into a page is handled by that website under its own privacy policy.

## Clipboard

Copied passwords are cleared from the clipboard after 30 seconds, and immediately when GacPass locks or quits.

## Source code and contact

GacPass is open source, so you can verify all of this in the code: [github.com/roodkcab/gacpass](https://github.com/roodkcab/gacpass). The [security design](security.en.md) describes the encryption.

For privacy questions, [open an issue](https://github.com/roodkcab/gacpass/issues). Issues are public, so do not include passwords or other sensitive details.

Changes to this policy will be published on this page, and its history is available in the repository.
