//! CXX-Qt bridge for the safety-number rules in [`crate::domain::safety_number`].
//!
//! The generated C++ class is `corvus::core::SafetyNumberCore`; `src/SafetyNumber.cpp`
//! owns the single instance and forwards the module's free functions to it, so
//! the rest of the Qt Widgets front end keeps calling `SafetyNumber::digitsOnly`
//! and friends exactly as before.

#[cxx_qt::bridge(namespace = "corvus::core")]
pub mod qobject {
    unsafe extern "C++" {
        // Tells cxx that Qt's implicitly shared value types may cross the bridge
        // by value (they are relocatable even though they have a destructor).
        include!("cxx-qt-lib/assertion_utils.h");

        include!("cxx-qt-lib/qstring.h");
        #[namespace = ""]
        type QString = cxx_qt_lib::QString;

        include!("cxx-qt-lib/qbytearray.h");
        #[namespace = ""]
        type QByteArray = cxx_qt_lib::QByteArray;
    }

    unsafe extern "RustQt" {
        /// The safety-number service object handed to the Qt Widgets front end.
        #[qobject]
        type SafetyNumberCore = super::SafetyNumberCoreRust;

        /// Keeps the digits only ("12345 67890 …" -> "1234567890…").
        #[qinvokable]
        fn digits_only(self: &SafetyNumberCore, text: &QString) -> QString;

        /// 60 digits -> 12 groups of five, four groups per line.
        #[qinvokable]
        fn format_safety_number(self: &SafetyNumberCore, safety_number: &QString) -> QString;

        /// Both texts hold the same 60 digits, ignoring separators.
        #[qinvokable]
        fn safety_numbers_match(self: &SafetyNumberCore, a: &QString, b: &QString) -> bool;

        /// A value usable as a safety number: exactly 60 digits.
        #[qinvokable]
        fn has_safety_number(self: &SafetyNumberCore, safety_number: &QString) -> bool;

        #[qinvokable]
        fn is_verified(self: &SafetyNumberCore, trust_level: &QString) -> bool;

        #[qinvokable]
        fn is_untrusted(self: &SafetyNumberCore, trust_level: &QString) -> bool;

        /// Whether the remembered number differs from the current one (see
        /// [`crate::domain::safety_number::evaluate`]); `true` means the front end
        /// has to warn about a changed safety number.
        #[qinvokable]
        fn safety_number_changed(
            self: &SafetyNumberCore,
            stored_digits: &QString,
            now_safety_number: &QString,
            now_trust_level: &QString,
        ) -> bool;

        /// The bytes of the QR code, decoded from the backend's base64 text.
        #[qinvokable]
        fn scannable_bytes(self: &SafetyNumberCore, base64: &QString) -> QByteArray;

        /// Backend refusals that mean the safety number must be confirmed first.
        #[qinvokable]
        fn is_untrusted_identity_error(self: &SafetyNumberCore, error: &QString) -> bool;
    }
}

/// Carries no state: every method is a pure function of its arguments.
#[derive(Default)]
pub struct SafetyNumberCoreRust;

impl qobject::SafetyNumberCore {
    pub fn digits_only(&self, text: &qobject::QString) -> qobject::QString {
        let text = String::from(text);
        qobject::QString::from(crate::domain::safety_number::digits_only(&text).as_str())
    }

    pub fn format_safety_number(&self, safety_number: &qobject::QString) -> qobject::QString {
        let text = String::from(safety_number);
        qobject::QString::from(crate::domain::safety_number::format(&text).as_str())
    }

    pub fn safety_numbers_match(&self, a: &qobject::QString, b: &qobject::QString) -> bool {
        crate::domain::safety_number::matches(&String::from(a), &String::from(b))
    }

    pub fn has_safety_number(&self, safety_number: &qobject::QString) -> bool {
        crate::domain::safety_number::has_safety_number(&String::from(safety_number))
    }

    pub fn is_verified(&self, trust_level: &qobject::QString) -> bool {
        crate::domain::safety_number::is_verified(&String::from(trust_level))
    }

    pub fn is_untrusted(&self, trust_level: &qobject::QString) -> bool {
        crate::domain::safety_number::is_untrusted(&String::from(trust_level))
    }

    pub fn safety_number_changed(
        &self,
        stored_digits: &qobject::QString,
        now_safety_number: &qobject::QString,
        now_trust_level: &qobject::QString,
    ) -> bool {
        crate::domain::safety_number::evaluate(
            &String::from(stored_digits),
            &String::from(now_safety_number),
            &String::from(now_trust_level),
        ) == crate::domain::safety_number::Change::Changed
    }

    pub fn scannable_bytes(&self, base64: &qobject::QString) -> qobject::QByteArray {
        let text = String::from(base64);
        qobject::QByteArray::from(crate::domain::safety_number::scannable_bytes(&text).as_slice())
    }

    pub fn is_untrusted_identity_error(&self, error: &qobject::QString) -> bool {
        crate::domain::safety_number::is_untrusted_identity_error(&String::from(error))
    }
}
