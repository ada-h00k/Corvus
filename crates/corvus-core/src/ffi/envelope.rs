//! CXX-Qt bridge for the envelope parser ([`crate::domain::envelope`]).
//!
//! The generated C++ class is `corvus::core::EnvelopeCore`; `src/Envelope.cpp`
//! owns the single instance and turns the returned JSON into the
//! `ParsedEnvelope` the widgets read.
//!
//! A `QJsonObject` has no mapping across the bridge, so the envelope goes in and
//! the parsed result comes out as JSON text.

#[cxx_qt::bridge(namespace = "corvus::core")]
pub mod qobject {
    unsafe extern "C++" {
        // Tells cxx that Qt's implicitly shared value types may cross the bridge
        // by value (they are relocatable even though they have a destructor).
        include!("cxx-qt-lib/assertion_utils.h");

        include!("cxx-qt-lib/qbytearray.h");
        #[namespace = ""]
        type QByteArray = cxx_qt_lib::QByteArray;
    }

    unsafe extern "RustQt" {
        /// The envelope parser handed to the Qt Widgets front end.
        #[qobject]
        type EnvelopeCore = super::EnvelopeCoreRust;

        /// Parses one `receive` envelope (JSON text) and returns the same shape
        /// for every kind of event: `kind`, sender metadata, the message, and the
        /// fields of a reaction, edit, delete, pin, poll vote, receipt or typing
        /// indicator.
        #[qinvokable]
        fn parse(self: &EnvelopeCore, envelope: &QByteArray) -> QByteArray;
    }
}

/// Carries no state: parsing is a pure function of the envelope.
#[derive(Default)]
pub struct EnvelopeCoreRust;

impl qobject::EnvelopeCore {
    pub fn parse(&self, envelope: &qobject::QByteArray) -> qobject::QByteArray {
        let text = String::from_utf8_lossy(envelope.as_slice());
        qobject::QByteArray::from(crate::domain::envelope::parse(&text).as_bytes())
    }
}
