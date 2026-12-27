//! CXX-Qt bridge for the backend text handling in [`crate::domain::signal_cli`].
//!
//! The generated C++ class is `corvus::core::SignalCliCore`; `src/SignalCli.cpp`
//! owns the single instance and forwards its static helpers to it, so
//! `MainWindow`, the tests and the drain loop keep calling
//! `SignalCli::envelopeFromNotification`, `parseAccounts` and `maskNumbers`
//! exactly as before.
//!
//! A JSON-RPC notification has no Qt mapping across the bridge, so it crosses as
//! JSON text in a `QByteArray`; the Qt side parses the answer back into the
//! `QJsonObject` its callers expect.

#[cxx_qt::bridge(namespace = "corvus::core")]
pub mod qobject {
    unsafe extern "C++" {
        // Tells cxx that Qt's implicitly shared value types may cross the bridge
        // by value (they are relocatable even though they have a destructor).
        include!("cxx-qt-lib/assertion_utils.h");

        include!("cxx-qt-lib/qstring.h");
        #[namespace = ""]
        type QString = cxx_qt_lib::QString;

        include!("cxx-qt-lib/qstringlist.h");
        #[namespace = ""]
        type QStringList = cxx_qt_lib::QStringList;

        include!("cxx-qt-lib/qbytearray.h");
        #[namespace = ""]
        type QByteArray = cxx_qt_lib::QByteArray;
    }

    unsafe extern "RustQt" {
        /// The backend text service object handed to the Qt Widgets front end.
        #[qobject]
        type SignalCliCore = super::SignalCliCoreRust;

        #[qinvokable]
        fn is_appimage_backend(self: &SignalCliCore, path: &QString, program: &QString) -> bool;

        /// Normalizes a `receive` / `receiveTyping` JSON-RPC notification into the
        /// envelope shape the rest of the application parses. An empty object
        /// means the notification carries no envelope.
        #[qinvokable]
        fn normalize_notification(self: &SignalCliCore, notification: &QByteArray) -> QByteArray;

        /// Account numbers out of `corvus-cli listAccounts` (JSON or plain text).
        #[qinvokable]
        fn parse_accounts(self: &SignalCliCore, output: &QString) -> QStringList;

        /// Phone numbers in log text replaced by a masked form.
        #[qinvokable]
        fn mask_numbers(self: &SignalCliCore, text: &QString) -> QString;

        /// One JSON-RPC request line (`params` as JSON text, possibly empty).
        #[qinvokable]
        fn frame_request(self: &SignalCliCore, method: &QString, params: &QByteArray, id: i32) -> QByteArray;

        /// What one line of the backend's stdout is: `log`, `response`,
        /// `envelope`, `attachment` or `other`, with the fields to act on.
        #[qinvokable]
        fn classify_line(self: &SignalCliCore, line: &QByteArray) -> QByteArray;
    }
}

/// Carries no state: every method is a pure function of its arguments.
#[derive(Default)]
pub struct SignalCliCoreRust;

impl qobject::SignalCliCore {
    pub fn is_appimage_backend(&self, path: &qobject::QString, program: &qobject::QString) -> bool {
        crate::domain::signal_cli::is_appimage_backend(&String::from(path), &String::from(program))
    }

    pub fn normalize_notification(&self, notification: &qobject::QByteArray) -> qobject::QByteArray {
        let text = String::from_utf8_lossy(notification.as_slice()).into_owned();
        let normalized = crate::domain::signal_cli::normalize_notification(&text);
        qobject::QByteArray::from(normalized.as_bytes())
    }

    pub fn parse_accounts(&self, output: &qobject::QString) -> qobject::QStringList {
        let text = String::from(output);
        let accounts: Vec<qobject::QString> = crate::domain::signal_cli::parse_accounts(&text)
            .iter()
            .map(|account| qobject::QString::from(account.as_str()))
            .collect();
        qobject::QStringList::from(&cxx_qt_lib::QList::from(accounts))
    }

    pub fn mask_numbers(&self, text: &qobject::QString) -> qobject::QString {
        let text = String::from(text);
        qobject::QString::from(crate::domain::signal_cli::mask_numbers(&text).as_str())
    }

    pub fn frame_request(&self, method: &qobject::QString, params: &qobject::QByteArray, id: i32) -> qobject::QByteArray {
        let method = String::from(method);
        let params = String::from_utf8_lossy(params.as_slice());
        qobject::QByteArray::from(crate::domain::signal_cli::frame_request(&method, &params, id).as_bytes())
    }

    pub fn classify_line(&self, line: &qobject::QByteArray) -> qobject::QByteArray {
        let line = String::from_utf8_lossy(line.as_slice());
        qobject::QByteArray::from(crate::domain::signal_cli::classify(&line).as_bytes())
    }
}
