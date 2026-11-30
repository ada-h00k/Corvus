#include "AppFonts.h"

#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QLoggingCategory>

namespace AppFonts {

QStringList registerBundledEmojiFont()
{
    const QString appDir = qEnvironmentVariable("APPDIR");
    if (appDir.isEmpty())
        return {};

    const QString fontPath = QDir(appDir).filePath(
        QStringLiteral("usr/share/fonts/truetype/noto/NotoColorEmoji.ttf"));
    const QFileInfo fontInfo(fontPath);
    if (!fontInfo.exists() || !fontInfo.isFile()) {
        qWarning().noquote() << "Corvus: bundled emoji font not found:" << fontPath;
        return {};
    }

    const int fontId = QFontDatabase::addApplicationFont(fontPath);
    if (fontId < 0) {
        qWarning().noquote() << "Corvus: could not load bundled emoji font:" << fontPath;
        return {};
    }

    const QStringList families = QFontDatabase::applicationFontFamilies(fontId);
    if (families.isEmpty()) {
        qWarning().noquote() << "Corvus: bundled emoji font contains no font family:" << fontPath;
        return {};
    }

    for (const QString &family : families) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
        // Qt 6.9+ has a dedicated preference list for color emoji fonts.
        QFontDatabase::addApplicationEmojiFontFamily(family);
#else
        // Compatibility path for older Qt builds; the AppImage itself uses Qt 6.12.
        QFontDatabase::addApplicationFallbackFontFamily(QChar::Script_Common, family);
#endif
        qInfo().noquote() << "Corvus: registered bundled emoji font:" << family;
    }

    return families;
}

} // namespace AppFonts
