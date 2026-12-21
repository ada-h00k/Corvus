#pragma once

#include <QString>

// Settings → Privacy → App lock.
//
// The lock protects the running app, not the encrypted history file. Both passwords are
// stored as salted PBKDF2 hashes in QSettings; the plain passwords never touch the disk.
// The duress password is optional: entering it instead of the normal password on the lock
// screen deletes the chat history and the stored backend accounts (see MainWindow).
struct AppLockSettings {
    // Lock as soon as the window is minimized or hidden to the tray.
    static constexpr int OnMinimize = -1;
    // No automatic lock. The password is still asked for when Corvus starts, and Shift+Esc
    // still locks while the window is in front.
    static constexpr int Never = 0;
    static constexpr int DefaultTimeoutSeconds = 60;
    static constexpr int MinPasswordLength = 8;

    bool enabled = false;
    int timeoutSeconds = DefaultTimeoutSeconds; // Never, OnMinimize, or seconds after minimizing / hiding
    QString passwordSalt;  // hex
    QString passwordHash;  // PBKDF2-HMAC-SHA256 (current format) or legacy hex
    QString duressSalt;    // hex
    QString duressHash;    // PBKDF2-HMAC-SHA256 (current format) or legacy hex

    bool hasPassword() const { return !passwordSalt.isEmpty() && !passwordHash.isEmpty(); }
    bool hasDuressPassword() const { return !duressSalt.isEmpty() && !duressHash.isEmpty(); }

    void setPassword(const QString &password);
    void clearPassword();
    void setDuressPassword(const QString &password); // empty removes it
    void clearDuressPassword();

    bool checkPassword(const QString &password) const;
    bool checkDuressPassword(const QString &password) const;

    static AppLockSettings load();
    void save() const;

    bool operator==(const AppLockSettings &o) const;
    bool operator!=(const AppLockSettings &o) const { return !(*this == o); }
};
