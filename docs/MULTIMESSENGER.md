# Corvus as a multi-messenger — plan

Corvus today is a Signal client. This plan turns it into a client for several
messengers at the same time, with one window, one search, one encrypted
history and one app lock.

The plan is written against the code as it is now, so every step names the
file it touches. Read [MIGRATION.md](MIGRATION.md) first: the split between Qt
Widgets in `src/` and the Rust core in `crates/corvus-core` is what makes this
change affordable.

## 1. Goal

| Goal | Meaning |
| --- | --- |
| Several messengers | Signal stays; Matrix is the second one. Telegram is optional later. |
| Several accounts | Two Signal accounts, or Signal and Matrix, side by side. |
| One inbox | One conversation list with a per-account filter and per-account badges. |
| One history | The same encrypted store and the same passphrase for all accounts. |
| Honest UI | A feature is shown only if the connected backend can do it. |
| No protocol code in the widgets | Widgets ask for capabilities, not for `if (protocol == "signal")`. |

## 2. Where the code stands today

These are the places that are hard-wired to one backend and one account.

| Fact | Where |
| --- | --- |
| One backend instance for the whole app | `src/MainWindow.h:437` — `SignalCli m_cli;` |
| One account for the whole app | `src/MainWindow.h:508` — `QString m_account;` |
| The account comes from one flat setting | `src/MainWindow.cpp:2005` — `QSettings "account"` |
| The backend is a process, spoken to over JSON-RPC | `src/SignalCli.cpp:293` — `corvus-cli -a <account> jsonRpc` |
| Conversation keys are bare phone numbers, UUIDs or `g:<id>` | `src/MainWindow.cpp:3334` (`resolveKey`), `:3345` (`conv`) |
| The history is one file | `src/MainWindow.cpp:2833` — `AppDataLocation/history.corvus` |
| History records are keyed by the conversation key | `crates/corvus-core/src/domain/records.rs:405` — `"c"` |
| Feature gating is a backend version compare | `src/MainWindow.cpp:6953` (`supportsPolls`), `:6961` (`supportsContacts`) |
| Per-account state lives in ~40 `MainWindow` members | aliases, contacts, profile names, typing, pending sends, receipts, catch-up, import |
| `MainWindow.cpp` is 9198 lines, 211 methods, ~98 backend calls | — |

Two things already work in our favour:

* The backend is already a **separate process** with a JSON-RPC line protocol.
  A new messenger does not have to be linked into the GUI.
* The **rules are already in Rust** (`crates/corvus-core/src/domain`), including
  the envelope parsing, the conversation store and the record format. The
  neutral layer already exists; it is just called "signal".

The licence is AGPL-3.0. Linking Apache-2.0 (Matrix SDK) or MPL-2.0 code is
fine; running backends as separate processes keeps the question out of the
build either way.

## 3. The six decisions

### D1 — A backend stays a separate process

Each messenger is its own program that speaks the Corvus backend protocol:
`corvus-cli` for Signal today, `corvus-matrix` later.

*Why:* the same reason `corvus-cli` exists today. The GUI binary does not grow
a Rust async runtime, a TLS stack and a C++ SDK per messenger. A backend can be
updated, replaced or shipped separately. `tests/mock-signal-cli.py` already
proves that a backend is cheap to fake, which is what makes the GUI testable.

*Rejected:* linking `matrix-sdk` or TDLib into `corvus-core`. TDLib alone is a
large C++ library with its own runtime; the Qt build would inherit it, and
every network stall would sit in the GUI process.

*Cost:* one process and one IPC hop per account. The framing, buffering and
backlog handling already exist (`SignalStream`, `domain/stream.rs`).

### D2 — The protocol gets a name, a version and a capability list

Today the GUI guesses what a backend can do from its version string
(`supportsPolls()`). Replace that with an explicit handshake. The backend
answers a `describe` call with its identity and the list of features it
implements:

