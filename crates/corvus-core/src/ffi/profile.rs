//! CXX-Qt bridge for contact profile normalization ([`crate::domain::profile`]).
//!
//! The generated C++ class is `corvus::core::ProfileCore`. The front end keeps
//! one instance and hands the backend's JSON to it, as text, like the other
//! bridges do.

#[cxx_qt::bridge(namespace = "corvus::core")]
pub mod qobject {
    unsafe extern "C++" {
        include!("cxx-qt-lib/assertion_utils.h");

        include!("cxx-qt-lib/qbytearray.h");
        #[namespace = ""]
        type QByteArray = cxx_qt_lib::QByteArray;
    }

    unsafe extern "RustQt" {
        /// The contact-profile service object handed to the Qt Widgets front end.
        #[qobject]
        type ProfileCore = super::ProfileCoreRust;

        /// Normalizes a `getContactProfile` answer into JSON with the keys
        /// `name`, `username`, `address` and `about`.
        #[qinvokable]
        fn normalize_contact_profile(self: &ProfileCore, json: &QByteArray) -> QByteArray;
    }
}

#[derive(Default)]
pub struct ProfileCoreRust;

impl qobject::ProfileCore {
    pub fn normalize_contact_profile(&self, json: &qobject::QByteArray) -> qobject::QByteArray {
        let raw = std::str::from_utf8(json.as_slice()).unwrap_or("");
        qobject::QByteArray::from(crate::domain::profile::normalize(raw).as_bytes())
    }
}
