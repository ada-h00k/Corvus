//! The rules that used to sit in `src/Model.h`.
//!
//! The structs in `Model.h` (the message, its attachments, a conversation) are
//! what the widgets render, and they stay where they are: CXX-Qt cannot carry a
//! `QList<Message>` across the bridge, and hand-writing the container FFI would
//! change every widget accessor for no behavioural gain. What moves here is the
//! part of that header that is *decided* rather than stored — what counts as an
//! audio file, whether a link preview may be shown, how long a message can still
//! be edited — so both the C++ structs and the parsing in
//! [`crate::domain::envelope`] ask the same implementation.
//!
//! Everything is a function of primitive values, which is exactly what crosses
//! the bridge cheaply.

/// The prefix of an attachment file name that marks a received sticker, see
/// `Attachment::stickerPackId()`.
pub const STICKER_PREFIX: &str = "signal-sticker:";

/// Own text messages can be edited for three hours, at most ten times — the
/// same limits the official clients use.
pub const EDIT_WINDOW_MS: i64 = 3 * 60 * 60 * 1000;
pub const MAX_EDITS: i32 = 10;

/// `Attachment::isImage()`.
pub fn is_image(content_type: &str) -> bool {
    content_type.starts_with("image/")
}

/// `Attachment::isSticker()`.
pub fn is_sticker(filename: &str) -> bool {
    filename.starts_with(STICKER_PREFIX)
}

/// The pack id of a sticker attachment (`signal-sticker:<pack>:<id>.webp`).
pub fn sticker_pack_id(filename: &str) -> String {
    let Some(rest) = filename.strip_prefix(STICKER_PREFIX) else { return String::new() };
    rest.split(':').next().unwrap_or("").to_owned()
}

/// The sticker id of a sticker attachment; -1 when it is not one.
pub fn sticker_id(filename: &str) -> i32 {
    let Some(rest) = filename.strip_prefix(STICKER_PREFIX) else { return -1 };
    let id_part = rest.splitn(3, ':').nth(1).unwrap_or("");
    let id_part = id_part.split('.').next().unwrap_or("");
    match id_part.parse::<i32>() {
        Ok(id) if id >= 0 => id,
        _ => -1,
    }
}

/// `Attachment::isAudio()`.
///
/// `.webm` and `.ogg` are containers for both audio and video, so a bare
/// extension must not be classified as audio; only an explicit `audio/*` content
/// type (or the audio-only extensions) counts.
pub fn is_audio(content_type: &str, filename: &str) -> bool {
    if content_type.starts_with("audio/") {
        return true;
    }
    matches!(
        suffix(filename).as_str(),
        "aac" | "flac" | "m4a" | "mp3" | "oga" | "opus" | "wav" | "weba"
    )
}

/// `Attachment::isVideo()`. The content type is compared case-insensitively,
/// like the widget side always did.
pub fn is_video(content_type: &str, filename: &str) -> bool {
    if content_type.get(..6).is_some_and(|head| head.eq_ignore_ascii_case("video/")) {
        return true;
    }
    matches!(
        suffix(filename).as_str(),
        "3gp" | "avi" | "m4v" | "mkv" | "mov" | "mp4" | "mpeg" | "mpg" | "ogv" | "webm"
    )
}

/// Only allowlisted documents may reach an external viewer. Media
/// playback has its own internal path, including unnamed inline attachments.
pub fn safe_to_open(content_type: &str, filename: &str, extension: &str, external: bool) -> bool {
    if is_image(content_type) {
        return !external
            && !content_type.to_ascii_lowercase().starts_with("image/svg")
            && (is_sticker(filename)
                || matches!(extension, "" | "png" | "jpg" | "jpeg" | "jpe" | "webp" | "gif" | "avif"
                    | "heif" | "heic" | "bmp" | "tif" | "tiff" | "jxl" | "ico"));
    }
    if is_audio(content_type, filename) || is_video(content_type, filename) {
        return !external
            && (matches!(extension, "" | "ogg" | "amr" | "m4b" | "mka" | "aif" | "aiff")
                || is_audio("", filename) || is_video("", filename));
    }
    matches!(extension, "pdf" | "txt")
}

/// `Attachment::isGif()`.
pub fn is_gif(content_type: &str, filename: &str) -> bool {
    content_type.eq_ignore_ascii_case("image/gif")
        || filename
            .get(filename.len().saturating_sub(4)..)
            .is_some_and(|tail| tail.eq_ignore_ascii_case(".gif"))
}

/// `LinkPreview::isValid()`: only a titled HTTPS link with a host is shown.
///
/// This is the check `QUrl(url, QUrl::StrictMode)` plus `scheme == "https"`,
/// `!host().isEmpty()` and a non-empty title: a preview of anything else (a
/// local path, a bare domain, a link without a title) would render as an empty
/// card.
pub fn link_preview_is_valid(url: &str, title: &str) -> bool {
    if title.trim().is_empty() {
        return false;
    }
    let url = url.trim();
    let Some(rest) = strip_https(url) else { return false };
    let authority_end = rest.find(['/', '?', '#']).unwrap_or(rest.len());
    let authority = &rest[..authority_end];
    if authority.is_empty() || authority.chars().any(|c| c.is_whitespace() || c.is_control()) {
        return false;
    }
    // Drop an optional userinfo, then the port; a bracketed IPv6 literal keeps
    // its address inside the brackets.
    let host_port = authority.rsplit('@').next().unwrap_or(authority);
    let host = if let Some(stripped) = host_port.strip_prefix('[') {
        stripped.split(']').next().unwrap_or("")
    } else {
        host_port.split(':').next().unwrap_or("")
    };
    !host.is_empty()
}