```json
{
  "protocol": "corvus-backend",
  "version": 1,
  "id": "signal",
  "name": "Signal",
  "accounts": ["+4915112345678"],
  "capabilities": [
    "text", "attachments", "groups", "reactions", "edits", "deletes",
    "receipts", "typing", "polls", "pins", "avatars", "mentions",
    "link_previews", "stickers", "view_once", "disappearing",
    "safety_numbers", "contact_cards", "history_import", "voice_notes"
  ]
}
```

Rules:

* A capability that is missing is simply off. Unknown capabilities are ignored,
  so an older GUI keeps working with a newer backend.
* The GUI never compares versions for features again.
* The exact method set behind each capability is part of the protocol document,
  so a backend cannot claim `polls` without the three poll calls.

*Why:* this is the one change that keeps protocol knowledge out of the widgets.
It also replaces a fragile pattern that is already in the tree.

### D3 — Identities and conversation keys get a namespace

Every conversation key becomes `<backend>:<id>`:

| Backend | Direct chat | Group |
| --- | --- | --- |
| signal | `signal:+4915112345678` | `signal:g:<groupId>` |
| matrix | `matrix:@alice:example.org` | `matrix:!room:example.org` |
| telegram | `telegram:user:123456` | `telegram:chat:-100123456` |

The prefix is the only new syntax. It is also what makes an attachment id, an
avatar id and a search hit unambiguous — today `getAttachment` ids and avatar
ids are backend-local and would collide across accounts.

Migration of an existing history: a record key that does not start with a known
backend prefix gets `signal:` in front. The rewrite runs once when the store is
opened, through the existing atomic rewrite path
(`history-store/src/store.rs:496`, temp file + rename), so an interrupted run
leaves the old file untouched.

The rewrite does not change the record format, so an older Corvus build would
open the new file and simply not find its chats. Raise the store's header
version byte (it carries one today) so an older build refuses the file with a
clear error instead of showing an empty history.

### D4 — One encrypted history per account

Today one file holds one account. With several accounts, chats from different
accounts must not mix, and a removed account must take its history with it.

Use one store file per account:

```
history-signal-3f9a1c.corvus
history-matrix-77b0e4.corvus
```

The suffix is a short hash of the backend id and the account id, so the file
name never contains a phone number or an address, and the existing on-disk
format does not change at all.

*Why not an `"ac"` field in every record:* that changes the format, every read
path needs a filter, and removing an account becomes a compaction. A file per
account reuses the store exactly as it is, and "remove account" is "delete the
file".

*Cost:* the app lock and the duress password must cover every file. The
keychain holds one secret; each file keeps its own salt, as it already does.
A passphrase change rewrites each file once — measure it; if it becomes slow,
wrapping one key per store instead of re-encrypting is the fallback.

### D5 — The neutral event model moves into the Rust core

`src/Envelope.cpp` and `crates/corvus-core/src/domain/envelope.rs` already
define a mostly neutral vocabulary: `Message`, `Reaction`, `Edit`, `Delete`,
`Pin`, `PollVote`, `Receipt`, `Typing`. What is Signal-specific is the wire
shape around it.

Split the module:

```
crates/corvus-core/src/domain/
  event.rs              neutral event types and their JSON form
  backends/mod.rs       registry: backend id -> parser
  backends/signal.rs    today's parsing, unchanged in behaviour
  backends/matrix.rs    (phase 4)
```

The C++ side keeps `ParsedEnvelope` as the adapter struct it is, with the
Signal-only fields marked optional. Widgets keep reading the same struct.

*Why:* the events cross the FFI boundary as JSON today. A neutral model makes
that boundary protocol-free, so a new backend is a new `backends/*.rs` file and
a new backend binary — not a change in 200 places in `MainWindow`.

### D6 — The widget layer gets an account session object

Before a second protocol arrives, `MainWindow` must stop owning per-account
state. Extract the ~40 members that belong to one account into one object:

```cpp
struct AccountSession {
    QString backendId;        // "signal"
    QString accountId;        // "+4915112345678"
    BackendClient client;     // was SignalCli m_cli
    Conversations convs;      // was m_convs
    QHash<QString, QString> aliases, contacts, profileNames, hiddenContacts;
    QHash<QString, qint64> typingUntil;
    QHash<QString, PendingSend> pendingSends;
    QList<StagedEnvelope> staged;
    HistoryStore history;
    ProtocolCapabilities caps;
    QString selfKey;
};
```

