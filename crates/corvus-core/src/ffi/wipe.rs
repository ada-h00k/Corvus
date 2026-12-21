//! CXX-Qt bridge for the backend data wipe in [`crate::domain::wipe`].

#[cxx_qt::bridge(namespace = "corvus::core")]
pub mod qobject {
    unsafe extern "C++" {
        include!("cxx-qt-lib/assertion_utils.h");

        include!("cxx-qt-lib/qstring.h");
        #[namespace = ""]
        type QString = cxx_qt_lib::QString;
    }

    unsafe extern "RustQt" {
        /// Backend data removal for the duress wipe.
        #[qobject]
        type WipeCore = super::WipeCoreRust;

        /// Removes the private data directories of every backend.
        #[qinvokable]
        fn wipe_backend_data(self: &WipeCore);

        /// Overwrites and removes one file or directory (for history files).
        #[qinvokable]
        fn wipe_path(self: &WipeCore, path: &QString);
    }
}

#[derive(Default)]
pub struct WipeCoreRust;

impl qobject::WipeCore {
    pub fn wipe_backend_data(&self) {
        crate::domain::wipe::wipe_backend_data();
    }

    pub fn wipe_path(&self, path: &qobject::QString) {
        let path = String::from(path);
        crate::domain::wipe::wipe_path(std::path::Path::new(&path));
    }
}
