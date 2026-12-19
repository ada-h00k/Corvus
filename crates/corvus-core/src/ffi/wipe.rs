//! CXX-Qt bridge for the backend data wipe in [`crate::domain::wipe`].

#[cxx_qt::bridge(namespace = "corvus::core")]
pub mod qobject {
    unsafe extern "C++" {
        include!("cxx-qt-lib/assertion_utils.h");
    }

    unsafe extern "RustQt" {
        /// Backend data removal for the duress wipe.
        #[qobject]
        type WipeCore = super::WipeCoreRust;

        /// Removes the private data directories of the IRC, XMPP and Telegram backends.
        #[qinvokable]
        fn wipe_backend_data(self: &WipeCore);
    }
}

#[derive(Default)]
pub struct WipeCoreRust;

impl qobject::WipeCore {
    pub fn wipe_backend_data(&self) {
        crate::domain::wipe::wipe_backend_data();
    }
}