`MainWindow` keeps `QHash<QString, AccountSession*> m_sessions;` and one
"current account" pointer. Every helper that reads `m_account` today takes a
session instead.

*Why:* this is the step that makes multiple accounts possible at all. It is
mechanical, it does not change behaviour, and it is the perfect place to run
the existing test suite (`gui_integration_test` and friends already drive a
real `MainWindow` against the mock backend).

*Rule for the refactor:* do it in slices of one state group at a time, each
slice a commit that keeps the tests green. Do not rewrite `MainWindow`.

## 4. Backend protocol v1

The protocol is today's behaviour, written down and versioned. That means
`corvus-cli` needs no change beyond answering `describe`.

### 4.1 One-shot commands

```
<backend> --version                       -> "corvus-cli 1.9.0 (abc1234) ..."
<backend> describe                        -> the JSON in D2
<backend> -o json listAccounts            -> account ids
<backend> -a <account> jsonRpc            -> long-running JSON-RPC on stdin/stdout
<backend> -a <account> listAccounts ...   -> the one-shot commands of today
```

The GUI runs `describe` before `jsonRpc` and stores the answer next to the
account. A backend without `describe` is rejected with a clear message that
names the required protocol version.

### 4.2 JSON-RPC methods, grouped by capability

The list is what the widgets call today, grouped so that a capability and its
methods are one unit.

| Capability | Methods |
| --- | --- |
| text | `send` |
| attachments | `getAttachment`, `downloadAttachment`, `deleteAttachment`, `RetrieveFiles` |
| groups | `listGroups`, `updateGroup`, `joinGroup` |
| reactions | `sendReaction` |
| edits / deletes | `send` (edit), `remoteDelete` |
| receipts / typing | `sendReceipt`, `syncReadMessages`, `sendTyping` |
| polls | `sendPollCreate`, `sendPollVote`, `sendPollTerminate` |
| pins | `sendPinMessage`, `sendUnpinMessage` |
| avatars | `getAvatar` |
| contact_cards | `sendContact` |
| stickers | `getSticker` |
| safety_numbers | `listIdentities` |
| history_import | `listHistoryImport`, `fetchHistoryImport`, `clearHistoryImport` |
| (profile) | `updateProfile`, `updateContact`, `updateAccount` |

### 4.3 Notifications

`receive` and `receiveTyping` stay as they are; the envelope is parsed by the
backend's own parser in the core (`backends/<id>.rs`). `attachmentDownloaded`
and `backlogChanged` stay.

### 4.4 Errors and versioning

Every method answers with `{ok:false, error:{code, message}}`. Codes that the
UI must understand: `not_supported`, `not_linked`, `network`, `rate_limited`,
`bad_request`, `internal`. Unknown codes are shown as text.

The protocol version only goes up for a breaking change. Adding a capability
or a method is not a breaking change.

## 5. Data model changes

### 5.1 Conversation key grammar

Accepted grammar after the change:

```
key        := backend ":" id
backend    := "signal" | "matrix" | "telegram" | ...
id         := anything the backend uses, ":" allowed (only the first ":" splits)
```

Code that needs the parts uses two helpers (`backendOf`, `idOf`) instead of
string surgery. Every place that builds `"g:" + id` moves to the backend's own
key builder.

### 5.2 `Message` and `Conversation`

No field is removed. Add:

* `Conversation::backend` — from the key, cached for display.
* `Conversation::accountId` — needed for the sidebar filter.
* `Message::backend` — only where a renderer needs it (attachment ids, sticker
  naming, mention syntax).

Signal-only fields stay (`viewOnce`, `safetyNumbers`, `poll`, `contact*`,
`expiresInSeconds`). They are rendered only when the capability is on; the
store keeps them, because an account can be re-linked to a backend that has
the feature later.

### 5.3 Settings

