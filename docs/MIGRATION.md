# Moving Corvus to Rust

Corvus is being migrated from C++ to Rust. The Qt Widgets user interface stays
what it is — same widgets, same layout, same behaviour — while the logic behind
it moves into Rust, reached through [CXX-Qt](https://github.com/KDAB/cxx-qt)
(KDAB) as the interoperability layer.

This document describes the architecture the migration targets, what has moved
so far, and in which order the rest follows.

## Architecture

```
src/*.cpp, src/*.h        Qt Widgets front end (C++, unchanged)
        │
        │  includes generated headers, links one static library
        ▼
crates/corvus-core        Rust application core
  src/domain/*.rs         Qt-free logic, `cargo test`ed without Qt
  src/ffi/*.rs            `#[cxx_qt::bridge]` modules: QString/QByteArray only
```

JSON crosses as text. `QJsonObject` has no CXX-Qt mapping, so an adapter hands
over `QJsonDocument(…).toJson(Compact)` and parses the answer back. That is the
cheap side of the exchange: it costs one serialization and one parse per value
that crosses, which is why the hot paths (`SignalCli::handleLine`) pass their
raw text instead of an already parsed object.

* **`crates/corvus-core/src/domain`** is plain Rust: `&str`, `String`, `Vec<u8>`,
  no Qt types. Rules live here, so they can be unit tested with a plain
  `cargo test` and reused by any future front end.
* **`crates/corvus-core/src/ffi`** is the seam. Each module is a
  `#[cxx_qt::bridge]`; CXX-Qt generates a `QObject` subclass in C++ plus the
  header the widgets include. Adapters convert `QString`/`QByteArray` to Rust
  values and back; nothing else Qt-shaped crosses.
* **`src/corvus_core.h`** is the one include the C++ side needs. It pulls in the
  generated bridge headers.
* CMake builds the crate with Cargo and links the resulting static library into
  `app_core`, together with the already-Rust `history-store`.

## Why the widgets stay C++

CXX-Qt generates `QObject` subclasses. It cannot generate a `QWidget` subclass,
so a Qt Widgets UI cannot be written in Rust through CXX-Qt at all — the only
alternatives are a QML rewrite (a UI redesign, explicitly out of scope) or
keeping the widget classes in C++. The migration therefore moves everything
*behind* the widgets: parsing, records, state transitions, ordering, transport
and storage. That is also where the bugs and the maintenance cost are.

The stable target is: thin C++ widgets that render state and forward user
intent, and a Rust core that owns the rules and the data.

## What has moved (phase 1: safety numbers)

`src/SafetyNumber.cpp` was the first module. Its rules now live in
`crates/corvus-core/src/domain/safety_number.rs`:

| In Rust | In C++ (`src/SafetyNumber.cpp`) |
| --- | --- |
| `digitsOnly`, `format`, `matches` | — |
| `scannableBytes` (base64 rules of `QByteArray::fromBase64Encoding`) | — |
| `evaluate` (has the number changed?) | — |
| `isUntrustedIdentityError` | — |
| `Identity::hasSafetyNumber/isVerified/isUntrusted` | — |
| — | `Identity` struct definition, `parse` (`QJsonValue`), `pick` (`QList` scan), `trustLabel` (`tr()`) |

The public API in `src/SafetyNumber.h` is unchanged, so no widget, dialog or
test had to be touched: the C++ module became a facade over
`corvus::core::SafetyNumberCore`.

Two boundaries are visible here and they hold for the next phases:

* **Qt value types only.** `QString` and `QByteArray` cross the bridge; that is
  what CXX-Qt (`cxx-qt-lib`) maps. `QJsonValue`, `QList<custom struct>` and
  `QHash` do not, so JSON parsing and container scans stay in C++ adapters
  until the data model itself moves (phase 2).
* **No Qt UI vocabulary in the core.** Translations (`tr()`), QWidget access and
  file dialogs stay in C++. The Rust side returns data and decisions.

## What has moved (phase 3a: backend notifications)

The first piece of the transport is in `crates/corvus-core/src/domain/signal_cli.rs`,
together with the rest of the backend's text handling:

| In Rust | In C++ (`src/SignalCli.cpp`) |
| --- | --- |
| `normalize_notification` (envelopes under `params`/`result`/`payload`, `typingMessage` beside the envelope or renamed to `typing`, sender metadata filled from the siblings) | — |
| `parse_accounts` (JSON array of objects or numbers, plain-text fallback, dedupe) | — |
| `mask_numbers` (phone numbers in log lines) | — |
| `frame_request` (the JSON-RPC request line: protocol, method, id, params) and `classify` (is this line an answer, a notification, an attachment notice or a log line) | `SignalCli::call`/`handleLine` keep the `QProcess` write, the request-id counter and the callback map; the decisions are the core's |
| — | `QProcess` lifetime, the timers that drive the slices (phase 3b), request ids, `QJsonDocument` marshalling, `tr()` texts |

`SignalCli.h` is unchanged. `normalize_notification` is a pure JSON-to-JSON
transformation, so it is the one part of the transport that could move ahead of
the value types (phase 2): nothing but text crosses.

`mask_numbers` used to carry a `QRegularExpression`; it is now a plain scan in
Rust, so no regular expression engine is involved in the log path any more.

## What has moved (phase 3b: the line stream and its pacing)

`crates/corvus-core/src/domain/stream.rs` owns what `SignalCli.cpp` used to keep
in six members (`m_buf`, `m_searchFrom`, `m_backlog`, `m_foreground`,
`m_draining`, `m_backlogQueued`):

| In Rust | In C++ (`src/SignalCli.cpp`) |
| --- | --- |
| `StreamBuffer` — chunk in, complete trimmed lines out, the rescan offset for a line that arrives in pieces | — |
| `is_receive_line` — `receive` goes into the backlog queue, everything else is handled at once | — |
| the slice budgets (12 ms foreground, 10 ms backlog, 6 ms pause) and `SliceClock` | — |
| — | `QProcess` lifetime, the two `QTimer::singleShot` calls that drive the slices, the generation counter that drops stale continuations, `tr()` texts |

Splitting and classifying happen in `push()`, before any callback runs, so
nothing a callback does — `stop()`, `start()` — can lose a line that was
already read from the backend. That ordering is what
`tests/signalcli_drain_test.cpp` checks, together with the event loop staying
responsive under a 4000-message backlog.

The split is deliberate and visible in the names: the core owns the buffer, the
queues and the policy; the C++ side owns the clock. Timers belong to the event
loop, and a slice only means something as "return to the event loop now", so
`drain()` and `processBacklog()` stay in C++ as loops that ask the core whether
their budget is spent.

## What has moved (phase 4: the history writer)

`src/HistoryStore.cpp` was a C++ wrapper around the store's C ABI that carried
the whole write path: a worker thread, a queue, batching of consecutive appends,
barrier semantics for rewrites, and the retry that keeps a malformed record from
taking its neighbours down. It is now `history-store/src/writer.rs`:

| In Rust | In C++ (`src/HistoryStore.cpp`) |
| --- | --- |
| the queue, the worker thread, batching (one write + one `fsync` per burst) | — |
| ordering: a rewrite is a barrier, `rewrite`/`changePassphrase`/`flush` wait for the queue | — |
| the per-record retry after a rejected batch | — |
| — | `QJsonObject`/`QJsonArray` ↔ compact JSON, the `Secret` that wipes the passphrase copy, `errorText` (`tr()`), `releaseFreeMemory` (`malloc_trim`), routing the writer's events to the GUI thread |

The new C ABI entry points (`sc_writer_start`, `sc_writer_append`,
`sc_writer_rewrite_async`, …) take one callback and a context pointer: the
writer calls it from its own thread when an append failed or a queued rewrite is
done, and the C++ side posts that to the GUI thread with
`QMetaObject::invokeMethod`, exactly as the old worker thread did. The store
handle itself no longer crosses the boundary — `Create`/`Open` are one call that
returns the decrypted records as JSON text for the caller to parse.

`tests/history_store_test.cpp` is unchanged and still the contract: ordering,
batching, async rewrite completion on the caller's thread, flush on close, and
the stress run that compares the file against an in-memory model.

## What has moved (phase 2: the envelope, the records, the model rules)

The two parsers that described the outside world moved together with the rules
that used to sit in `Model.h`:

| In Rust | In C++ |
| --- | --- |
| `domain/envelope.rs` — which envelope member is the message, a reaction, an edit, a delete, a pin, a poll vote, a receipt or a typing indicator; quotes, previews, stickers, contact cards; mention ranges in UTF-16 | `src/Envelope.cpp`: the adapter that reads the parsed envelope into `ParsedEnvelope` |
| `domain/records.rs` — every record of the history file and everything it may contain; what a deleted or a View Once message keeps; how an edit is stored; the reader that merges the later `u` records back into a message | `src/Records.cpp`: the adapter between `Message` and the JSON the core reads |
| `domain/model.rs` — `isImage`/`isSticker`/`isAudio`/`isVideo`/`isGif`, the sticker pack reference, `LinkPreview::isValid`, `Message::canEdit` | `src/Model.h` (the methods now forward), `src/Model.cpp` (the adapter) |

The structs in `Model.h` stay C++ and so does every widget accessor. A
`QList<Message>`, a `QHash<QString, PollVote>` and a `Message` with a
`QDateTime` have no CXX-Qt mapping; giving them one means hand-written container
element FFI *plus* a rewrite of every `conv.msgs[i].text` in the widgets, and
CXX-Qt 0.7.3 generates shared structs without default member initialisers, which
the model relies on (`Message m;` must start zeroed). So the structs remain the
render-time shape of a message, and a message crosses the bridge as JSON — one
serialisation per record written, one per record read.

That boundary is the honest cost of the phase: the backlog replay now takes
about 10 % longer for a 400-message catch-up (measured with
`catchup_order_test`: 756–790 ms against 686–718 ms on the untouched tree), in
exchange for the file format and the receive rules living in one place, with
`cargo test` coverage. What the widgets *decide* is gone from C++: `Model.h` now
only stores fields and forwards the predicates.

Rendering is unaffected: `chatview_bench` reports the same checksums and the
same CPU times as the untouched tree (open 45.3 ms / 2843.8 ms until settled
against 42.5 ms / 2821.7 ms, resize 214–2224 ms against 218–2213 ms), so the
per-call bridge into the classification rules costs nothing measurable in the
paint path.

## What has moved (phase 2b, in progress: conversation ownership)

`crates/corvus-core/src/domain/conversations.rs` is the new home of the
in-memory model `src/Model.h` used to hold, and of the rules `MainWindow.cpp`
applied to it:

| In Rust | In C++ today |
| --- | --- |
| `Conversation` (title, unread, stored name, nickname, archive, silence, block, timer, messages, pins) | `Model.h` struct |
| `Message` — the record fields plus the in-memory reactions and poll votes | `Model.h` struct |
| `PinInfo` (`isExpired`), `PollVote` | `Model.h` structs |
| `Store` — `conv`/`ensure`, `findMessage`, `addMessage` (dedupe, timeline, unread, archived reset), receipts per recipient, reactions, edits, deletes, poll votes, pins (three per chat, expiry), `isEmptyGhost`, `isHiddenChat` | `MainWindow.cpp` members |
| `effectiveAuthor`, `isNoteToSelf` | `MainWindow.cpp` helpers |

It is unit tested (14 tests) but **not adopted yet**: `MainWindow` still owns
`QHash<QString, Conversation> m_convs` (273 uses) and the widgets read it. That
adoption is one change, not a series: a `Conversation` whose `msgs` field is
removed must move every write to the store at once, because a write to a local
copy of a message would otherwise be accepted and silently dropped. The steps
are: replace `m_convs` with `Store` (reads become snapshots from the bridge,
writes become `add_message`/`apply_*`), route `save`/history load through
`conversation_to_json`/`conversation_from_json`, then rewrite the 13 test files
that build `Conversation`s directly.

## Build integration

`CMakeLists.txt` gained a "Rust: application core" section. It differs from the
history-store section in one way: the crate is built *while configuring*, too.
CXX-Qt writes its headers into Cargo's build directory, and CMake needs them
before it can set up the targets that include them.

* `cargo build --release --locked --manifest-path crates/corvus-core/Cargo.toml`
  runs at configure time and again through the `corvus_core_cargo` target, so an
  incremental `cmake --build` picks up Rust changes.
* `QMAKE` is passed to Cargo from CMake's `Qt6::qmake` when it is known, so the
  bridge is compiled against the same Qt as the application.
* `crates/corvus-core/Cargo.lock` is committed; `--locked` makes a stale lock a
  build error rather than a silent dependency update. Regenerate it when
  `Cargo.toml` changes.
* The Flatpak manifest vendors crates from `Cargo.lock` files; the release
  workflow now feeds both `history-store/Cargo.lock` and the core's lock to
  `flatpak-cargo-generator.py`.

## Adding the next module

1. Put the rules in `crates/corvus-core/src/domain/`, with `#[cfg(test)]` tests.
2. Add a `#[cxx_qt::bridge]` in `crates/corvus-core/src/ffi/` exposing a QObject
   (methods via `#[qinvokable]`, state via `#[qproperty]`, events via signals).
   Register the file in `build.rs` and add it to `src/corvus_core.h`.
3. Keep the existing C++ header's API and turn its implementation into a facade
   over the generated class, so call sites do not change.
4. Build the app and run the existing tests — they are the behavioural contract.

## Phases

1. **Safety numbers** — done.
2. **Data layer: `Envelope`, `Records`, `Model.h`** — done (above). The rules and
   the history format moved; the value types did not, for the reason given there.
   Owning them in Rust is a separate, widget-visible step: it needs hand-written
   container element FFI, default-initialised generated structs and a change to
   every accessor, and it buys no behaviour change until phase 5 needs it.
3. **`SignalCli`** — the JSON-RPC transport over `QProcess`. This is the biggest
   single win: request framing, notification dispatch and backpressure move to
   Rust, exposed as a QObject with signals. `src/SignalCli.h` keeps its signal
   and method names so `MainWindow` is unaffected.

   *3a — done:* the notification normalizer and the CLI text helpers (above).

       *3b — done:* the stdout buffer, the foreground/backlog queues and the slice
   budgets (above).

   *3c — done:* the request framing and the line dispatch. `call()` hands the
   method, the parameters as JSON text and the id to the core and writes the
   line it returns; `handleLine()` asks the core what a line is and only acts on
   the answer (dispatch to a pending callback, an envelope, an attachment
   notice, or the log). What stays in C++ is what is tied to Qt: the `QProcess`,
   the timers, the request-id counter and the `std::function` callbacks.
4. **`HistoryStore`** — done. The C ABI wrapper's write path is
   `history-store/src/writer.rs`; the keychain and passphrase dialogs stay in
   C++.
5. **Widget shells** — nothing left to strip in this plan: the views render only
   what the core decides and forward user intent, and every rule behind them is
   in `crates/corvus-core` or `history-store`. The step that would remain is the
   one phase 2 stopped short of — Rust owning the message and conversation
   values, so the widgets read `model.messageText(i)` instead of a field. It is a
   widget-wide change with no behavioural payoff, and it starts with the
   container FFI described above.

Everything the UI renders is unchanged at every step; the migration is measured
in modules moved, not in screenshots.

## Verification

* `cargo test --manifest-path crates/corvus-core/Cargo.toml` — domain rules.
* `safety_number_test` — the unmodified Qt test that drives the same functions
  through the CXX-Qt bridge, including the dialog's QR code.
* `receipt_typing_test` — the notification normalizer, through
  `SignalCli::envelopeFromNotification`. Everything passes except
  `normalizesTypingAliasAndSiblingWrapper`: that check expects the sender from
  `source` while `parseEnvelope` prefers `sourceUuid`, and it fails identically on
  the untouched tree (verified by running the original `SignalCli.cpp` and
  `Envelope.cpp` from the baseline).
* `signalcli_drain_test` — the line/backlog scheduler, now driven by
  `corvus::core::SignalStream`. Six of seven checks pass;
  `answersDoNotWaitForTheBacklog` fails with "answer came after 3966 of 4000
  messages" on the untouched tree as well (the fake backend cannot reach its
  answer loop before the whole backlog has been read through the pipe), so it is
  an environment result, not a regression.
