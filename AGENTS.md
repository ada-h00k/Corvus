# AGENTS.md

Instructions for AI coding agents (and a useful checklist for human contributors) working on Corvus.

Corvus is a desktop multi-messenger (Signal, Matrix, IRC, XMPP and Telegram) with an encrypted local history. The Qt Widgets front end is C++; the logic behind it is Rust. Each messenger is a separate backend program (`corvus-cli` for Signal, `corvus-matrix` for Matrix, `corvus-irc` for IRC, `corvus-xmpp` for XMPP, `corvus-gram` for Telegram) that Corvus starts and talks to over JSON-RPC. Read [README.md](README.md) first, then [docs/MIGRATION.md](docs/MIGRATION.md) (the Rust/C++ split) and [docs/MULTIMESSENGER.md](docs/MULTIMESSENGER.md) (the multi-backend design).

## Hard rules

1. **Reuse what exists.** Before writing anything new, search the repository for an existing implementation of the same thing (helpers, parsers, widgets, dialogs, settings keys, FFI bridges, test utilities) and use or extend it. Do not add a second implementation of something that already exists, not even a "slightly different" one. If an existing piece almost fits, generalise it instead of copying it. All backends share the same code paths wherever possible; a feature that works for Signal, Matrix or IRC is built once, not three times.
2. **New code is Rust.** Put new logic in Rust, in `crates/corvus-core/src/domain/` (Qt-free) or `history-store/`. C++ is acceptable only where the Qt GUI requires it: `QWidget` subclasses, painting, layouts, dialogs, `tr()` strings, and thin adapters that forward user intent to the core. The rule of thumb from the migration still holds: thin C++ widgets render state and forward intent, the Rust core owns rules and data. Do not add new business logic, parsing, protocol handling, ordering or storage code to C++.
3. **Code comments are in English.** This covers source comments, doc comments, test descriptions, log messages and developer docs. User-visible strings use `tr()` and are written in English as source text.
4. **Commit messages must not name AI agents.** No `Co-Authored-By` trailers, no "Generated with …", no agent or vendor names in the author, committer or message. The `commit-msg` hook in `.githooks/` rejects such commits. Activate it with `git config core.hooksPath .githooks` and never bypass it with `--no-verify`. Write commit messages in English, in the imperative mood, describing what changed and why.

## Repository layout

| Path | What lives there |
|---|---|
| `src/`, `tests/` | Qt Widgets front end (C++) and the headless Qt tests |
| `crates/corvus-core/src/domain/` | Rust application rules, plain Rust, no Qt types, tested with `cargo test` |
| `crates/corvus-core/src/ffi/` | `#[cxx_qt::bridge]` modules, the only seam between Rust and Qt |
| `src/corvus_core.h` | The one include the C++ side needs for the generated bridge headers |
| `history-store/` | The encrypted history store (Rust, C ABI wrapper in `include/`) |
| `src/Backends.{h,cpp}` | The list of backends, their program paths, enabled state and conversation ownership |
| `packaging/` | Flatpak, AppImage, Arch, Windows and macOS packaging |
| `docs/` | Architecture notes, screenshots, website |

`corvus-cli` and `corvus-matrix` are separate repositories. Do not vendor their code here.

## Adding code to the Rust core

Follow the steps in [docs/MIGRATION.md](docs/MIGRATION.md), "Adding the next module":

1. Put the rules in `crates/corvus-core/src/domain/` with `#[cfg(test)]` tests.
2. Expose them through a `#[cxx_qt::bridge]` in `crates/corvus-core/src/ffi/` and register it in `build.rs` and `src/corvus_core.h`. Only `QString` and `QByteArray` cross the bridge; JSON crosses as text.
3. Keep the existing C++ header API and turn its implementation into a facade over the generated class, so call sites do not change.
4. Build the app and run the existing tests; they are the behavioural contract.

Rust guidelines:

- Keep `domain/` free of Qt types so it stays testable with a plain `cargo test`.
- Keep `cxx`, `cxx-qt`, `cxx-qt-lib` and `cxx-qt-build` on the same minor version.
- Respect the minimum Rust versions in the `Cargo.toml` files (`rust-version`).
- Commit `Cargo.lock`, build with `--locked`, and regenerate the lock file when `Cargo.toml` changes. Add a new dependency only when the standard library or an existing dependency cannot do the job.
- Format with `cargo fmt` and keep `cargo clippy` clean for what you touch.

## Backends and messengers

- Corvus contains no messenger protocol. A backend is a separate program spoken to over JSON-RPC, and only installed, enabled backends may appear in menus, settings and dialogs.
- Widgets ask what a backend can do; they do not hard-code protocol names. Feature gating belongs in capabilities (see `docs/MULTIMESSENGER.md`), not in new version comparisons or `if (matrix)` branches scattered through widgets.
- A chat belongs to exactly one backend, judged by its conversation key (`Backends::kindOfConversation`). Sends, receipts and typing notices go to the owning backend.
- Do not fake a feature a backend lacks. A missing capability means the control is absent. Signal-only concepts (safety numbers, view-once, polls, contact cards) must not show up in Matrix chats, and Matrix device verification is not a safety number.
- Use the existing settings namespace helpers in `Backends` for per-backend settings instead of inventing new keys.

## Build and test

```sh
# Rust unit tests (no Qt needed for the domain modules)
cargo test --locked --manifest-path history-store/Cargo.toml
cargo test --locked --manifest-path crates/corvus-core/Cargo.toml

# Application
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel

# Headless Qt tests
cmake -S . -B build -G Ninja -DCORVUS_TESTS=ON
cmake --build build --parallel
QT_QPA_PLATFORM=offscreen python3 tests/run_ctest.py build
```

Qt's `qmake` must be on `PATH` (or set `QMAKE`) so the Rust bridge builds against the same Qt as the application. `tests/run_ctest.py` keeps a list of tests that already fail on CI runners without audio, portals or fonts; do not add tests to that list to hide a regression. New behaviour needs a test: a `#[cfg(test)]` test in Rust first, and a Qt test only for GUI behaviour. The mock backend `tests/mock-signal-cli.py` stands in for a real backend in GUI tests.

## Working style

- Keep changes focused. Do not reformat or rename unrelated code, and do not mix refactors with behaviour changes.
- Do not change the on-disk format of `history.corvus` or the JSON-RPC protocol without an explicit decision; both are compatibility contracts.
- Treat history, keys, passwords and account data as sensitive: never log them, never put them in test fixtures, and never weaken the app lock, the duress password or the encryption of the history.
- Update `README.md` and the relevant file in `docs/` when user-visible behaviour, install steps or architecture change.
- Packaging changes (Flatpak, AppImage, Windows, macOS, Arch) must keep the pinned backend versions and checksums in `.github/workflows/release.yml` and the Flatpak manifest consistent.
- Corvus is licensed under AGPL-3.0. Do not add code or dependencies whose license is incompatible with it.
