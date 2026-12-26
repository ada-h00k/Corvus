//! CXX-Qt bridge for the model rules ([`crate::domain::model`]).
//!
//! The generated C++ class is `corvus::core::ModelCore`; `src/Model.cpp` owns
//! the single instance and the inline methods in `src/Model.h` (`isAudio()`,
//! `isValid()`, `canEdit()`, …) forward to it, so no call site changes.
//!
//! Everything here takes and returns primitives or `QString`, which is what
//! makes it cheap enough to call per attachment in a list.

#[cxx_qt::bridge(namespace = "corvus::core")]
pub mod qobject {
    unsafe extern "C++" {
        // Tells cxx that Qt's implicitly shared value types may cross the bridge
        // by value (they are relocatable even though they have a destructor).
        include!("cxx-qt-lib/assertion_utils.h");

        include!("cxx-qt-lib/qstring.h");
        #[namespace = ""]
        type QString = cxx_qt_lib::QString;
    }

    unsafe extern "RustQt" {
        /// The model rules handed to the Qt Widgets front end.
        #[qobject]
        type ModelCore = super::ModelCoreRust;

        /// `LinkPreview::isValid()`: a titled HTTPS link with a host.
        #[qinvokable]
        fn link_preview_valid(self: &ModelCore, url: &QString, title: &QString) -> bool;

        /// `Attachment::isImage()`.
        #[qinvokable]
        fn is_image(self: &ModelCore, content_type: &QString) -> bool;

        /// `Attachment::isSticker()`.
        #[qinvokable]
        fn is_sticker(self: &ModelCore, filename: &QString) -> bool;

        /// `Attachment::stickerPackId()`.
        #[qinvokable]
        fn sticker_pack_id(self: &ModelCore, filename: &QString) -> QString;

        /// `Attachment::stickerId()`; -1 when the file name is not a sticker.
        #[qinvokable]
        fn sticker_id(self: &ModelCore, filename: &QString) -> i32;

        /// `Attachment::isAudio()`.
        #[qinvokable]
        fn is_audio(self: &ModelCore, content_type: &QString, filename: &QString) -> bool;

        /// `Attachment::isVideo()`.
        #[qinvokable]
        fn is_video(self: &ModelCore, content_type: &QString, filename: &QString) -> bool;

        /// `Attachment::isGif()`.
        #[qinvokable]
        fn safe_to_open(self: &ModelCore, kind: &QString, name: &QString, suffix: &QString, external: bool) -> bool;

        #[qinvokable]
        fn is_gif(self: &ModelCore, content_type: &QString, filename: &QString) -> bool;

        /// `Message::canEdit()`: own text messages, inside the edit window.
        #[qinvokable]
        fn can_edit(
            self: &ModelCore,
            outgoing: bool,
            deleted: bool,
            text_empty: bool,
            edit_count: i32,
            now_ms: i64,
            ts: i64,
        ) -> bool;
    }
}

/// Carries no state: every method is a pure function of its arguments.
#[derive(Default)]
pub struct ModelCoreRust;

impl qobject::ModelCore {
    pub fn link_preview_valid(&self, url: &qobject::QString, title: &qobject::QString) -> bool {
        crate::domain::model::link_preview_is_valid(&String::from(url), &String::from(title))
    }

    pub fn is_image(&self, content_type: &qobject::QString) -> bool {
        crate::domain::model::is_image(&String::from(content_type))
    }

    pub fn is_sticker(&self, filename: &qobject::QString) -> bool {
        crate::domain::model::is_sticker(&String::from(filename))
    }

    pub fn sticker_pack_id(&self, filename: &qobject::QString) -> qobject::QString {
        qobject::QString::from(crate::domain::model::sticker_pack_id(&String::from(filename)).as_str())
    }

    pub fn sticker_id(&self, filename: &qobject::QString) -> i32 {
        crate::domain::model::sticker_id(&String::from(filename))
    }

    pub fn is_audio(&self, content_type: &qobject::QString, filename: &qobject::QString) -> bool {
        let (content_type, filename) = (String::from(content_type), String::from(filename));
        crate::domain::model::is_audio(&content_type, &filename)
    }

    pub fn is_video(&self, content_type: &qobject::QString, filename: &qobject::QString) -> bool {
        let (content_type, filename) = (String::from(content_type), String::from(filename));
        crate::domain::model::is_video(&content_type, &filename)
    }

    pub fn safe_to_open(
        &self,
        kind: &qobject::QString,
        name: &qobject::QString,
        suffix: &qobject::QString,
        external: bool,
    ) -> bool {
        crate::domain::model::safe_to_open(&String::from(kind), &String::from(name), &String::from(suffix), external)
    }

    pub fn is_gif(&self, content_type: &qobject::QString, filename: &qobject::QString) -> bool {
        let (content_type, filename) = (String::from(content_type), String::from(filename));
        crate::domain::model::is_gif(&content_type, &filename)
    }

    pub fn can_edit(
        &self,
        outgoing: bool,
        deleted: bool,
        text_empty: bool,
        edit_count: i32,
        now_ms: i64,
        ts: i64,
    ) -> bool {
        crate::domain::model::can_edit(outgoing, deleted, text_empty, edit_count, now_ms, ts)
    }
}