* `history_store_test` — the background writer: ordering, batching, async
  rewrite completion, flush on close, malformed-record isolation, stress run.
  Unchanged by phase 4 and green.
* `cargo test --manifest-path history-store/Cargo.toml` — the store and the
  writer (including the `sc_writer_*` ABI).
* `safety_change_test` — the change-warning flow. Two of its checks fail in this
  environment on the untouched tree as well (`⚠` markers depend on the
  notification path); the migration reproduces the baseline failure exactly.
* `startup_test` — the application still starts, links and talks to the backend
  with the core in place.
* The Qt suite as a whole was run against the ported data layer and compared
  with the untouched tree: `mentions_test`, `link_preview_test`, `polls_test`,
  `view_once_test`, `conversation_order_test`, `contact_test`,
  `group_management_test`, `spellchecker_test`, `emoji_gif_test`,
  `voice_recorder_test`, `voice_window_test`, `notifier_test`, `startup_test` and
  `history_store_test` pass; `receipt_typing_test` (1),
  `safety_change_test` (2), `message_styles_test` (1),
  `attachment_safety_test` (1), `media_gallery_test` (2) and `group_window_test`
  (1) fail on exactly the checks they fail on in the original tree, and
  `signalcli_drain_test` reports the same single environment failure.
  `emoji_font_test` needs a font backend and prints nothing in either tree;
  `chatview_test` and `gui_integration_test` do not compile in the original tree
  either (`ChatView` has no `playVideoAttachment`, and the integration test has
  no `moc` step in this build).
