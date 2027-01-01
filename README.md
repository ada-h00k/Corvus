# Corvus

**A modular desktop multi-messenger for Linux, Windows and macOS.**

Corvus brings your accounts together in one window, with one chat list, one search and one encrypted local history. It currently supports **Signal**, **Matrix**, **IRC**, **XMPP** and **Telegram**. More protocols will follow.

| Breeze Light | Breeze Dark |
|---|---|
| ![Corvus in light theme](docs/screenshots/Corvus_BreezeLight.png) | ![Corvus in dark theme](docs/screenshots/Corvus_BreezeDark.png) |

## Contents

- [Modular by design](#modular-by-design)
- [Features](#features)
- [Installation](#installation)
- [Getting started](#getting-started)
- [Data and encryption](#data-and-encryption)
- [Build from source](#build-from-source)
- [License](#license)

## Modular by design

Corvus contains no messenger protocol itself. Each messenger is a separate backend program that Corvus starts and talks to over JSON-RPC.

| Messenger | Backend | Status |
|---|---|---|
| Signal | [`corvus-cli`](https://github.com/ada-h00k/corvus-cli) | Stable |
| Matrix | [`corvus-matrix`](https://github.com/ada-h00k/corvus-matrix) | Stable |
| IRC | [`corvus-irc`](https://github.com/ada-h00k/corvus-irc) | Stable |
| XMPP | [`corvus-xmpp`](https://github.com/ada-h00k/corvus-xmpp) | Stable |
| Telegram | [`corvus-gram`](https://github.com/ada-h00k/corvus-gram) | Stable |
| More protocols | | Planned |

Corvus contains no messenger protocol itself. Each messenger is a separate backend that Corvus starts and talks to over JSON-RPC. Backends are optional, can be switched on and off under **Settings → Advanced**, and can be updated independently of the app.

## Features

- One window, one chat list, one search across all your accounts
- Direct and group chats with replies, attachments and more, depending on the messenger
- Contact profiles for Signal, Matrix, Telegram and XMPP; forwarding stays inside the same messenger
- End-to-end encryption wherever the protocol supports it
- Encrypted local history (system keychain or passphrase), optional app lock and duress password
- Desktop notifications, tray/menu-bar icon, spell checking on Linux
- Customizable chat colors and appearance

Available features differ per messenger, see [docs/PROTOCOLS.md](docs/PROTOCOLS.md).
## Installation

### Linux (x86_64 and aarch64)

#### Flatpak (recommended)

[![Get it on FlatPark](https://flatpark.org/badges/get-it-on-flatpark.svg)](https://flatpark.org/apps/io.github.ada_h00k.Corvus)

```sh
flatpak remote-add --if-not-exists --user flatpark https://dl.flatpark.org/flatpark.flatpakrepo
flatpak install --user flatpark io.github.ada_h00k.Corvus
```

All backends (`corvus-cli`, `corvus-matrix`, `corvus-irc`, `corvus-xmpp` and `corvus-gram`) and `qrencode` are included. The history key is stored through the Secret portal. If your desktop doesn't support it, use a passphrase instead.

If a saved program path is unavailable inside the Flatpak, Corvus uses the matching backend packaged with the app (`/app/bin` in the Flatpak bundle, `/app/extra/corvus/bin` in FlatPark). **Settings → Advanced** shows the resolved path. A working custom selection still takes precedence.

#### AppImage

Download the latest [`corvus-linux-x86_64.AppImage`](https://github.com/ada-h00k/Corvus/releases/latest/download/corvus-linux-x86_64.AppImage) or the ARM64 [`corvus-linux-aarch64.AppImage`](https://github.com/ada-h00k/Corvus/releases/latest/download/corvus-linux-aarch64.AppImage), then run:

```sh
chmod +x corvus-linux-x86_64.AppImage
./corvus-linux-x86_64.AppImage
```

Qt and all backends are bundled. Run with `--test-profile` to try this build with separate settings, chats, backend data and keychain entries. This profile persists under `~/.local/share/corvus-security-test/`. Use test accounts, since actions such as sending messages still reach the service. Run without the flag to use your normal profile.

Add `--install` to create an application menu entry, or `--uninstall` to remove it.

The Arch Linux package and the Flatpak bundle are also available for x86_64 and aarch64.

#### Linux installer and standalone Signal backend

The 2.5.5 beta 1 Linux installer includes `corvus-cli` for Signal. Extract `corvus-linux-x86_64-installer.tar.gz` and run `./install.sh`. Corvus keeps its copy of `corvus-cli` beside the application in `~/.local/opt/corvus/`. The installer preserves a manually installed helper. Other backends are available separately.

For the plain Linux executable, extract the standalone `corvus-cli-<version>-linux-x86_64.tar.gz` from the same release beside Corvus, or select the extracted program in **Settings → Advanced → Signal → Choose …**. Arch Linux users can install the separate [corvus-cli package](https://github.com/ada-h00k/corvus-cli/releases).

### Windows 11 or newer (x86_64)

- **Setup:** download the latest [`corvus-windows-x64-setup.exe`](https://github.com/ada-h00k/Corvus/releases/latest/download/corvus-windows-x64-setup.exe) and run it.

The setup includes all backends. The setup isn't code-signed, so SmartScreen may show a warning.

### macOS (Apple silicon)

#### Homebrew (recommended)

```sh
brew tap ada-h00k/corvus
brew install --cask corvus
```

The Cask installs the app from `corvus-macos-arm64.dmg` into **Applications**. The app includes all backends, so nothing else is needed.

#### DMG

Download the latest [`corvus-macos-arm64.dmg`](https://github.com/ada-h00k/Corvus/releases/latest/download/corvus-macos-arm64.dmg), open it and drag **Corvus** to **Applications**. The app includes all backends and `qrencode`, like the Homebrew Cask.

#### Optional: separate app and backends

To manage the app and backends separately, install the `corvus-qt` Cask instead:

```sh
brew tap ada-h00k/corvus
brew install --cask corvus-qt
brew install --cask corvus-cli
brew install --cask corvus-matrix
brew install --cask corvus-irc
brew install --cask corvus-xmpp
brew install --cask corvus-gram
brew install qrencode
```

The `corvus-qt` Cask installs the plain app from the ZIP without bundled backends or `qrencode`.

The app is ad-hoc signed, not notarized, so the first launch may require **right-click → Open**.

## Getting started

1. Start Corvus. It finds bundled backends and those on your `PATH`.
2. Open **Accounts → <messenger> → Add account …** and follow the prompts.

Setup details per messenger: [docs/PROTOCOLS.md](docs/PROTOCOLS.md).

Check for backend updates under **Help → Check for backend update**. Bundled backends are updated along with Corvus.

Corvus starts each backend as a separate program. On a first start it uses the bundled backend where available, then looks for `corvus-cli`, `corvus-matrix`, `corvus-irc`, `corvus-xmpp` and `corvus-gram` on your `PATH`. If an older version saved a temporary AppImage path, the AppImage uses its current bundled copy. If you chose an executable manually and it goes missing, select its replacement in **Settings → Advanced**. A backend that is not installed is simply not offered.

## Data and encryption

Corvus stores each account's chat history in an encrypted `history-<hash>.corvus` file. When upgrading, keep a backup of the original `history.corvus`, account settings and credentials. Corvus keeps the original file if it cannot verify every migrated record. Choose between keychain and passphrase protection under **Settings → History protection**. On Linux, Corvus checks the available system keychain backends (KWallet and libsecret) automatically, so a key saved under a different desktop backend still unlocks the history.

| Platform | Location |
|---|---|
| Linux | `~/.local/share/corvus/corvus/` |
| macOS | `~/Library/Application Support/corvus/corvus/` |
| Windows | `%APPDATA%\corvus` |

Backends keep their own account data in separate directories, usually under `~/.local/share/`. The Flatpak keeps its data below `~/.var/app/io.github.ada_h00k.Corvus/`.

Encryption protects the history against changes, deletion in the middle and reordering. It cannot detect that the newest records at the end of the file were removed, for example by restoring an older backup.

Keep the previous passphrase until every account has reconnected after a protection change. Corvus may request it again after a restart. Migration and protection changes need a filesystem that supports hard links. Changing the app lock timeout, disabling the lock or editing a duress password requires your current lock password when the lock is enabled.

If a backend reports a removal error, Corvus keeps the account and history so you can retry. If the backend is missing, you can explicitly remove only the local Corvus data. A successful account removal deletes its chats and attachments from Corvus. Matrix, IRC, XMPP and Telegram accounts are also logged out locally. A Signal device stays linked until you unlink it on your phone.

## Build from source

You need a C++17 compiler, CMake 3.16+, Qt 6 (Widgets, Network, Multimedia, MultimediaWidgets, Svg), QtKeychain 0.14+ and Rust with Cargo. Qt's `qmake` must be on your `PATH` or set via `QMAKE`.

On Debian/Ubuntu:

```sh
sudo apt update
sudo apt install build-essential cmake ninja-build qt6-base-dev qt6-multimedia-dev qt6-svg-dev qtkeychain-qt6-dev libhunspell-dev cargo rustc

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/corvus
```

The backends are built from their own repositories; For the architecture, see the [multi-messenger design](docs/MULTIMESSENGER.md) and [migration notes](docs/MIGRATION.md).

## License

Corvus is licensed under the [GNU Affero General Public License v3.0](LICENSE). The backends are separate projects with their own licenses.