Today: `account`, `backend-path`, `appearance/*`, `notifications/*` in
`QSettings`.

After:

```
accounts/enabled                 = ["signal:+4915112345678", "matrix:@me:example.org"]
accounts/signal:+4915112345678/backend-path = /usr/bin/corvus-cli
accounts/signal:+4915112345678/last-connected = <ms>
ui/lastAccount                   = "signal:+4915112345678"
```

A key containing `:` is legal in `QSettings`. Migration: the old flat `account`
key and the old backend path become the first entry of `accounts/enabled`.

### 5.4 App lock, duress, backup

* Lock/duress: iterate over `accounts/enabled` and delete every history file,
  every backend's account data and the settings of those accounts. Today
  `resetForFreshStart()` handles one account; it becomes a loop.
* Backup/export: one archive with all store files plus a manifest. The
  passphrase stays one.

## 6. User interface

Small, targeted changes. No redesign.

| Area | Change |
| --- | --- |
| Sidebar | A row of account chips above the list: **All**, then one per account, with unread count. Default is **All**. |
| Conversation rows | A small coloured dot in the avatar corner, one colour per backend. The name stays the name. |
| Chat header | Backend badge next to the title; the header actions keep their place. |
| Composer | Buttons appear only for open capabilities: 🎤 voice, **1×** view-once, Poll, Contact card. An unsupported action is absent, not greyed out and not explained in a tooltip. |
| Settings | New page **Accounts**: list, add, remove, backend path, per-account notification sound and mute. The existing **Profile** page becomes per account. |
| Tray and notifications | Title shows the account name when more than one is connected. Aggregate unread on the tray icon; per-account unread in the account chips. |
| Safety numbers | The dialog stays for Signal. Matrix gets its own **Device verification** dialog — do not rename one to the other, the trust models differ. |
| Search | One search over all accounts, results grouped by account. Cross-account jump stays inside the window. |
| Forward | Forward inside one account keeps working as now. Forward to another account downloads first and re-uploads (a `forward_cross_backend` path with progress, because the file has to travel twice). |

## 7. Feature matrix

What each candidate backend can actually deliver. This table is the reason the
capability list exists.

| Feature | Signal | Matrix | Telegram |
| --- | --- | --- | --- |
| text, attachments, groups | yes | yes | yes |
| replies, reactions, edits | yes | yes | yes |
| delete for everyone | yes | redaction, own events always (others need power level) | yes |
| read receipts, typing | yes | yes | yes |
| polls | yes | yes (`m.poll.*`, with the older MSC prefix still in the wild) | yes |
| pins | yes | room pinned events | yes |
| avatars, mentions | yes | yes | yes |
| link previews | server-side | client-side; render locally instead of fetching | yes |
| stickers | Signal packs | image packs, unstable proposal — off in v1 | yes |
| view once | yes | no | yes |
| disappearing messages | yes | no standard per-message timer | yes |
| safety number | yes | no — cross-signing and device verification instead | no |
| contact cards | yes | no standard event | yes |
| archive | yes | no archive semantics; a tag only | yes |
| history import from phone | yes | no | no |

**Do not fake a feature to fill a gap.** A missing capability means the control
is absent and the data model keeps no placeholder that the user could mistake
for support.

### Backend order

1. **Signal** — exists, becomes the reference implementation of protocol v1.
2. **Matrix** — the proof that the abstraction works. Reason: open protocol, an
   official Rust SDK (Apache-2.0), E2EE, no phone number, groups and edits and
   receipts map well onto the existing UI.
3. **Telegram** — only after Matrix ships. TDLib is a large library and needs
   its own process with its own database.
4. **Not planned:** WhatsApp (no official library; account bans are a real risk
   for users), Discord/Slack (workspace tools, different model), IRC (no
   encryption, no groups worth the name).

### Decision: Matrix first (as an optional separate program)

The order below was written before the first Matrix decision was taken. The
project now starts with Matrix, so the phases are read like this:

* **Matrix is an optional program, `corvus-matrix`** — a second backend next to
  `corvus-cli`, installed only by users who want Matrix. Corvus stays a working
  Signal client without it.
