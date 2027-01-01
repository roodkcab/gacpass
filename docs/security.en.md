# Security design

[← Back to the README](../README.en.md) · [中文](security.md)

## What GacPass does and does not protect against

| Situation | |
|---|---|
| Someone copies your data files | ✅ Useless without the master password |
| Someone eavesdrops or impersonates a device during sync | ✅ Encrypted connections, certificates verified on both sides |
| An unpaired device or browser asks for data | ✅ Always refused |
| A script on a web page asks GacPass for passwords | ✅ Pages cannot reach GacPass; they only see what you fill into that page |
| Malware already running as your user | ❌ Not protected |
| A compromised operating system | ❌ Not protected |

## Vault

- The whole database file is encrypted with the `sqlcipher` scheme of SQLite3 Multiple Ciphers (AES-256 with HMAC), using a random 256-bit data key.
- Argon2id (256 MiB of memory, 3 iterations) derives a key from the master password, which wraps the data key with AES-256-GCM.
- Neither the master password nor a hash of it is stored. Changing the master password only wraps the data key again.

## Locking

Locking closes the database, disconnects syncing and wipes keys and entries from memory.

> [!NOTE]
> Copies of text inside the system's font and graphics libraries cannot be wiped. On macOS the layout library keeps the last text laid out in an input box, possibly a password, until later text overwrites it or GacPass quits.

## Device sync

- Each device has a self-signed ML-DSA-65 certificate, whose private key is stored in the encrypted database.
- Connections use TLS 1.3 only, with `X25519MLKEM768` as the only key exchange, mutual authentication and pinned certificates. Devices that are not paired are refused.
- The 6-digit code is computed from both certificates, random numbers that are committed before being revealed, and the TLS session, in order to detect a man in the middle.

## Browser extension

```mermaid
flowchart LR
    W[Login page] --- E[Extension background]
    E -->|native messaging| B[Safari native extension<br>or Chrome bridge]
    B <-->|TLS 1.3, 127.0.0.1 only| G[Unlocked GacPass]
```

- **Port.** Only while unlocked, GacPass listens on `127.0.0.1`, on the first available port from 21848 to 21851. The devices page shows a warning if all are busy.
- **Authentication.** The native client tries each port and identifies GacPass by its pinned certificate fingerprint. Connections use the same TLS 1.3, hybrid key exchange, mutual authentication and code algorithm as device sync, with separate certificates and ALPN protocols.
- **Reading passwords.** Only paired browsers can query entries. GacPass checks the host name again before it returns a password. Scripts on web pages never connect to the port.
- **Where keys are kept.** The server key and the certificates of paired browsers stay in the local encrypted vault and are never synced. The bridge stores its private key and the server fingerprint in `browser-<profile ID>` in the data directory with mode 600. Safari keeps its private key and the fingerprint with the same permissions in the extension's own sandbox container.
