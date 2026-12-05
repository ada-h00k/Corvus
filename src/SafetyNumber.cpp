#include "SafetyNumber.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>

#include "corvus_core.h"

namespace SafetyNumber {
namespace {

// One core object for the whole process: it holds no state, and creating it on
// first use keeps it on the thread that needs it (the GUI thread). It is
// intentionally never deleted, like the application's other singletons.
corvus::core::SafetyNumberCore *core()
{
    static auto *instance = new corvus::core::SafetyNumberCore;
    return instance;
}

} // namespace

QString Identity::digits() const { return digitsOnly(safetyNumber); }

bool Identity::hasSafetyNumber() const { return core()->has_safety_number(safetyNumber); }

bool Identity::isVerified() const { return core()->is_verified(trustLevel); }

bool Identity::isUntrusted() const { return core()->is_untrusted(trustLevel); }

QString digitsOnly(const QString &text) { return core()->digits_only(text); }

QString format(const QString &safetyNumber) { return core()->format_safety_number(safetyNumber); }

bool matches(const QString &a, const QString &b) { return core()->safety_numbers_match(a, b); }

QByteArray scannableBytes(const QString &base64) { return core()->scannable_bytes(base64); }

Change evaluate(const QString &storedDigits, const Identity &now)
{
    return core()->safety_number_changed(storedDigits, now.safetyNumber, now.trustLevel)
               ? Change::Changed
               : Change::None;
}

bool isUntrustedIdentityError(const QString &error) { return core()->is_untrusted_identity_error(error); }

// The backend's JSON stays on this side of the bridge: QJsonValue has no CXX-Qt
// counterpart and the record layout is a detail of the corvus-cli contract.
QList<Identity> parse(const QJsonValue &result)
{
    QList<Identity> list;
    const QJsonArray array = result.isArray() ? result.toArray() : QJsonArray{result};
    for (const QJsonValue &v : array) {
        if (!v.isObject()) continue;
        const QJsonObject o = v.toObject();
        Identity id;
        id.number = o.value(QStringLiteral("number")).toString();
        id.uuid = o.value(QStringLiteral("uuid")).toString();
        id.fingerprint = o.value(QStringLiteral("fingerprint")).toString();
        id.safetyNumber = o.value(QStringLiteral("safetyNumber")).toString();
        id.scannable = o.value(QStringLiteral("scannableSafetyNumber")).toString();
        id.trustLevel = o.value(QStringLiteral("trustLevel")).toString();
        id.addedMs = static_cast<qint64>(o.value(QStringLiteral("addedTimestamp")).toDouble());
        if (id.number.isEmpty() && id.uuid.isEmpty() && id.safetyNumber.isEmpty()) continue;
        list << id;
    }
    return list;
}

// Selection stays here: it is a scan over the QList the GUI already holds.
int pick(const QList<Identity> &identities, const QString &recipient)
{
    int best = -1;
    bool bestExact = false;
    for (int i = 0; i < identities.size(); ++i) {
        const Identity &id = identities.at(i);
        if (!id.hasSafetyNumber()) continue;
        const bool exact = !recipient.isEmpty() && (id.number == recipient || id.uuid == recipient);
        if (best < 0 || (exact && !bestExact) ||
            (exact == bestExact && id.addedMs > identities.at(best).addedMs)) {
            best = i;
            bestExact = exact;
        }
    }
    return best;
}

// User-visible text, so the translation stays with Qt.
QString trustLabel(const QString &trustLevel)
{
    if (trustLevel == QLatin1String("TRUSTED_VERIFIED"))
        return QCoreApplication::translate("SafetyNumber", "Verified");
    if (trustLevel == QLatin1String("TRUSTED_UNVERIFIED"))
        return QCoreApplication::translate("SafetyNumber", "Not verified");
    if (trustLevel == QLatin1String("UNTRUSTED"))
        return QCoreApplication::translate("SafetyNumber", "Not trusted (the key has changed)");
    return trustLevel.isEmpty() ? QCoreApplication::translate("SafetyNumber", "Unknown") : trustLevel;
}

} // namespace SafetyNumber
