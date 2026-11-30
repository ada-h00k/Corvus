#include "AppFonts.h"

#include <QGuiApplication>
#include <QFont>
#include <QRawFont>
#include <QFontDatabase>
#include <QDebug>
#include <QStringList>

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);

    const QStringList loaded = AppFonts::registerBundledEmojiFont();
    const QString expected = QStringLiteral("Noto Color Emoji");
    if (!loaded.contains(expected)) {
        qCritical().noquote() << "Expected bundled font family was not loaded. Found:" << loaded;
        return 1;
    }

#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    const QStringList emojiFamilies = QFontDatabase::applicationEmojiFontFamilies();
    if (!emojiFamilies.contains(expected)) {
        qCritical().noquote() << "Bundled font was not registered as an emoji font. Found:" << emojiFamilies;
        return 2;
    }
#else
    const QStringList fallbackFamilies =
        QFontDatabase::applicationFallbackFontFamilies(QChar::Script_Common);
    if (!fallbackFamilies.contains(expected)) {
        qCritical().noquote() << "Bundled font was not registered as a fallback font. Found:" << fallbackFamilies;
        return 2;
    }
#endif

    const QRawFont raw = QRawFont::fromFont(QFont(expected));
    if (!raw.isValid() || !raw.supportsCharacter(uint(0x1f600))) {
        qCritical() << "Bundled Noto Color Emoji font does not resolve the grinning-face glyph";
        return 3;
    }

    qInfo().noquote() << "Emoji font smoke test passed:" << expected;
    return 0;
}
