#pragma once

#include <QStringList>

// Registers the bundled Noto Color Emoji font when running from an AppImage.
// Returns the family names loaded, or an empty list when no AppImage font is present.
namespace AppFonts {
QStringList registerBundledEmojiFont();
}
