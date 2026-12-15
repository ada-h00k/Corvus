# Corvus

Corvus is a desktop messenger for Signal and Matrix with an encrypted local chat history. One window, one chat list, one history and one app lock for all your accounts. The app is built with Qt and runs on Linux, Windows and macOS.

| Breeze Light | Breeze Dark |
|---|---|
| ![Corvus Qt in light theme](docs/screenshots/Corvus_BreezeLight.png) | ![Corvus Qt in dark theme](docs/screenshots/Corvus_BreezeDark.png) |

## Modular by design

Corvus does not contain any messenger protocol itself. Each messenger is a separate backend program that Corvus starts and talks to over JSON-RPC. You only get what you install and switch on.

| Messenger | Backend | Status | Included in |
|---|---|---|---|
| Signal | [`corvus-cli`](https://github.com/ada-h00k/corvus-cli) | stable | Flatpak, AppImage, Windows setup and portable version |
| Matrix | [`corvus-matrix`](https://github.com/ada-h00k/corvus-matrix) | optional, beta (v0.1) | Flatpak, AppImage |

- **Only installed backends show up.** If a backend program is not installed, its menu entries, settings and account options do not appear at all. Corvus is a fully working Signal-only or Matrix-only client.
- **Backends can be switched on and off.** **Settings → Advanced** has one block per messenger with the program path and a switch. Switching a backend off stops its program at once and hides its chats; nothing is deleted, and the chats come back when you switch it on again.
- **Both can run at the same time.** Every chat belongs to one backend and always sends through it. Note to Self is a Signal feature.
- **Backends are updated independently** of the Corvus window, and a backend can be replaced or shipped on its own.

## Features

### All messengers

- One chat list, one search and one encrypted local history for every account.
- Read and send messages, including group chats, replies and files.
- Desktop notifications, notification sounds and a tray/menu-bar icon.
- Spell checking in the message field (Linux, with Hunspell dictionaries).
- Encrypted local chat history, protected by the system keychain or a passphrase.
- Optional app lock with a password, asked for when Corvus starts, on Shift+Esc, and after an inactivity delay of 10 seconds to 10 minutes (or immediately on minimize, or never); plus an optional duress password that deletes the local history and stored accounts when entered.
- Customisable chat colours and appearance.
- An **Accounts** menu next to **Chat** that lists every switched-on, installed backend with its account, its **Profile …** window (display name and avatar), and entries to add or remove an account and to turn the backend on or off.
- A **Chat** menu with one entry per backend for a new conversation, a new group and joining a group.

### Signal (`corvus-cli`)

- Link Corvus to your Signal account as a new device with `corvus-cli`.
- Send and receive images, video and audio, plus reactions.
- Edit or delete messages, manage archived chats and disappearing messages.
- View a contact's safety number and mark the contact as verified (right-click a chat → *View safety number …*).
- Record and send voice messages (🎤 button next to the ➕ button; requires `corvus-cli` to arrive as a voice note).
- Send and receive Signal View Once photos (select exactly one image and press **1×**; requires `corvus-cli`).
- Share a contact card from the ➕ menu like in the official clients (name, phone number and avatar as a native Signal contact message — the full-width Message button below the card opens, or creates, the chat with that contact; like the official clients the button is only shown when the contact is messageable, i. e. the card carries a phone number or the 16-byte serviceId (`aciBinary`) that `corvus-cli` 1.6.0 sends and reads; requires `corvus-cli` 1.6.0 or newer).
- Create Signal polls and vote in them, like in the official clients (➕ menu → **Poll**, click an option to vote, the author can end the poll early; requires `corvus-cli` 1.4.0 or newer).
- Forward text messages, attachments and stickers to up to five chats at once (right-click a message → **Forward…**).
- Profile with username, display name and avatar.

### Matrix (`corvus-matrix`)

- Signing in with homeserver, user name and password, and encrypted (E2EE) rooms.
- Direct chats and group chats, text, replies, files, avatars, typing notices and read receipts.
- Device verification with seven emojis, and key backup.
- Joining public rooms, rooms by id, alias or invite link, and Spaces.
- Inviting people and managing a room (name, topic, members, leaving).

**Signing in.** Use **Accounts → Matrix → Add account …**. The domain is enough in the homeserver field (`example.org`), and the user name needs no server (`alice`). A full id pasted into the user field (`@alice:example.org`) fills the homeserver in. The recovery key is optional.

**History of encrypted rooms.** It needs the recovery key of the key backup (Element → Settings → Encryption) or a verified device; without either, only new messages show up.

**Verifying this device.** **Accounts → Matrix → Verify this device …** compares seven emojis with another device of the account and verifies this one. A safety number is a Signal concept, so a Matrix chat has no such entry; a Matrix device is verified instead.

**Groups and invites.** A right click on a Matrix group offers **Invite …** (pick people from the contacts or type user ids and plain user names such as `alice`) and **Group settings …**: the name, the topic, the members with their invited state, inviting more people and leaving the room. A normal Matrix chat has the same settings, because Matrix keeps it in a room as well. The homeserver decides what an account may change; the fields stay disabled when it may not.

**Joining rooms.** **Chat → Join group → Matrix …** shows the public rooms of the homeserver in a search field, a field for a room id, an alias or an invite link, and a **Spaces** tab. A space is a room that holds other rooms, not a chat: joining one keeps the dialog open on that tab and lists its rooms, so the next click joins one of them. Spaces the account is in are always listed, so their rooms stay reachable.

## Install

Download the appropriate package from the [latest GitHub release](https://github.com/ada-h00k/Corvus/releases/latest).

Which backends you get depends on the package:

| Package | `corvus-cli` (Signal) | `corvus-matrix` (Matrix) |
|---|---|---|
| Flatpak | included | included |
| AppImage | included | included |
| Windows setup / portable | included | install yourself |
| macOS (Homebrew) | `brew install --cask corvus-cli` | install yourself |
| Linux standalone installer, Arch package | install yourself | install yourself |

To add a backend yourself, put its executable on your `PATH`, or choose it under **Settings → Advanced → Choose …**. Prebuilt `corvus-matrix` releases are on its [releases page](https://github.com/ada-h00k/corvus-matrix/releases/latest).

### Linux (Qt, x86_64)

**Recommended: Flatpak**

[![Get it on FlatPark](https://flatpark.org/badges/get-it-on-flatpark.svg)](https://flatpark.org/apps/io.github.ada_h00k.Corvus)

Add the FlatPark repository and install Corvus:

```sh
flatpak remote-add --if-not-exists --user flatpark https://dl.flatpark.org/flatpark.flatpakrepo
flatpak install --user flatpark io.github.ada_h00k.Corvus
```

The Flatpak includes [`corvus-cli`](https://github.com/ada-h00k/corvus-cli), [`corvus-matrix`](https://github.com/ada-h00k/corvus-matrix) and `qrencode`, so nothing else has to be installed.

The history key (and the GIPHY API key) is stored through the Flatpak Secret portal, so Corvus does not get access to your system keyring or to the passwords of other applications. This needs a portal backend that implements the Secret portal; if your desktop has none, protect the history with a passphrase instead.

**Other installation methods**

**Self-contained AppImage:** download `corvus-linux-x86_64.AppImage` from the [latest GitHub release](https://github.com/ada-h00k/Corvus/releases/latest), then run:

```sh
chmod +x corvus-linux-x86_64.AppImage
./corvus-linux-x86_64.AppImage
```

The AppImage bundles the Qt runtime and plugins, the matching `corvus-cli` and `corvus-matrix` backends, `qrencode`, Hunspell and a baseline set of dictionaries. It also includes the Noto Color Emoji font (with its license) and registers it with Qt, so emoji in chats and the picker do not depend on emoji fonts installed by the host. No separate Qt runtime or backend installation is needed. The AppImage deliberately keeps Qt plugins isolated from the host system: KDE platform-theme and Breeze plugins can be linked against a different Qt/KDE Frameworks ABI and are not loaded into the bundled Qt runtime. KDE's global `QT_QPA_PLATFORMTHEME=kde` setting is mapped to the bundled XDG Desktop Portal plugin to avoid loading an incompatible host plugin. On KDE and other desktops, that portal plugin follows the user's light/dark color scheme when the portal and a matching desktop backend are available. The widget style uses a Qt-compatible fallback until a matching Breeze plugin can be bundled. An explicitly configured `QT_QPA_PLATFORMTHEME` is respected. D-Bus, graphics drivers, the desktop portal itself and the system keyring remain host services.

Desktop integration is optional and per-user (no `sudo` required). Run `./corvus-linux-x86_64.AppImage --install` to add Corvus to the application menu, or `--uninstall` to remove the launcher and icon without deleting the AppImage or application data.

**Standalone installer:** download `corvus-linux-x86_64-installer.tar.gz` from the [latest GitHub release](https://github.com/ada-h00k/Corvus/releases/latest), extract it and run:

```sh
tar -xzf corvus-linux-x86_64-installer.tar.gz
./install.sh
```

The installer is per-user, does not need `sudo`, and adds Corvus to your application menu. Run it again to update; run `./install.sh --uninstall` to remove it.

The prebuilt executable is dynamically linked and does not include Qt libraries. You need a compatible Qt 6 runtime (the release is built with Qt 6.12), QtKeychain 0.14 or newer, Hunspell 1.7 (`libhunspell`) and a desktop keyring such as GNOME Keyring or KWallet. Install the backends you want separately and make sure they are available on your `PATH`:

- **Signal:** download `corvus-cli-linux-x86_64` from the [corvus-cli releases](https://github.com/ada-h00k/corvus-cli/releases/latest), rename it to `corvus-cli` and make it executable (`chmod +x`).
- **Matrix (optional):** download the Linux archive from the [corvus-matrix releases](https://github.com/ada-h00k/corvus-matrix/releases/latest) and put `corvus-matrix` on your `PATH`.

**Arch Linux:** download the `corvus-*.pkg.tar.zst` package from the release and install it with:

```sh
sudo pacman -U ./corvus-*.pkg.tar.zst
```

Then install the backends you want separately, as described above.

### Windows (Qt, x86_64)

1. Download and run `corvus-windows-x64-setup.exe` from the release.
2. Follow the setup wizard. It installs the Qt runtime, `qrencode` (used to show the QR code when linking a device) and [`corvus-cli`](https://github.com/ada-h00k/corvus-cli) with Corvus. There is no Java or separate Signal backend download needed.
3. On first start, Corvus finds `corvus-cli` by itself and offers to link the computer with your phone as a new device.

The installer is for Windows 10 or newer. It does not require administrator rights for a per-user installation. The setup is not code-signed, so Windows SmartScreen may show a warning.

**Portable version:** download `corvus-windows-x64-portable.zip`, extract it, and run `corvus.exe` (`qrencode.exe` and `corvus-cli` are included).

To use Matrix on Windows, install [`corvus-matrix`](https://github.com/ada-h00k/corvus-matrix) yourself and choose it under **Settings → Advanced**.

### macOS (recommended: Homebrew)

First add the Corvus tap and install **corvus-cli**, the Signal backend. The Homebrew cask downloads the latest Apple-silicon binary and makes it available as `corvus-cli` on your `PATH`. You do not need Java or a separate manual download.

```sh
brew tap ada-h00k/corvus
brew install --cask corvus-cli
```

Then install Corvus:

```sh
brew install --cask corvus-qt
```

You can also download `corvus-qt-macos-arm64.zip` from the [latest release](https://github.com/ada-h00k/Corvus/releases/latest). Prebuilt macOS releases are for Apple silicon (arm64).

To use Matrix on macOS, install [`corvus-matrix`](https://github.com/ada-h00k/corvus-matrix) yourself and choose it under **Settings → Advanced**.

The release apps are ad-hoc signed rather than notarised. Depending on your macOS security settings, the first launch may require opening the app from Finder using **right-click → Open**. Only bypass a warning if you trust the source of the app.

## First launch

Corvus starts each backend as a separate program. On a first start it uses the bundled backend where available (AppImage, Flatpak, and Windows for `corvus-cli`), otherwise it looks for `corvus-cli` and `corvus-matrix` on your `PATH`. An executable you chose manually is always kept. A backend that is not installed is simply not offered.

If Corvus cannot find a backend you installed, open **Settings → Advanced → Choose …** in that backend's block and select the executable.

Then add your account from the **Accounts** menu:

- **Signal:** follow Corvus's account-linking prompt to link this computer as a new device with your phone.
- **Matrix:** enter homeserver, user name and password (and optionally the recovery key).

You can add accounts for both messengers; they run side by side.

**Updates of the backends:** **Help → Check for backend update** (also in Settings → Advanced) checks the installed backends by build. They report their version in `--version` (for `corvus-cli` including the commit), and the latest release of each backend ([corvus-cli](https://github.com/ada-h00k/corvus-cli/releases/latest), [corvus-matrix](https://github.com/ada-h00k/corvus-matrix/releases/latest)) is compared with it. The AppImage, Flatpak and Windows setup bring new bundled backends with the next Corvus update.

## Local data and encryption

Corvus stores its chat history in an encrypted `history.corvus` file. By default, the history key is stored in your operating system's keychain; you can switch to passphrase protection in **Settings → History protection**.

- Linux: `~/.local/share/corvus/corvus/`
- macOS: `~/Library/Application Support/corvus/corvus/`
- Windows: `%APPDATA%\corvus`

Each backend keeps its own account data:

- `corvus-cli` (Signal): `~/.local/share/corvus-cli/` (Windows: `%USERPROFILE%\.local\share\corvus-cli`; in the Flatpak `~/.var/app/io.github.ada_h00k.Corvus/data/corvus-cli/`).
- `corvus-matrix` (Matrix): `$XDG_DATA_HOME/corvus-matrix`, or `~/.local/share/corvus-matrix/` if `XDG_DATA_HOME` is not set (in the Flatpak below `~/.var/app/io.github.ada_h00k.Corvus/data/`).

**Removing an account** (Accounts menu) deletes its chats and attachments from Corvus. For Matrix it also logs out and deletes the session and its local data. A Signal device stays linked on your phone until you unlink it there.

## Build from source

The Qt app requires a C++17 compiler, CMake 3.16 or newer, Qt 6 (Widgets, Network, Multimedia, MultimediaWidgets and Svg), QtKeychain 0.14 or newer, and Rust with Cargo. The backends are separate projects and are built from their own repositories.

The application core (`crates/corvus-core`) is written in Rust and reaches the Qt Widgets front end through [CXX-Qt](https://github.com/KDAB/cxx-qt); CMake builds it with Cargo, so Qt's `qmake` has to be available in `PATH` (or named by the `QMAKE` environment variable) for the Rust build to find the same Qt. See [docs/MIGRATION.md](docs/MIGRATION.md). The multi-messenger design is described in [docs/MULTIMESSENGER.md](docs/MULTIMESSENGER.md).

On Debian/Ubuntu, install the build dependencies and compile:

```sh
sudo apt update
sudo apt install build-essential cmake ninja-build qt6-base-dev qt6-multimedia-dev qt6-svg-dev qtkeychain-qt6-dev libhunspell-dev cargo rustc

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/corvus
```

## License

Corvus is licensed under the [GNU Affero General Public License v3.0](LICENSE). The backends [`corvus-cli`](https://github.com/ada-h00k/corvus-cli) and [`corvus-matrix`](https://github.com/ada-h00k/corvus-matrix) are separate projects with their own licenses; see their repositories.
