#pragma once

#include <QList>
#include <QString>

// The messenger programs Corvus can run.
//
// Corvus does not link a messenger library. It starts one program per messenger
// and talks to it over JSON-RPC, so a second messenger is a second program, not
// a second client inside the window.
namespace Backends {

enum class Kind { Signal, Matrix, Irc, Xmpp, Telegram };

struct Info {
    Kind kind;
    QString id;      // "signal" – also the settings namespace
    QString name;    // "Signal" – what the user sees
    QString program; // "corvus-cli"
    QString path;    // the program that would run, empty when it is not installed
};

// Every backend, in the order the menu shows them.
QList<Kind> all();

// The backend with this id (`signal`, `matrix`, `irc`, `xmpp`, `telegram`). Returns false when the
// id is unknown, so callers can fall back to a default instead of guessing.
bool fromId(const QString &id, Kind *kind);

QString id(Kind kind);
QString name(Kind kind);
QString program(Kind kind);

// Temporary AppImage paths refer to the current bundle's copy of that backend.
// The Flatpak (including FlatPark's /app/extra layout) can also recover a stale
// selection from the backend program packaged next to the app.
// A missing custom selection elsewhere stays unavailable until replaced.
// Only auto-detect a program when the user has not selected one.
QString resolve(Kind kind);
QString storedPath(Kind kind);
void setPath(Kind kind, const QString &path);

// A backend the user switched off in the settings is not used, even if its
// program is installed.
bool enabled(Kind kind);
void setEnabled(Kind kind, bool on);

// The backend Corvus is connected to right now.
Kind active();
void setActive(Kind kind);

// Where the last account of this backend is remembered.
QString accountKey(Kind kind);

// Accounts the user removed from Corvus. The backend program still knows some of
// them (a Signal device stays linked until the phone unlinks it), so they must not
// come back on their own.
QString removedAccountsKey(Kind kind);

// Which backend a chat belongs to, judged by its key: a Matrix chat is keyed by
// the peer's user id (`@alice:example.org`) or by `g:` and a room id
// (`g:!room:example.org`). An IRC chat is keyed by `irc:` and a nick or by `g:`
// and a channel (`g:#corvus`). An XMPP chat is keyed by `xmpp:` and a bare JID or
// by `g:` and a room JID (`g:room@conference.example.org`). A Telegram chat is
// keyed by `tg:` and a user id (`tg:12345`) or by `g:tg:` and a dialog id
// (`g:tg:-100123`). A Signal chat is keyed by a phone number or a uuid. They
// never look alike, so the history can hold all of them at once.
Kind kindOfConversation(const QString &key);

// Reads "corvus-cli 1.9.0 (abc1234) compatible with signal-cli 0.14.9",
// "corvus-matrix 0.1.0", "corvus-irc 0.1.0", "corvus-xmpp 0.1.0" and
// "corvus-gram 0.1.0" and says
// which backend reported it.
bool kindOfVersionLine(const QString &line, Kind *kind);

} // namespace Backends