* **Both backends can run at once.** Settings → Advanced has a block per
  backend (`corvus-cli`, `corvus-matrix`) with a switch and the program path; the
  **Accounts** menu next to **Chat** lists the installed backends with their
  account, and both can be added from that menu (Signal links a device with the
  phone, Matrix signs in with homeserver, user and password). Each backend has
  its own process, its own account and its own client (`m_cli`,
  `m_matrixCli`). A chat says which backend owns it through its key, so a send,
  a receipt or a typing notice goes to the backend of that chat and never to the
  other one. Note to Self exists for Signal only. The **Chat** menu groups the
  backend-specific commands: **New conversation**, **New group** and **Join
  group** each have a Signal entry (phone number, group link) and a Matrix entry
  (user id, room name and invites, or the join dialog). A backend that is turned
  off keeps no entries in that menu. The Matrix join dialog lists the public
  rooms of the homeserver (`listPublicRooms`, with a search field and **More …**
  for the next page), takes a room id, an alias or an invite link, and has a
  **Spaces** tab. A space (`m.space`) holds rooms instead of messages, so it is
  no chat: `listGroups` and the message stream leave it out, `listSpaces` names
  the spaces of the account, and `spaceChildren` lists the rooms a space points
  at. Joining a space (`joinRoom` answers `isSpace`) keeps the dialog open on
  that tab with the rooms of the space; a click joins one of them. A room the
  account is not in gets its name from the homeserver's room summary when the
  server allows it. Matrix verifies a new device with the seven
  emojis from **Accounts → Matrix → Verify this device …**; the backend drives the
  flow and reports each step as a `verification` notification. A right click on a
  Matrix group offers **Invite …** (people from the contacts to check, and a field
  for user ids or plain user names, `invite`) and **Group settings …**: the room
  name and topic (`updateRoom`), the members and invited people with their names
  (`roomInfo`) and leaving the room (`leaveRoom`). A normal Matrix chat opens the
  same dialog, because a direct chat is a room as well; the backend finds the
  room from the peer's user id and creates none. A safety number is a Signal
  thing, so a Matrix chat has no **View safety number** entry. A group chat
  takes its title from the room name the backend sends with every group message
  (`groupName`), so a chat that only a message created is never called "Group".
* **A switched off backend owns no visible chat.** Unchecking its switch stops
  its program at once, and its chats leave the list: a chat key says which
  backend it belongs to (`@name:server` and `g:!room:server` are Matrix, a phone
  number or uuid is Signal, see `Backends::kindOfConversation`). Nothing is
  deleted, so the chats come back when the backend is switched on again. Only
  **Remove account** deletes them; the entry exists for both backends. Matrix
  runs `logout`, which deletes the session and its local data. A Signal device
  stays linked on the phone, so removing it only deletes the account from
  Corvus (account key, chats, attachments) and remembers the number in
  `backend/signal/removedAccounts`, so `corvus-cli` does not bring it back on
  the next start. **Add account** clears that list again.
* **The profile belongs to the account, not to the settings.** Accounts →
  Signal/Matrix → **Profile …** opens its own window (`ProfileDialog` with a
  `ProfilePage`). Signal shows username, display name and avatar
  (`updateAccount`, `updateProfile`); Matrix shows the account id, display name
  and avatar (`getProfile`, `updateProfile` of `corvus-matrix`, which sets the
  name with `set_display_name` and uploads the avatar with `upload_avatar`).
* **The protocol handshake is written but not read yet.** `corvus-matrix`
  answers `describe`; Corvus 1.9 still decides features from the version line and
  reports no Signal-compatible version for Matrix, so every Signal-only control
  is off. Phase 0 replaces that with the capability list.
* **Two things from Phase 1 stay a prerequisite for running both at once:** the
  per-account history file and the key namespace. Until then both backends
  write into one history file. Nothing is lost (Signal keys are `+…`/`g:…`,
  Matrix keys are `@…`/`!…`), but a switch shows both histories.

