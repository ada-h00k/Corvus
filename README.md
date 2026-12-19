# Corvus

**A modular desktop multi-messenger for Linux, Windows and macOS.**

Corvus brings your accounts together in one window, with one chat list, one search and one encrypted local history. It currently supports **Signal**, **Matrix**, **IRC**, **XMPP** (with OMEMO 2) and **Telegram**. More protocols will follow.

| Breeze Light | Breeze Dark |
|---|---|
| ![Corvus in light theme](docs/screenshots/Corvus_BreezeLight.png) | ![Corvus in dark theme](docs/screenshots/Corvus_BreezeDark.png) |

## Contents

- [Modular by design](#modular-by-design)
- [Features](#features)
- [Installation](#installation)
- [Getting started](#getting-started)
- [Using Matrix](#using-matrix)
- [Using IRC](#using-irc)
- [Using XMPP](#using-xmpp)
- [Using Telegram](#using-telegram)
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
| XMPP | [`corvus-xmpp`](https://github.com/ada-h00k/corvus-xmpp) | Preview (OMEMO 2) |
| Telegram | [`corvus-gram`](https://github.com/ada-h00k/corvus-gram) | Preview (cloud chats) |
| More protocols | | Planned |

- **Use only what you need.** A backend that isn't installed doesn't show up anywhere. Corvus works fine as a Signal-only, Matrix-only, IRC-only, XMPP-only or Telegram-only client.
- **Switch backends on and off** under **Settings → Advanced**. Switching one off stops it and hides its chats without deleting anything.
- **Run them side by side.** Every chat belongs to one backend and always sends through it.
- **Update them independently** of the Corvus app.

## Features

### All messengers

- Direct and group chats with replies and files
- Desktop notifications, sounds and a tray/menu-bar icon
- Encrypted local history, protected by the system keychain or a passphrase
- Optional app lock (on startup, with Shift+Esc or after inactivity), plus an optional duress password that deletes the local history and stored accounts
- Customizable chat colors and appearance
- Spell checking on Linux (Hunspell)

### Signal

- Link Corvus to your account as a new device
- Images, video, audio, voice messages and View Once photos
- Reactions, editing, deleting and disappearing messages
- Polls, contact cards and forwarding to up to five chats
- Safety number verification, message archive, Note to Self and profile settings

### Matrix

- Password sign-in and end-to-end encrypted rooms
- Avatars, typing notices and read receipts
- Emoji device verification and key backup
- Public rooms, invite links and Spaces
- Invitations and room management

### IRC

- Connect to an IRC server with one nickname per account
- Join channels from the channel list or with slash commands
- Direct chats with other users
- Member list with context actions

### XMPP

- One account per bare Jabber ID, with server discovery or a fixed server
- One-to-one chats and MUC rooms
- OMEMO 2 encryption and OMEMO 0.3 interoperability for direct chats and rooms through `omemo-rs`
- Attachments through HTTP File Upload (XEP-0363) and stateless file sharing (XEP-0447/0448), encrypted with OMEMO or sent plaintext only after explicit confirmation
- Plaintext only after explicit confirmation; a per-account setting can turn unencrypted sending off completely

### Telegram

- Sign in with a QR code or a phone number, including the two-factor password
- Direct chats, groups and channels, and contacts
- Photos and files as attachments
- Profile name and avatar
- Telegram cloud chats are **not end-to-end encrypted**; Secret Chats are not supported

## Installation

Download packages from the [latest release](https://github.com/ada-h00k/Corvus/releases/latest). Which backends are included depends on the package:

| Package | Signal (`corvus-cli`) | Matrix (`corvus-matrix`) | IRC (`corvus-irc`) | XMPP (`corvus-xmpp`) | Telegram (`corvus-gram`) |
|---|---|---|---|---|---|
| Flatpak, AppImage | Included | Included | Included | Included | Install separately |
| Windows setup | Included | Included | Included | Included | Install separately |
| macOS DMG / Homebrew cask `corvus` (recommended) | Included | Included | Included | Included | Install separately |
| macOS Homebrew cask `corvus-qt` (zip) | Install separately | Install separately | Install separately | Install separately | Install separately |
| Linux installer, Arch package | Install separately | Install separately | Install separately | Install separately | Install separately |

To add a backend yourself, download it from its releases page ([Signal](https://github.com/ada-h00k/corvus-cli/releases/latest), [Matrix](https://github.com/ada-h00k/corvus-matrix/releases/latest), [IRC](https://github.com/ada-h00k/corvus-irc/releases/latest), [XMPP](https://github.com/ada-h00k/corvus-xmpp/releases/latest), [Telegram](https://github.com/ada-h00k/corvus-gram)). Put the executable on your `PATH` or select it under **Settings → Advanced → Choose …**.

The Telegram backend is built from the [`corvus-gram`](https://github.com/ada-h00k/corvus-gram) sources (see its README for build and login details). It is not bundled in the packages yet; put `corvus-gram` on your `PATH` or select it under **Settings → Advanced → Choose …**.

### Linux (x86_64)

#### Flatpak (recommended)

[![Get it on FlatPark](https://flatpark.org/badges/get-it-on-flatpark.svg)](https://flatpark.org/apps/io.github.ada_h00k.Corvus)

```sh
flatpak remote-add --if-not-exists --user flatpark https://dl.flatpark.org/flatpark.flatpakrepo
flatpak install --user flatpark io.github.ada_h00k.Corvus
```

All four backends (`corvus-cli`, `corvus-matrix`, `corvus-irc` and `corvus-xmpp`) and `qrencode` are included. The history key is stored through the Secret portal. If your desktop doesn't support it, use a passphrase instead.

#### AppImage

Download `corvus-linux-x86_64.AppImage`, then run:

```sh
chmod +x corvus-linux-x86_64.AppImage
./corvus-linux-x86_64.AppImage
```

Qt and all four backends are bundled. Add `--install` to create an application menu entry, or `--uninstall` to remove it.

### Windows 11 or newer (x86_64)

- **Setup:** run `corvus-windows-x64-setup.exe`.

The setup includes [`corvus-cli`](https://github.com/ada-h00k/corvus-cli) for Signal, [`corvus-matrix`](https://github.com/ada-h00k/corvus-matrix) for Matrix, [`corvus-irc`](https://github.com/ada-h00k/corvus-irc) for IRC and [`corvus-xmpp`](https://github.com/ada-h00k/corvus-xmpp) for XMPP, so all four backends work without separate downloads. The setup isn't code-signed, so SmartScreen may show a warning.

### macOS (Apple silicon)

#### Homebrew (recommended)

```sh
brew tap ada-h00k/corvus
brew install --cask corvus
```

The Cask installs the app from `corvus-macos-arm64.dmg` into **Applications**. The app includes [`corvus-cli`](https://github.com/ada-h00k/corvus-cli) for Signal, [`corvus-matrix`](https://github.com/ada-h00k/corvus-matrix) for Matrix, [`corvus-irc`](https://github.com/ada-h00k/corvus-irc) for IRC, [`corvus-xmpp`](https://github.com/ada-h00k/corvus-xmpp) for XMPP and `qrencode`, so nothing else is needed.

#### DMG

Download `corvus-macos-arm64.dmg`, open it and drag **Corvus** to **Applications**. The app includes all four backends and `qrencode`, like the Homebrew Cask.

#### Optional: separate app and backends

To manage the app and backends separately, install the `corvus-qt` Cask instead:

```sh
brew tap ada-h00k/corvus
brew install --cask corvus-qt
brew install --cask corvus-cli
brew install --cask corvus-matrix
brew install qrencode
```

The `corvus-qt` Cask installs the plain app from the ZIP without bundled backends or `qrencode`. You can also download [`corvus-cli`](https://github.com/ada-h00k/corvus-cli/releases/latest), [`corvus-matrix`](https://github.com/ada-h00k/corvus-matrix/releases/latest), [`corvus-irc`](https://github.com/ada-h00k/corvus-irc/releases/latest) and [`corvus-xmpp`](https://github.com/ada-h00k/corvus-xmpp/releases/latest) from their releases pages and put them on your `PATH`.

The app is ad-hoc signed, not notarized, so the first launch may require **right-click → Open**. Only do this if you trust the source.

## Getting started

1. Start Corvus. It finds bundled backends and those on your `PATH`.
2. Open the **Accounts** menu.
3. Add your account:
   - **Signal:** follow the prompt to link this computer with your phone.
   - **Matrix:** enter homeserver, user name and password, and optionally your recovery key.
   - **IRC:** enter server, port, nickname and optional SASL or server password, plus channels to join.
   - **XMPP:** enter the bare Jabber ID, the password and optionally a fixed server (`host:port`).
   - **Telegram:** enter your API ID and API hash from [my.telegram.org](https://my.telegram.org), then scan the QR code or sign in with your phone number.

Check for backend updates under **Help → Check for backend update**. Bundled backends are updated along with Corvus.

## Using Matrix

- **Sign in:** **Accounts → Matrix → Add account …**. A domain (`example.org`) and user name (`alice`) are enough.
- **Read older encrypted messages:** you need the key backup's recovery key or a verified device. Otherwise only new messages appear.
- **Verify this device:** **Accounts → Matrix → Verify this device …** compares seven emojis with another of your devices.
- **Join rooms and Spaces:** **Chat → Join group → Matrix → account**.
- **Manage a room:** right-click it for **Invite …** or **Group settings …**. Your permissions are set by the homeserver.

## Using IRC

- **Sign in:** **Accounts → IRC → Add account …**. Enter the server, port, nickname and any optional passwords. Channels can be joined right away or later.
- **Join channels:** **Chat → Join group → IRC → account** shows the channel list, or type `/join #channel` in the message field.
- **Direct chats:** **Chat → New conversation → IRC → account** starts a private chat with a nickname.
- **Member list:** use the **Members** button in the chat header. Right-click a member for context actions.

## Using XMPP

- **Sign in:** **Accounts → XMPP → Add account …**. Enter the bare Jabber ID and password; the server field is optional and skips SRV discovery.
- **Join rooms:** **Chat → Join group → XMPP → account** shows the public rooms of the server's group chat service and joins the selected room or a room JID entered by hand.
- **New group:** **Chat → New group → XMPP → account** creates a new MUC room with a name and optional topic.
- **Direct chats:** **Chat → New conversation → XMPP → account** starts a chat with a bare JID.
- **Profile avatar:** **Accounts → XMPP → account → Profile …** lets you choose or remove your avatar. Corvus sends it as a small PNG; the avatar is published with XEP-0084 (and mirrored to the vCard by servers with `mod_avatar`).
- **Unencrypted sending:** when OMEMO is not available, Corvus asks before sending plaintext. Turn on **Never send unencrypted** in the account menu to refuse plaintext without asking.

## Using Telegram

- **Sign in:** **Accounts → Telegram → Add account …**. Enter the API ID and API hash from [my.telegram.org](https://my.telegram.org) if Corvus asks for them, then scan the QR code with the Telegram app or switch to the phone tab and enter your number, login code and, if enabled, your two-factor password. The API credentials can also be set through the runtime environment variables `CORVUS_GRAM_API_ID` and `CORVUS_GRAM_API_HASH` (the older `CORVUS_TELEGRAM_*` names still work), or kept in the backend data directory.
- **First connection:** Corvus imports the full Telegram chat history once and shows a progress screen while it runs. Later connections use the local history.
- **Direct chats:** Telegram contacts are in the chat list even when they have no chat history yet. Search also finds them, and **Chat → New conversation → Telegram → account** accepts a username, phone number or `tg:<user id>`.
- **Groups and channels:** **Chat → New group → Telegram → account** creates a group with a name and optional members. **Chat → Join group → Telegram → account** joins through an invite link or a public username. **Leave group** removes the chat from your list.
- **Attachments:** send photos and files from the attachment button up to 100 MB per file. Incoming attachments are downloaded when you open them.
- **Profile:** **Accounts → Telegram → account → Profile …** changes your display name and avatar.
- **Encryption:** Telegram cloud chats and groups are not end-to-end encrypted. Secret Chats are not supported.

Corvus starts each backend as a separate program. On a first start it uses the bundled backend where available (AppImage, Flatpak, Windows setup, and the macOS DMG or `corvus` Cask), otherwise it looks for `corvus-cli`, `corvus-matrix`, `corvus-irc`, `corvus-xmpp` and `corvus-gram` on your `PATH`. An executable you chose manually is always kept. A backend that is not installed is simply not offered.

## Data and encryption

Corvus stores its chat history in an encrypted `history.corvus` file. Choose between keychain and passphrase protection under **Settings → History protection**.

| Platform | Location |
|---|---|
| Linux | `~/.local/share/corvus/corvus/` |
| macOS | `~/Library/Application Support/corvus/corvus/` |
| Windows | `%APPDATA%\corvus` |

Backends keep their own account data in separate `corvus-cli`, `corvus-matrix`, `corvus-irc`, `corvus-xmpp` and `corvus-gram` directories, usually under `~/.local/share/`. The Flatpak keeps its data below `~/.var/app/io.github.ada_h00k.Corvus/`.

Removing an account deletes its chats and attachments from Corvus. Matrix, IRC, XMPP and Telegram accounts are also logged out locally. A Signal device stays linked until you unlink it on your phone.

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

The backends are built from their own repositories; [`corvus-gram`](https://github.com/ada-h00k/corvus-gram) has its own README with the Telegram build and login details. For the architecture, see the [multi-messenger design](docs/MULTIMESSENGER.md) and [migration notes](docs/MIGRATION.md).

## License

Corvus is licensed under the [GNU Affero General Public License v3.0](LICENSE). The backends are separate projects with their own licenses.
