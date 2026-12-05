# corvus-cli

The Signal backend for Corvus, written in Rust and built on
[presage](https://github.com/whisperfish/presage). It implements the command-line interface
and JSON-RPC API expected by the Qt app in this repository's `src/` directory.

The backend is part of the Corvus repository. The CMake build (see the top-level
[README](../README.md)) builds it together with the app, and Corvus finds the installed
`corvus-cli` on `PATH` (Windows: in `<app>\corvus-cli\`). The backend has its own device link,
so the computer must be linked with the phone again. Existing chat history in Corvus is kept.

## Build

Requirements: Rust 1.85+, `protoc`, clang and cmake (for libsignal's BoringSSL).

Standalone, without the Qt app:

```sh
cargo build --release --locked --manifest-path corvus-cli/Cargo.toml
```

The binary is `corvus-cli/target/release/corvus-cli`. The CMake build puts it in
`build/cargo-cli/release/` and installs it next to `corvus`.

`sudo pacman -S --needed base-devel cargo clang cmake git openssl protobuf pkgconf` and
`sudo apt install build-essential cargo clang cmake libclang-dev libssl-dev libsqlite3-dev pkg-config protobuf-compiler`
cover the native build dependencies on Arch and Debian/Ubuntu. The release packages (AppImage,
Flatpak, Arch package, installer, Windows setup) bring `corvus-cli` with them.

## Development dependencies

The project currently uses Corvus integration branches of
[presage](https://github.com/ada-h00k/presage) and
[libsignal-service-rs](https://github.com/ada-h00k/libsignal-service-rs), both on the
`corvus` branch. They contain functionality not yet available upstream and are pinned
through the dependency configuration.

For local development, clone both repositories next to the Corvus repository. The presage
dependency can be overridden in an uncommitted Cargo config:

```toml
[patch."https://github.com/ada-h00k/presage"]
presage = { path = "../../presage/presage" }
presage-store-sqlite = { path = "../../presage/presage-store-sqlite" }
```

## Behaviour

- Safety numbers use trust on first use. Changed identity keys must be verified before
  messages are sent; group sends omit untrusted members. Decisions are stored in
  `trust.json`.
- Blocking, message requests and username changes are synchronized through the storage
  service. Messages from blocked contacts and groups are ignored.
- Incoming attachments, link-preview images and stickers are downloaded automatically;
  delivery receipts are sent for received messages.
- Sticker packs are synchronized with the phone. Packs can be installed from a
  `signal.art` link, and stickers can be sent with `sticker: "packId:stickerId"`.
- Link previews are generated only when requested by Corvus.
- `listContacts` returns everyone known, like signal-cli: contacts of old syncs, group members and
  people who wrote. Once the storage service has been read, each entry also carries
  `"isContact"`: whether the phone's own contact list has the person (and has not hidden them).
  The field is absent while the storage service is unread. Corvus uses it to offer only those
  contacts that Signal on the phone shows. `listGroups` likewise carries `"isListed"`: whether the
  phone's group list has the group.

Data is stored in `$XDG_DATA_HOME/corvus-cli` (or `$CORVUS_CLI_DIR`), with a directory
per account. Set `CORVUS_CLI_LOG` to configure logging; `-v` and `-vv` increase
verbosity. `CORVUS_SWEEP_DAYS` sets the age in days after which attachment files that
nothing ever asked for are swept at startup (default 30; `0` disables the sweep) — Corvus
sets it to `0`, because it removes attachments itself with `deleteAttachment` when their
messages are gone.

## Tests

```sh
cargo test --locked --manifest-path corvus-cli/Cargo.toml
```

To regenerate the JSON contract fixture:

```sh
CORVUS_UPDATE_CONTRACT=1 cargo test --locked --manifest-path corvus-cli/Cargo.toml
```

The updated `corvus-cli/tests/data/corvus-cli-contract.json` is the fixture the backend's
contract test verifies the parser against.
