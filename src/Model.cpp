#include "Model.h"

#include "corvus_core.h"

// The rules behind the model structs live in the Rust core
// (crates/corvus-core/src/domain/model.rs). This file is the adapter: one
// bridge object for the whole process, one conversion per call.

namespace {

corvus::core::ModelCore *core()
{
    // Stateless, created on first use, never deleted: like the application's other
    // singletons, and it keeps the object on the thread that needs it.
    static auto *instance = new corvus::core::ModelCore;
    return instance;
}

} // namespace

namespace ModelRules {

bool safeToOpen(const QString &type, const QString &name, const QString &suffix, bool external)
{
    return core()->safe_to_open(type, name, suffix, external);
}

bool isImage(const QString &contentType) { return core()->is_image(contentType); }

bool isSticker(const QString &filename) { return core()->is_sticker(filename); }

QString stickerPackId(const QString &filename) { return core()->sticker_pack_id(filename); }

int stickerId(const QString &filename) { return core()->sticker_id(filename); }

bool isAudio(const QString &contentType, const QString &filename) { return core()->is_audio(contentType, filename); }

bool isVideo(const QString &contentType, const QString &filename) { return core()->is_video(contentType, filename); }

bool isGif(const QString &contentType, const QString &filename) { return core()->is_gif(contentType, filename); }

bool linkPreviewValid(const QString &url, const QString &title) { return core()->link_preview_valid(url, title); }

bool canEdit(bool outgoing, bool deleted, bool textEmpty, int editCount, qint64 nowMs, qint64 ts)
{
    return core()->can_edit(outgoing, deleted, textEmpty, editCount, nowMs, ts);
}

} // namespace ModelRules