`corvus-matrix` v0.1 implements: login, E2EE rooms, direct and group chats, text,
replies, files, avatars, read receipts, typing, key backup and device
verification (seven emojis, started from Corvus, and accepting an incoming
request is still open). Reactions, edits, deletes, polls, pins and stickers
follow.

## 8. Phases

Each phase ends with something that runs and something that proves it. The
order is chosen so that the riskiest structural work happens while there is
still only one protocol, which keeps the diff small.

### Phase 0 — Protocol document and capability handshake (3–5 days)

* Write `docs/BACKEND_PROTOCOL.md` and a JSON schema for `describe`.
* Add `describe` to `corvus-cli`; it returns the capability list it really has.
* `BackendClient` requests `describe` before `jsonRpc` and stores the answer.
* Replace `supportsPolls()` / `supportsContacts()` with capability lookups.
* Move the mock backend to protocol v1 and let it take its capabilities from a
  file, so tests can switch a capability off.

**Proof:** `tests/backend_protocol_test` validates `describe` against the
schema; a GUI test with `polls` switched off shows no Poll action.

### Phase 1 — Namespacing and per-account state, Signal only (1.5–2 weeks)

* Key grammar and `backendOf`/`idOf` helpers.
* Store migration to prefixed keys, versioned, atomic, with a test that opens
  an old fixture file.
* Settings migration.
* Extract `AccountSession` in slices (`m_account` first, then contacts, then
  typing/receipts, then staged envelopes and catch-up, then pending sends).
* Per-account history file for the single account we have.

**Proof:** the full existing test suite passes; a fixture history from 1.9.0
opens, all keys prefixed, messages in place; one account file on disk.

### Phase 2 — Several accounts, still Signal only (1 week)

* `Accounts` settings page: add, remove, set backend path.
* Account chips in the sidebar, filter and unread.
* One `jsonRpc` process per enabled account; start order is sequential, with
  the last-used account first.
* Per-account notifications and the aggregate tray count.

**Proof:** two Signal accounts in one window; unread, mute and archive stay
inside their account; removing one account deletes only its file.

### Phase 3 — Neutral event model in the core (1 week)

* `domain/event.rs`, `domain/backends/{mod,signal}.rs`; move the parsing out of
  `Envelope.cpp`, keep the behaviour identical.
* Registry so a new backend is a data entry plus a parser.
* C++ `ParsedEnvelope` becomes a thin adapter.

**Proof:** Rust unit tests for every existing envelope fixture; GUI tests
unchanged and green.

### Phase 4 — Matrix backend (4–6 weeks)

**Started.** `corvus-matrix` v0.1 exists in [`corvus-matrix/`](../../corvus-matrix):
login with a password, E2EE rooms, direct and group chats, text, replies, files,
avatars, read receipts, typing, and the `describe` handshake. Still open from
this phase: reactions, edits, redactions, polls and pins, an answer to an
incoming verification request, and a conformance test against a real homeserver.

* New `corvus-matrix` process on `matrix-sdk` (Apache-2.0): login with
  password or SSO, device verification, sync loop, rooms and direct chats.
* v1 scope: text, attachments, groups, replies, reactions, edits, redactions,
  receipts, typing, avatars, mentions, pins. Polls after v1.
* E2EE on by default; store the SDK database under the app data directory,
  unlocked by the same secret that unlocks the history — same environment
  variable pattern as `corvus-cli`.
* Key builder `matrix:…`, attachment cache keyed `<backend>:<id>`.

**Proof:** a two-account session (Signal + Matrix) in one window; a matrix
conformance test against a local homeserver (Synapse in CI) and against the
mock backend for the UI.

### Phase 5 — Capability-aware UI (1 week)

* Header badge, composer gating, attach menu, safety-number versus
  device-verification dialog.
* Matrix-only gap: link previews are rendered from the text, not fetched.

**Proof:** a screenshot set per backend; no Signal-only control visible in a
Matrix chat.

### Phase 6 — Cross-account features (1–2 weeks)

* Unified search, results grouped by account.
* Forward across accounts with download and re-upload, with progress and a
  cancel that leaves no half-sent message.
