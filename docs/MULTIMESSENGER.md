# Corvus as a multi-messenger

Corvus runs several messenger accounts side by side in one window: one account
or many accounts per backend (Signal through `corvus-cli`, Matrix through
`corvus-matrix`, IRC through `corvus-irc`, XMPP through `corvus-xmpp`, Telegram
through `corvus-gram`), one chat list, one app lock, and one encrypted
history file per account.

This document describes how the implementation works today.

## 1. Accounts

An account is one backend account controlled through a stable opaque key:

```
<backend>:<16 hex characters>
```

Examples: `signal:f32c9fa119d5e612`, `matrix:...`, `irc:...`, `xmpp:...`,
`telegram:...`.

* The key is derived by the Rust core (`crates/corvus-core/src/domain/accounts.rs`)
  from backend id and account id (phone number or Matrix user id).
* File names use only the hash part, never the phone number or user id:
  `history-<key-hash>.corvus`.
* `src/Accounts.{h,cpp}` is the Qt adapter. It stores the account registry in
  QSettings under `accounts/registry`. On first start it migrates the old single
  account settings (`account`, `backend/signal/account`,
  `backend/matrix/account`) into the registry and removes those flat keys.
* Each registry entry stores `key`, `backend`, `accountId` and `enabled`.
  Turning an account off is separate from removing it.

Accounts are discovered when a backend has no registry entry yet: the GUI asks
the backend for its account list and imports every account of that backend.
`Add account …` links another Signal, Matrix, IRC, XMPP or Telegram account
through the existing backend commands (`corvus-cli link`, `corvus-matrix login`,
`corvus-irc login`, `corvus-xmpp login`, `corvus-gram login`)
and adds the new entry to the registry.

## 2. Processes and sessions

Each enabled account gets its own backend process:

```
corvus-cli -a <signal account> jsonRpc
corvus-matrix -a <matrix account> jsonRpc
corvus-irc -a <irc account> jsonRpc
corvus-xmpp -a <xmpp account> jsonRpc
corvus-gram -a <telegram account> jsonRpc
```

`MainWindow::AccountSession` owns one `SignalCli` client and one `HistoryStore`
per account. All enabled accounts connect at startup; disabling one account
stops only its process and leaves the other accounts connected. A missing
backend binary is shown as unavailable; the account stays visible and can be
removed.

Connection states are limited to observable facts:
`Connected`, `Connecting`, `Disconnected`, `Error`, `Off`, and `Backend
missing`. Corvus does not invent presence states.

## 3. Conversation keys and records

Conversation keys are qualified with the account key:

```
<account-key>|<local chat key>
```

`local chat key` is the backend value: a phone number or UUID for Signal,
a Matrix user id, `tg:<user id>` or `g:tg:<chat id>` for Telegram, or
`g:<group id>` / `!room:...` for groups.

* On disk the history record format does not change. Records of one account
  file store local chat keys; `Accounts::qualifyRecord` and
  `Accounts::localizeRecord` add/remove the account qualifier when moving
  between the Rust core and the store.
* In memory the conversation store holds qualified keys, so two accounts can
  have the same contact number or group id without collisions.
* Existing `history.corvus` is split once at startup into one
  `history-<hash>.corvus` per account. The old file is kept until migration
  succeeds.
* `HistoryStore` and the Rust record format stay unchanged.

## 4. User interface

* **Accounts menu** (`Accounts` in the menu bar): one submenu per installed
  backend (`accountsMenu-signal`, `accountsMenu-matrix`), containing the
  backend toggle (`useBackend-…`), the profile action (`profile-signal`,
  `profile-matrix`), one submenu per account (`account-<key>`) with enabled
  toggle, profile, connect and remove actions, plus `Add account …`.
* **Accounts overview** (`Accounts → Accounts overview …`): a Pidgin-like
  table (`AccountsDialog`) with columns Active, Protocol, Account and Status.
  Accounts can be enabled/disabled, added and removed there. On a first start
  with no account yet, Corvus shows a general no-account message and opens the
  overview so the user can pick any protocol.
* **Chat list filter**: a dropdown (`accountFilter`) with `All accounts` plus
  one entry per configured account. The list, Note to Self rows, archived
  folder and open requests respect the selected account.
* **Note to Self**: one pinned row per enabled account.
* **History import and profile dialogs** operate on the account that owns the
  chat or menu action.
* **View profile**: right-click a direct chat (Signal, Matrix, Telegram, XMPP) or
  a member in the member list opens a read-only card with what Corvus already
  knows (name, address, avatar), then asks the backend's `getContactProfile` for
  the fresh fields. IRC has no profile card; its member list keeps WHOIS.
* **Forwarding stays inside one protocol**: the forward dialog only lists chats
  of the same backend as the source message, and the send path skips any other
  destination. Formatting, mentions and attachment rules of one backend are not
  translated to another.

Widgets use account keys and backend capabilities instead of hard-coded protocol
names wherever possible. The remaining protocol names are confined to menu
grouping and backend-specific login/verification dialogs.

## 5. Removing an account

Removing an account:

1. asks for confirmation;
2. stops that account's backend process;
3. calls `corvus-cli removeAccount -a <account>`, `corvus-matrix logout -a <account>`,
   `corvus-irc logout -a <account>`, `corvus-xmpp logout -a <account>` or
   `corvus-gram logout -a <account>`;
4. removes only that account's chats, attachments, history file and registry
   entry;
5. remembers Signal accounts removed locally in
   `backend/<id>/removedAccounts`, so a backend that still lists them does not
   add them back automatically.

Other accounts keep running.

## 6. Security properties

* App lock, duress password, keychain handling and history encryption are
  unchanged.
* All account history files use the same unlock secret and encryption format.
* The duress wipe removes every `history-*.corvus` file, stops all account
  processes and deletes the private data directories of every backend.
* Phone numbers are masked in diagnostics and accounts overview rows.

## 7. Tests

* Rust core: `cargo test --locked --manifest-path crates/corvus-core/Cargo.toml`
  covers account keys, composite chat keys, record qualification and registry
  rules.
* `tests/multiaccount_test.cpp`: two Signal accounts at once, account menu and
  overview, account filter, separate history files, restart persistence,
  enabling/disabling one account, and migration of the old single-account
  setting.
* Existing GUI tests run against `history-*.corvus` paths.
