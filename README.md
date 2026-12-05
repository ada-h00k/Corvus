# Corvus

Corvus is a desktop client for Signal with an encrypted local chat history. Its Signal backend, `corvus-cli`, is part of this repository (`corvus-cli/`). The app is built with Qt and runs on Linux, Windows and macOS.

| Breeze Light | Breeze Dark |
|---|---|
| ![Corvus Qt in light theme](docs/screenshots/Corvus_BreezeLight.png) | ![Corvus Qt in dark theme](docs/screenshots/Corvus_BreezeDark.png) |

## Features

- Link Corvus to your Signal account with `corvus-cli`.
- Read and send messages, including group chats, replies and reactions.
- Send and receive files, images, video and audio.
- Edit or delete messages, manage archived chats and disappearing messages.
- Desktop notifications, notification sounds and a tray/menu-bar icon.
- Spell checking in the message field (Linux, with Hunspell dictionaries).
- Encrypted local chat history, protected by the system keychain or a passphrase.
- View a contact's safety number and mark the contact as verified (Qt version; right-click a chat → *View safety number …*).
- Record and send voice messages (Qt version; 🎤 button next to the ➕ button; requires `corvus-cli` to arrive as a voice note).
- Send and receive Signal View Once photos (Qt version; select exactly one image and press **1×**; requires `corvus-cli`).
- Share a contact card from the ➕ menu like in the official clients (Qt version; name, phone number and avatar as a native Signal contact message — the full-width Message button below the card opens, or creates, the chat with that contact; like the official clients the button is only shown when the contact is messageable, i. e. the card carries a phone number or the 16-byte serviceId (`aciBinary`) that `corvus-cli` 1.6.0 sends and reads; requires `corvus-cli` 1.6.0 or newer).
- Create Signal polls and vote in them, like in the official clients (Qt version; ➕ menu → **Poll**, click an option to vote, the author can end the poll early; requires `corvus-cli` 1.4.0 or newer).
- Forward text messages, attachments and stickers to up to five chats at once (Qt version; right-click a message → **Forward…**).
- Customisable chat colours and appearance.