* Notification centre: one list, account name in the title.

**Proof:** forward from a Signal chat to a Matrix room and back; search finds
a hit in each account.

### Phase 7 — Packaging and distribution (1 week)

* Bundle `corvus-matrix` next to `corvus-cli`: AppImage, Flatpak, Windows
  installer, macOS helper app (the helper exists for `corvus-cli`;
  `src/SignalCliHelper.cpp`); Arch `PKGBUILD` optdepends.
* Flatpak: network is already allowed; add the new binary to the manifest.
* Version pinning: the GUI ships a table of known backend protocol versions and
  says what to do when a backend is older than protocol v1.
* Licences: `corvus-matrix` (Apache-2.0) is a separate program; the README
  names each backend and its licence.

**Proof:** clean install of each package, two accounts, no manual step.

### Phase 8 — Documentation and user path (continuous, 2–3 days)

* README: "Corvus is a desktop client for Signal, Matrix and …".
* A short migration note: existing users keep their history, nothing to do.
* Website: one sentence per backend, and the install line for the optional
  backend.

## 9. Risks

| Risk | Why it bites | Mitigation |
| --- | --- | --- |
| `MainWindow` is too big to refactor safely | 9198 lines; every second change touches it | Phase 1 in slices, each with green tests; no big-bang rewrite |
| History migration corrupts a history | users lose chats | atomic rewrite, version field, fixture test, keep the old file until the new one opened |
| Protocol drift between GUI and backends | old GUI, new backend or the reverse | `describe` + version, capability flags, contract test in CI |
| Feature creep: per-protocol branches in widgets | `if (backend == "matrix")` everywhere, unmaintainable | only capability flags; a widget that needs a protocol name is a bug |
| Trust models get conflated | a "verified" Matrix device is not a Signal safety number | separate dialogs, separate words, separate settings |
| Matrix E2EE setup is fragile | device verification, key backup, lost sessions | v1 ships without key backup; a clear warning instead of silent message loss |
| Several processes cost memory | each backend and each account | lazy start: an account connects when it is first used; measure with 3 accounts |
| App lock/duress misses an account | privacy promise broken | one code path loops over `accounts/enabled`, tested with two accounts |
| A backend SDK changes shape | matrix-sdk is fast-moving | pin the crate version, own the adapter, conformance test |

## 10. Effort

Rough, one developer, in person-weeks:

| Phase | Estimate |
| --- | --- |
| 0 protocol and capabilities | 0.5–1 |
| 1 namespacing and account session | 1.5–2 |
| 2 several accounts | 1 |
| 3 neutral events | 1 |
| 4 Matrix backend | 4–6 |
| 5 capability-aware UI | 1 |
| 6 cross-account features | 1–2 |
| 7 packaging | 1 |
| 8 documentation | 0.5 |
| **First usable multi-messenger** (0–5) | **~9–12 weeks** |
| **Complete with cross-account and packaging** | **~12–15 weeks** |

The estimate assumes Signal keeps working throughout and that Phase 1 finds no
structural surprise in `MainWindow`. Phase 1 is the only place where that could
go wrong; it is deliberately first and deliberately sliced.

## 11. Out of scope

* A QML rewrite, a mobile client, or a web client.
* Message bridging between messengers (Matrix bridges do that better).
* Calls, stories, live location.
* WhatsApp, Slack, Discord, IRC (see §7).
* Changing the encryption of the history store. The format stays; only the
  file count grows.

## 12. Decisions needed before Phase 0 starts

1. **Which second backend?** The plan assumes Matrix. Telegram is heavier;
   WhatsApp is not recommended.
2. **Product name and identity.** "Corvus, a Signal client" becomes "Corvus".
   The website, screenshots and store listings follow.
3. **One history per account** (§D4) or an account field in every record. The
   plan recommends the first.
4. **Do existing users get Matrix pre-installed** (bigger download, one more
   process to keep updated) or an on-demand install in Settings?
5. **Cross-account forwarding** — in scope for the first release, or later?

Answer 1 and 4 and Phase 0 can start.