/// `Message::canEdit()`: own text messages, within the edit window and count.
pub fn can_edit(outgoing: bool, deleted: bool, text_empty: bool, edit_count: i32, now_ms: i64, ts: i64) -> bool {
    outgoing && !deleted && !text_empty && edit_count < MAX_EDITS && now_ms - ts <= EDIT_WINDOW_MS
}

fn strip_https(url: &str) -> Option<&str> {
    let head = url.get(..8)?;
    if head.eq_ignore_ascii_case("https://") {
        Some(&url[8..])
    } else {
        None
    }
}

/// The extension of a file name, lower-cased (`""` when there is none).
fn suffix(filename: &str) -> String {
    filename.rsplit('.').next().unwrap_or("").to_lowercase()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_documents_may_reach_an_external_handler() {
        for external in [true, false] {
            assert!(safe_to_open("application/pdf", "a.pdf", "pdf", external));
            assert!(!safe_to_open("image/png", "a.exe", "exe", external));
            assert!(!safe_to_open("image/svg+xml", "a.svg", "svg", external));
            assert_eq!(safe_to_open("image/png", "a.png", "png", external), !external);
            assert_eq!(safe_to_open("audio/aac", "a.aac", "aac", external), !external);
        }
    }

    #[test]
    fn recognises_images_and_stickers() {
        assert!(is_image("image/png"));
        assert!(is_image("image/gif"));
        assert!(!is_image("IMAGE/PNG"), "the widget side compares the prefix exactly");
        assert!(is_sticker("signal-sticker:abc:12.webp"));
        assert!(!is_sticker("photo.png"));
    }

    #[test]
    fn reads_the_pack_and_id_out_of_a_sticker_file_name() {
        assert_eq!(sticker_pack_id("signal-sticker:pack-uuid:42.webp"), "pack-uuid");
        assert_eq!(sticker_id("signal-sticker:pack-uuid:42.webp"), 42);
        assert_eq!(sticker_pack_id("photo.png"), "");
        assert_eq!(sticker_id("photo.png"), -1);
        assert_eq!(sticker_pack_id("signal-sticker::7.webp"), "");
        assert_eq!(sticker_id("signal-sticker:pack:not-a-number.webp"), -1);
    }

    #[test]
    fn audio_needs_a_content_type_or_an_audio_only_extension() {
        assert!(is_audio("audio/ogg", "voice.ogg"));
        assert!(is_audio("application/octet-stream", "song.mp3"));
        assert!(!is_audio("video/webm", "clip.webm"), "webm is both: the content type decides");
        assert!(!is_audio("", "clip.ogg"), "a bare .ogg is not audio");
        assert!(!is_audio("", "clip.webm"));
        assert!(is_audio("", "sound.WAV"), "extensions are case-insensitive");
    }

    #[test]
    fn video_is_recognised_by_content_type_or_extension() {
        assert!(is_video("video/mp4", "clip.bin"));
        assert!(is_video("VIDEO/MP4", "clip.bin"), "the content type is compared case-insensitively");
        assert!(is_video("", "clip.mkv"));
        assert!(is_video("", "clip.webm"));
        assert!(!is_video("audio/mp3", "song.mp3"));
        assert!(!is_video("", "document.pdf"));
        assert!(!is_video("", "noextension"));
    }

    #[test]
    fn gif_is_a_content_type_or_an_extension() {
        assert!(is_gif("image/gif", "x"));
        assert!(is_gif("IMAGE/GIF", "x"));
        assert!(is_gif("application/octet-stream", "photo.GIF"));
        assert!(!is_gif("image/png", "photo.png"));
        assert!(!is_gif("", "gif"));
    }

    #[test]
    fn a_link_preview_needs_https_a_host_and_a_title() {
        assert!(link_preview_is_valid("https://example.com/article", "A title"));
        assert!(link_preview_is_valid("HTTPS://example.com", "Title"));
        assert!(link_preview_is_valid("https://user:pw@example.com:8443/a", "Title"));
        assert!(link_preview_is_valid("https://[::1]/x", "Title"));

        assert!(!link_preview_is_valid("http://example.com", "Title"));
        assert!(!link_preview_is_valid("https://", "Title"));
        assert!(!link_preview_is_valid("https:///path", "Title"));
        assert!(!link_preview_is_valid("https://exa mple.com", "Title"));
        assert!(!link_preview_is_valid("https://example.com", "   "));
        assert!(!link_preview_is_valid("example.com", "Title"));
        assert!(!link_preview_is_valid("", "Title"));
    }

    #[test]
    fn only_own_recent_text_messages_can_be_edited() {
        let now = 1_000_000_000_000i64;
        assert!(can_edit(true, false, false, 0, now, now));
        assert!(can_edit(true, false, false, MAX_EDITS - 1, now, now - EDIT_WINDOW_MS));
        assert!(!can_edit(false, false, false, 0, now, now), "incoming");
        assert!(!can_edit(true, true, false, 0, now, now), "deleted");
        assert!(!can_edit(true, false, true, 0, now, now), "no text");
        assert!(!can_edit(true, false, false, MAX_EDITS, now, now), "edit limit reached");
        assert!(!can_edit(true, false, false, 0, now, now - EDIT_WINDOW_MS - 1), "too old");
    }
}