Corvus is a graphical client; the connection to Signal is handled by `corvus-cli`, the Signal backend in this repository. It is a single native executable written in Rust (built on [presage](https://github.com/whisperfish/presage)) and does not need Java. One build produces both programs. The AppImage, Flatpak, Arch package, installer and Windows setup include the backend, so there is nothing else to install there.

`corvus-cli` uses JSON-RPC to communicate with Corvus and keeps its own device link and account data. Link the computer with your phone as a new device when setting it up; Corvus keeps its local chat history.

## Install

Download the appropriate package from the [latest GitHub release](https://github.com/ada-h00k/Corvus/releases/latest).

### Linux (Qt, x86_64)

**Recommended: Flatpak**

[![Get it on FlatPark](https://flatpark.org/badges/get-it-on-flatpark.svg)](https://flatpark.org/apps/io.github.ada_h00k.Corvus)

Add the FlatPark repository and install Corvus:

```sh
flatpak remote-add --if-not-exists --user flatpark https://dl.flatpark.org/flatpark.flatpakrepo
flatpak install --user flatpark io.github.ada_h00k.Corvus
```

The Flatpak includes `corvus-cli`, the backend in this repository, and `qrencode`, so nothing else has to be installed.

The history key (and the GIPHY API key) is stored through the Flatpak Secret portal, so Corvus does not get access to your system keyring or to the passwords of other applications. This needs a portal backend that implements the Secret portal; if your desktop has none, protect the history with a passphrase instead.

**Other installation methods**

**Self-contained AppImage:** download `corvus-linux-x86_64.AppImage` from the [latest GitHub release](https://github.com/ada-h00k/Corvus/releases/latest), then run:

```sh
chmod +x corvus-linux-x86_64.AppImage
./corvus-linux-x86_64.AppImage
```

The AppImage bundles the Qt runtime and plugins, the matching `corvus-cli` Signal backend, `qrencode`, Hunspell and a baseline set of dictionaries. It also includes the Noto Color Emoji font (with its license) and registers it with Qt, so emoji in chats and the picker do not depend on emoji fonts installed by the host. No separate Qt runtime or backend installation is needed. The AppImage deliberately keeps Qt plugins isolated from the host system: KDE platform-theme and Breeze plugins can be linked against a different Qt/KDE Frameworks ABI and are not loaded into the bundled Qt runtime. KDE's global `QT_QPA_PLATFORMTHEME=kde` setting is mapped to the bundled XDG Desktop Portal plugin to avoid loading an incompatible host plugin. On KDE and other desktops, that portal plugin follows the user's light/dark color scheme when the portal and a matching desktop backend are available. The widget style uses a Qt-compatible fallback until a matching Breeze plugin can be bundled. An explicitly configured `QT_QPA_PLATFORMTHEME` is respected. D-Bus, graphics drivers, the desktop portal itself and the system keyring remain host services.

Desktop integration is optional and per-user (no `sudo` required). Run `./corvus-linux-x86_64.AppImage --install` to add Corvus to the application menu, or `--uninstall` to remove the launcher and icon without deleting the AppImage or application data.

The standalone installer is also available from the [latest GitHub release](https://github.com/ada-h00k/Corvus/releases/latest). Download `corvus-linux-x86_64-installer.tar.gz`, extract it and run:

```sh
tar -xzf corvus-linux-x86_64-installer.tar.gz
./install.sh
```

The installer is per-user, does not need `sudo`, and adds Corvus to your application menu. It installs the Signal backend together with the app and links both into `~/.local/bin`. Run it again to update; run `./install.sh --uninstall` to remove it.

The prebuilt executable is dynamically linked and does not include Qt libraries. You need a compatible Qt 6 runtime (the release is built with Qt 6.12), QtKeychain 0.14 or newer, Hunspell 1.7 (`libhunspell`) and a desktop keyring such as GNOME Keyring or KWallet. It needs `corvus-cli` on your `PATH`, which the installer tarball brings along; otherwise build it from this repository (see [Build from source](#build-from-source)).

**Arch Linux:** download the `corvus-*.pkg.tar.zst` package from the release and install it with:

```sh
sudo pacman -U ./corvus-*.pkg.tar.zst
```

The package includes `corvus-cli` and replaces a separately installed `corvus-cli` package.

### Windows (Qt, x86_64)

1. Download and run `corvus-windows-x64-setup.exe` from the release.
2. Follow the setup wizard. It installs the Qt runtime, `qrencode` (used to show the QR code when linking a device) and `corvus-cli`, the backend built from this repository, with Corvus. There is no Java or separate backend download needed.
3. On first start, Corvus finds `corvus-cli` by itself and offers to link the computer with your phone as a new device.

The installer is for Windows 10 or newer. It does not require administrator rights for a per-user installation. The setup is not code-signed, so Windows SmartScreen may show a warning.

**Portable version:** download `corvus-windows-x64-portable.zip`, extract it, and run `corvus.exe` (`qrencode.exe` and `corvus-cli` are included).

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

The release apps are ad-hoc signed rather than notarised. Depending on your macOS security settings, the first launch may require opening the app from Finder using **right-click → Open**. Only bypass a warning if you trust the source of the app.

## First launch

Corvus starts `corvus-cli`, the backend built from this repository, as a separate program. On a first start it uses the bundled `corvus-cli` where available (AppImage, Flatpak, Arch package, installer and Windows setup), otherwise it looks for `corvus-cli` on your `PATH`. An executable you chose manually is always kept. If Corvus cannot find `corvus-cli`, open **Settings → Advanced → Choose …** and select the executable. Follow Corvus's account-linking prompt if you have not linked this installation to Signal yet.

On macOS, install the `corvus-cli` backend with `brew install --cask corvus-cli` as shown above. Elsewhere the packages above include it; a plain source or binary installation needs it on `PATH` too.

**Updates of the backend:** the AppImage, Flatpak, Arch package and Windows setup bring a new `corvus-cli` with the next Corvus update. For a backend you installed yourself, **Help → Check for backend update** (also in Settings → Advanced) compares the build that `corvus-cli --version` reports with the latest [corvus-cli release](https://github.com/ada-h00k/corvus-cli/releases/latest).

## Local data and encryption

Corvus stores its chat history in an encrypted `history.corvus` file. By default, the history key is stored in your operating system's keychain; you can switch to passphrase protection in **Settings → History protection**.

- Linux: `~/.local/share/corvus/corvus/`
- macOS: `~/Library/Application Support/corvus/corvus/`
- Windows: `%APPDATA%\corvus`

`corvus-cli` keeps its own account data in `~/.local/share/corvus-cli/` (Windows: `%USERPROFILE%\.local\share\corvus-cli`; in the Flatpak below `~/.var/app/io.github.ada_h00k.Corvus/data/corvus-cli/`).

## Build from source

The project requires a C++17 compiler, CMake 3.16 or newer, Qt 6 (Widgets, Network, Multimedia, MultimediaWidgets and Svg), QtKeychain 0.14 or newer, Rust with Cargo, and — for the `corvus-cli` backend — `protoc`, clang and the OpenSSL and SQLite development files. One CMake build produces the app and the backend.

On Debian/Ubuntu, install the build dependencies and compile:

```sh
sudo apt update
sudo apt install build-essential cmake ninja-build qt6-base-dev qt6-multimedia-dev qt6-svg-dev qtkeychain-qt6-dev libhunspell-dev cargo rustc clang libclang-dev libssl-dev libsqlite3-dev protobuf-compiler

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/corvus
```

The backend is built as `build/cargo-cli/release/corvus-cli`; add its directory to your `PATH` or run `cmake --install build` (with a `CMAKE_INSTALL_PREFIX`), which installs both programs. A GUI-only build without the backend is possible with `-DCORVUS_BUILD_CLI=OFF` (the default on macOS, where the backend comes from Homebrew).

## License

Corvus is licensed under the [GNU Affero General Public License v3.0](LICENSE). The `corvus-cli` backend in this repository is part of the project and licensed under the same terms ([corvus-cli/LICENSE](corvus-cli/LICENSE)).
