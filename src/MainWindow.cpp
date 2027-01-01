#include "MainWindow.h"

#include "MessageRequestsDialog.h"

#include "AppearancePage.h"
#include "AppIcon.h"
#include "AppLockPasswordDialog.h"
#include "AccountsDialog.h"
#include "Attachments.h"
#include "ChatView.h"
#include "ConversationOrder.h"
#include "EmojiPicker.h"
#include "GiphyPicker.h"
#include "GiphyApiKeyStore.h"
#include "GroupDialog.h"
#include "GroupInfo.h"
#include "GroupInvitesDialog.h"
#include "GroupMemberDialog.h"
#include "Envelope.h"
#include "HistoryKeychain.h"
#include "ImageViewer.h"
#include "LinkDialog.h"
#include "LockDialog.h"
#include "InviteMembersDialog.h"
#include "MatrixGroupDialog.h"
#include "MatrixGroupSettingsDialog.h"
#include "MatrixJoinDialog.h"
#include "IrcJoinDialog.h"
#include "XmppAccountDialog.h"
#include "XmppGroupDialog.h"
#include "XmppJoinDialog.h"
#include "TelegramAccountDialog.h"
#include "MatrixVerifyDialog.h"
#include "MediaGallery.h"
#include "MessageInput.h"
#include "SpellChecker.h"
#include "Notifier.h"
#include "PassphraseDialog.h"
#include "PollDialog.h"
#include "SafetyNumberDialog.h"
#include "ProfileDialog.h"
#include "ProfilePage.h"
#include "SettingsDialog.h"
#include "Records.h"
#include "SoundPlayer.h"
#include "VoiceRecorder.h"
#include "corvus_core.h"

#include <QAction>
#include <QApplication>
#include <QAudioOutput>
#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include <QCursor>
#include <QDateTime>
#include <QDebug>
#include <QCryptographicHash>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDialog>
#include <QFrame>
#include <QProcess>

#include "Backends.h"
#include "Accounts.h"
#include "IrcAccountDialog.h"
#include "MatrixAccountDialog.h"
#include <QProgressBar>
#ifdef HAVE_QT_DBUS
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#endif
#include <QDir>
#include <QDialogButtonBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHostAddress>
#include <QHostInfo>
#include <QIconEngine>
#include <QInputDialog>
#include <QBuffer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QMimeDatabase>
#include <QPainter>
#include <QPainterPath>
#include <QPaintDevice>
#include <QSvgRenderer>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QShowEvent>
#include <QSplitter>
#include <QStandardPaths>
#include <QTextDocument>
#include <QTableWidget>
#include <QHeaderView>
#include <QStyleHints>
#include <QStyleOptionToolButton>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QToolButton>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>
#include <QVersionNumber>
#include <QElapsedTimer>
#include <QPointer>
#include <QThreadPool>
#include <algorithm>
#include <numeric>
#include <limits>
#include <utility>

static const QString kFolderKey = QStringLiteral("::archived");
static const QString kBackKey = QStringLiteral("::back");
static const QString kInvitesKey = QStringLiteral("::invites");
static const QString kRequestsKey = QStringLiteral("::requests");
// Shared by dragEnterEvent() and the attachment receiver below.
static constexpr auto kPortalFileTransferMime = "application/vnd.portal.filetransfer";
static const QString kContactPrefix = QStringLiteral("contact:");
static bool isSpecialKey(const QString &key)
{
    return key == kFolderKey || key == kBackKey || key == kInvitesKey || key == kRequestsKey
           || key.startsWith(kContactPrefix);
}

// Small messenger logos in the chat list: the logo in front of every chat name and,
// when a messenger has several enabled accounts, a colored outline around their rows.
static void initMessengerIconResource()
{
    Q_INIT_RESOURCE(icons);
}

static QPixmap messengerLogoPixmap(Backends::Kind kind, int px, qreal dpr, const QColor &color)
{
    const int size = qMax(1, qRound(px * dpr));
    const QString cacheKey = QStringLiteral("%1/%2/%3").arg(int(kind)).arg(size).arg(color.name());
    static QHash<QString, QPixmap> cache;
    const auto it = cache.constFind(cacheKey);
    if (it != cache.constEnd()) return *it;
    initMessengerIconResource();
    QString path = QStringLiteral(":/icons/messenger-signal.svg");
    if (kind == Backends::Kind::Matrix) path = QStringLiteral(":/icons/messenger-matrix.svg");
    else if (kind == Backends::Kind::Irc) path = QStringLiteral(":/icons/messenger-irc.svg");
    else if (kind == Backends::Kind::Xmpp) path = QStringLiteral(":/icons/messenger-xmpp.svg");
    else if (kind == Backends::Kind::Telegram) path = QStringLiteral(":/icons/messenger-telegram.svg");
    QSvgRenderer renderer(path);
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    renderer.render(&p, QRectF(0, 0, size, size));
    p.setCompositionMode(QPainter::CompositionMode_SourceIn);
    p.fillRect(pm.rect(), color);
    p.end();
    pm.setDevicePixelRatio(dpr);
    if (cache.size() > 128) cache.clear();
    cache.insert(cacheKey, pm);
    return pm;
}

class ChatListDelegate : public QStyledItemDelegate
{
public:
    explicit ChatListDelegate(QObject *parent = nullptr) : QStyledItemDelegate(parent) {}

    void setPresentation(bool showProtocolIcons, bool showAccountColors,
                         const QHash<QString, QColor> &accountColors,
                         const QSet<QString> &multiAccountBackends)
    {
        m_showProtocolIcons = showProtocolIcons;
        m_showAccountColors = showAccountColors;
        m_accountColors = accountColors;
        m_multiAccountBackends = multiAccountBackends;
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QSize size = QStyledItemDelegate::sizeHint(option, index);
        if (m_showProtocolIcons && !isSpecialKey(index.data(Qt::UserRole).toString()))
            size.rwidth() += kBadgeSize + kBadgeGap;
        return size;
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const QString key = index.data(Qt::UserRole).toString();
        if (!m_showProtocolIcons || isSpecialKey(key)) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QString text = opt.text;
        const QIcon avatar = opt.icon;
        opt.text.clear();
        opt.icon = QIcon();
        QStyle *style = opt.widget ? opt.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);
        const bool selected = opt.state & QStyle::State_Selected;
        const bool enabled = opt.state & QStyle::State_Enabled;
        const QRect row = opt.rect;
        const Backends::Kind kind = Backends::kindOfConversation(key);
        QColor accountColor;
        if (m_showAccountColors && m_multiAccountBackends.contains(Backends::id(kind))) {
            const QColor c = m_accountColors.value(Accounts::chatAccountKey(key));
            if (c.isValid()) accountColor = c;
        }
        const QRectF rowRect = QRectF(row).adjusted(1.5, 1.5, -1.5, -1.5);
        int x = row.left() + 6;
        const QSize iconSize = opt.decorationSize.isValid() ? opt.decorationSize : QSize(32, 32);
        if (!avatar.isNull()) {
            const QRect iconRect(x, row.top() + (row.height() - iconSize.height()) / 2, iconSize.width(),
                                 iconSize.height());
            avatar.paint(painter, iconRect, Qt::AlignCenter,
                         !enabled ? QIcon::Disabled : (selected ? QIcon::Selected : QIcon::Normal));
            x += iconSize.width() + 6;
        }

        const int badge = 18;
        const QRect badgeRect(x, row.top() + (row.height() - badge) / 2, badge, badge);
        const QColor fg = kind == Backends::Kind::Signal
                              ? QColor(0x3b, 0x45, 0xfd) // Signal blue
                              : (selected ? opt.palette.color(QPalette::HighlightedText)
                                          : opt.palette.color(QPalette::Text));
        const int logoSize = 16;
        const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
        const QPixmap logo = messengerLogoPixmap(kind, logoSize, dpr, fg);
        const QRect logoRect(badgeRect.center().x() - logoSize / 2 + 1, badgeRect.center().y() - logoSize / 2 + 1,
                             logoSize, logoSize);
        painter->drawPixmap(logoRect, logo);
        x += badge + kBadgeGap;

        const QFontMetrics fm(opt.font);
        const QRect textRect(x, row.top(), qMax(0, row.right() - 6 - x), row.height());
        const QString shown = fm.elidedText(text, opt.textElideMode, textRect.width());
        QColor textColor = selected ? opt.palette.color(QPalette::HighlightedText) : opt.palette.color(QPalette::Text);
        if (!enabled) textColor = opt.palette.color(QPalette::Disabled, QPalette::Text);
        painter->setFont(opt.font);
        painter->setPen(textColor);
        painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, shown);
        if (accountColor.isValid()) {
            painter->setPen(QPen(accountColor, 2));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(rowRect, 8, 8);
        }
        painter->restore();
    }

private:
    static constexpr int kBadgeSize = 18;
    static constexpr int kBadgeGap = 6;
    bool m_showProtocolIcons = true;
    bool m_showAccountColors = true;
    QHash<QString, QColor> m_accountColors;
    QSet<QString> m_multiAccountBackends;
};

// A lock must not leave a settings page, photo viewer or message box visible next to it.
static void closeTransientDialogs(QWidget *owner)
{
    const QList<QWidget *> windows = QApplication::topLevelWidgets();
    for (QWidget *window : windows) {
        if (window == owner || !window->isVisible()) continue;
        if (qobject_cast<QDialog *>(window)) window->close();
    }
}

static const qint64 kMaxThumbSource = 30LL * 1024 * 1024;
static constexpr int kCatchUpFirstMs = 8000; // wait for the first envelope of the backlog this long
static constexpr int kCatchUpInlineAlerts = 3; // notifications shown one by one before the rest is summarised
static constexpr int kStageQuietMs = 300;     // no new envelope for this long: processing starts
static constexpr int kStageMaxWaitMs = 1500;  // ... or after this long even if more keep coming
static constexpr int kStageOtherQuietMs = 1200; // reactions, deletes ... wait for this long without new arrivals
static constexpr int kCatchUpIdleMs = 2500;  // no envelope for this long: the backlog is through
static const qint64 kMaxAttachment = 100LL * 1024 * 1024; // Signal's upload limit
static constexpr int kReadSyncBatchSize = 500; // corvus-cli rejects larger sync messages
static constexpr int kMaxPendingReadSyncEntries = 5000;
static constexpr int kReadSyncDebounceMs = 250;
static constexpr int kReadSyncMaxRetryDelayMs = 5 * 60 * 1000;


static QString firstHttpsLink(const QString &text)
{
    static const QRegularExpression re(QStringLiteral(R"(https://[^\s<>"']+)"), QRegularExpression::CaseInsensitiveOption);
    const auto match = re.match(text);
    if (!match.hasMatch()) return {};
    QString candidate = match.captured(0);
    while (!candidate.isEmpty() && QStringLiteral(".,!?;:").contains(candidate.back())) candidate.chop(1);
    // Strip only unmatched closing punctuation. Parentheses inside URLs are legal.
    while (candidate.endsWith(QLatin1Char(')')) && candidate.count(QLatin1Char(')')) > candidate.count(QLatin1Char('('))) candidate.chop(1);
    while (candidate.endsWith(QLatin1Char(']')) && candidate.count(QLatin1Char(']')) > candidate.count(QLatin1Char('['))) candidate.chop(1);
    const QUrl url(candidate, QUrl::StrictMode);
    if (!url.isValid() || url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0 || url.host().isEmpty())
        return {};
    // Keep the exact spelling of the URL from the message body. signal-cli requires
    // previewUrl to also appear in the body; canonicalizing it can break that match.
    return candidate;
}

static bool safeHttpsPreviewUrl(const QUrl &url)
{
    if (!url.isValid() || url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0 ||
        url.host().isEmpty() || !url.userName().isEmpty() || !url.password().isEmpty()) return false;
    const QString host = url.host().toLower();
    if (host == QLatin1String("localhost") || host.endsWith(QLatin1String(".localhost")) ||
        host.endsWith(QLatin1String(".local")) || host.endsWith(QLatin1String(".internal")) ||
        host.endsWith(QLatin1String(".test")) || !host.contains(QLatin1Char('.'))) return false;
    QHostAddress address;
    if (address.setAddress(host)) return false; // never fetch an IP literal (local/private or otherwise)
    return true;
}

// True when every address the host resolves to is public. safeHttpsPreviewUrl only
// looks at the name: "127.0.0.1.nip.io" or a DNS-rebinding server would pass it and
// could still point a preview fetch at this machine or the local network.
static bool isPublicPreviewAddress(const QHostAddress &a)
{
    QHostAddress addr = a;
    // IPv4-mapped IPv6 (::ffff:10.0.0.1): classify by the embedded IPv4 address.
    if (addr.protocol() == QAbstractSocket::IPv6Protocol) {
        bool mapped = false;
        const quint32 v4 = addr.toIPv4Address(&mapped);
        if (mapped) addr = QHostAddress(v4);
    }
    if (addr.isNull() || addr.protocol() == QAbstractSocket::UnknownNetworkLayerProtocol) return false;
    if (addr == QHostAddress(QHostAddress::Any) || addr == QHostAddress(QHostAddress::AnyIPv4))
        return false; // the unspecified addresses ("::" and 0.0.0.0)
    if (addr.isLoopback() || addr.isLinkLocal() || addr.isMulticast()) return false;
    if (addr.protocol() == QAbstractSocket::IPv4Protocol) {
        // RFC 1918 private ranges, the shared (carrier NAT) range 100.64/10 and 0/8.
        // Checked on the bytes so no Qt version's address-classification API matters.
        bool ok = false;
        const quint32 v4 = addr.toIPv4Address(&ok);
        const quint8 b0 = static_cast<quint8>(v4 >> 24), b1 = static_cast<quint8>(v4 >> 16);
        if (b0 == 0 || b0 == 10 || b0 == 127 || (b0 == 169 && b1 == 254) ||
            (b0 == 172 && (b1 & 0xF0) == 16) || (b0 == 192 && b1 == 168) ||
            (b0 == 100 && (b1 & 0xC0) == 64))
            return false;
    } else {
        // IPv6 unique-local fc00::/7.
        const Q_IPV6ADDR v6 = addr.toIPv6Address();
        if (v6.c[0] == 0xFC || v6.c[0] == 0xFD) return false;
    }
    return true;
}

static QString htmlUnescape(const QString &value)
{
    QTextDocument doc;
    doc.setHtml(QStringLiteral("<div>%1</div>").arg(value));
    return doc.toPlainText().simplified();
}

static QString htmlAttribute(const QString &tag, const QString &name)
{
    const QRegularExpression re(QStringLiteral("(?:^|\\s)%1\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)'|([^\\s>]+))")
                                   .arg(QRegularExpression::escape(name)),
                               QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(tag);
    if (!m.hasMatch()) return {};
    for (int i = 1; i <= 3; ++i) if (!m.captured(i).isNull()) return htmlUnescape(m.captured(i));
    return {};
}

static QString htmlMetaValue(const QByteArray &html, const QStringList &wantedNames)
{
    const QString source = QString::fromUtf8(html);
    static const QRegularExpression tagRe(QStringLiteral("<meta\\b[^>]*>"), QRegularExpression::CaseInsensitiveOption);
    auto it = tagRe.globalMatch(source);
    while (it.hasNext()) {
        const QString tag = it.next().captured(0);
        const QString name = htmlAttribute(tag, QStringLiteral("property")).toLower();
        const QString named = htmlAttribute(tag, QStringLiteral("name")).toLower();
        if (wantedNames.contains(name) || wantedNames.contains(named)) {
            const QString value = htmlAttribute(tag, QStringLiteral("content")).trimmed();
            if (!value.isEmpty()) return value.left(1000);
        }
    }
    return {};
}

static QString htmlTitleValue(const QByteArray &html)
{
    const QString source = QString::fromUtf8(html);
    const QRegularExpression re(QStringLiteral("<title\\b[^>]*>(.*?)</title\\s*>"),
                                QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    const auto m = re.match(source);
    return m.hasMatch() ? htmlUnescape(m.captured(1)).left(240) : QString();
}

static QString previewImageSuffix(const QString &contentType)
{
    const QString ct = contentType.section(QLatin1Char(';'), 0, 0).trimmed().toLower();
    if (ct == QLatin1String("image/jpeg") || ct == QLatin1String("image/jpg")) return QStringLiteral("jpg");
    if (ct == QLatin1String("image/png")) return QStringLiteral("png");
    if (ct == QLatin1String("image/webp")) return QStringLiteral("webp");
    if (ct == QLatin1String("image/gif")) return QStringLiteral("gif");
    return {};
}

static QJsonArray styleRangesToJson(const QList<TextStyleRange> &styles)
{
    QJsonArray arr;
    for (const TextStyleRange &r : styles)
        if (r.start >= 0 && r.length > 0 && !r.style.isEmpty())
            arr.append(QStringLiteral("%1:%2:%3").arg(r.start).arg(r.length).arg(r.style));
    return arr;
}

static QList<TextStyleRange> styleRangesFromJson(const QJsonArray &arr)
{
    QList<TextStyleRange> styles;
    for (const QJsonValue &v : arr) {
        const QStringList p = v.toString().split(QLatin1Char(':'));
        if (p.size() != 3) continue;
        bool ok1 = false, ok2 = false;
        TextStyleRange r;
        r.start = p.at(0).toInt(&ok1);
        r.length = p.at(1).toInt(&ok2);
        r.style = p.at(2);
        if (ok1 && ok2 && r.start >= 0 && r.length > 0 && !r.style.isEmpty()) styles.append(r);
    }
    return styles;
}

struct PreparedComposerMessage {
    QString text;
    QJsonArray textStyles;
    QList<MentionRange> mentions;
};

static int removedAtBefore(const QList<int> &positions, int offset)
{
    int count = 0;
    for (int position : positions) if (position < offset) ++count;
    return count;
}

static PreparedComposerMessage prepareComposerMessage(const QString &raw, const QJsonArray &rawStyles,
                                                       const QList<MentionRange> &rawMentions,
                                                       bool allowMentions)
{
    PreparedComposerMessage prepared;
    // Walk UTF-16 code units when trimming so we never split a supplementary
    // Unicode character. A regex match may span two QChars, so `last + 1`
    // truncates the low surrogate for a final emoji such as 😀.
    int lead = 0;
    while (lead < raw.size() && raw.at(lead).isSpace()) ++lead;
    int end = raw.size();
    while (end > lead && raw.at(end - 1).isSpace()) --end;
    if (end <= lead) return prepared;

    QList<MentionRange> included;
    QList<int> removeAt;
    if (allowMentions) {
        for (const MentionRange &range : rawMentions) {
            if (range.start <= lead || range.length <= 0 || range.start + range.length > end ||
                range.start > raw.size() || raw.at(range.start - 1) != QLatin1Char('@') || range.uuid.isEmpty())
                continue;
            included.append(range);
            removeAt.append(range.start - 1);
        }
    }
    std::sort(removeAt.begin(), removeAt.end());
    removeAt.erase(std::unique(removeAt.begin(), removeAt.end()), removeAt.end());

    prepared.text = raw.mid(lead, end - lead);
    for (auto it = removeAt.crbegin(); it != removeAt.crend(); ++it)
        prepared.text.remove(*it - lead, 1);

    for (const MentionRange &range : included) {
        MentionRange mapped = range;
        mapped.start = range.start - lead - removedAtBefore(removeAt, range.start);
        if (mapped.start >= 0 && mapped.start + mapped.length <= prepared.text.size())
            prepared.mentions.append(mapped);
    }

    for (const QJsonValue &value : rawStyles) {
        const QStringList parts = value.toString().split(QLatin1Char(':'));
        if (parts.size() != 3) continue;
        bool startOk = false, lengthOk = false;
        const int start = parts.at(0).toInt(&startOk);
        const int length = parts.at(1).toInt(&lengthOk);
        if (!startOk || !lengthOk || length <= 0) continue;
        const int a = qMax(start, lead);
        const int b = qMin(start + length, end);
        if (a >= b) continue;
        const int mappedA = a - lead - removedAtBefore(removeAt, a);
        const int mappedB = b - lead - removedAtBefore(removeAt, b);
        if (mappedA < mappedB)
            prepared.textStyles.append(QStringLiteral("%1:%2:%3").arg(mappedA).arg(mappedB - mappedA).arg(parts.at(2)));
    }
    return prepared;
}

static QString backendLocalId(const QString &id)
{
    return Accounts::isChatKey(id) ? Accounts::chatLocalKey(id) : id;
}

static QString backendGroupId(const QString &key)
{
    const QString local = backendLocalId(key);
    return local.startsWith(QLatin1String("g:")) ? local.mid(2) : local;
}

static QJsonArray mentionCliArguments(const QList<MentionRange> &mentions)
{
    QJsonArray result;
    for (const MentionRange &mention : mentions) {
        if (mention.start >= 0 && mention.length > 0 && !mention.uuid.isEmpty())
            result.append(QStringLiteral("%1:%2:%3").arg(mention.start).arg(mention.length).arg(backendLocalId(mention.uuid)));
    }
    return result;
}

static QString comparableMessageText(const Message &message)
{
    QString text = message.text;
    QList<MentionRange> ranges = message.mentions;
    std::sort(ranges.begin(), ranges.end(), [](const MentionRange &a, const MentionRange &b) { return a.start > b.start; });
    for (const MentionRange &range : ranges) {
        if (range.start < 0 || range.start >= text.size() || range.length <= 0) continue;
        const int length = text.at(range.start) == QChar(0xfffc) ? 1 : qMin(range.length, text.size() - range.start);
        text.replace(range.start, length, QStringLiteral("\x1fmention\x1f"));
    }
    return text;
}

struct ComposerRepresentation {
    QString text;
    QList<MentionRange> mentions;
};

static ComposerRepresentation composerRepresentation(const Message &message,
                                                       const std::function<QString(const QString &)> &nameResolver)
{
    ComposerRepresentation result;
    QList<MentionRange> ranges = message.mentions;
    std::sort(ranges.begin(), ranges.end(), [](const MentionRange &a, const MentionRange &b) { return a.start < b.start; });
    int sourcePosition = 0;
    for (const MentionRange &range : ranges) {
        if (range.start < sourcePosition || range.start < 0 || range.start >= message.text.size() || range.length <= 0) continue;
        result.text += message.text.mid(sourcePosition, range.start - sourcePosition);
        const int consume = message.text.at(range.start) == QChar(0xfffc) ? 1 : qMin(range.length, message.text.size() - range.start);
        QString name = range.uuid.isEmpty() ? QString() : (nameResolver ? nameResolver(range.uuid) : range.uuid);
        if (name.isEmpty() || name == range.uuid) {
            const bool uuidLike = range.uuid.count(QLatin1Char('-')) >= 4;
            name = range.uuid.isEmpty() || uuidLike ? QCoreApplication::translate("MainWindow", "mentioned member") : range.uuid;
        }
        result.text += QLatin1Char('@');
        const int mentionStart = result.text.size();
        result.text += name;
        if (!range.uuid.isEmpty()) result.mentions.append({mentionStart, static_cast<int>(name.size()), range.uuid});
        sourcePosition = range.start + consume;
    }
    result.text += message.text.mid(sourcePosition);
    return result;
}

static Message signalReadyMessage(const Message &source, const std::function<QString(const QString &)> &nameResolver)
{
    Message result = source;
    result.text.clear();
    result.mentions.clear();
    result.textStyles.clear();
    const int n = source.text.size();
    QVector<int> offsetMap(n + 1, 0);
    QList<MentionRange> ranges = source.mentions;
    std::sort(ranges.begin(), ranges.end(), [](const MentionRange &a, const MentionRange &b) { return a.start < b.start; });
    int rangeIndex = 0;
    for (int pos = 0; pos < n;) {
        offsetMap[pos] = result.text.size();
        while (rangeIndex < ranges.size() && ranges.at(rangeIndex).start < pos) ++rangeIndex;
        const bool mentionStarts = rangeIndex < ranges.size() && ranges.at(rangeIndex).start == pos &&
                                   ranges.at(rangeIndex).length > 0;
        if (mentionStarts && source.text.at(pos) == QChar(0xfffc)) {
            const MentionRange range = ranges.at(rangeIndex++);
            QString label = range.uuid.isEmpty() ? QString() : (nameResolver ? nameResolver(range.uuid) : range.uuid);
            if (label.isEmpty() || label == range.uuid) {
                const bool uuidLike = range.uuid.count(QLatin1Char('-')) >= 4;
                label = range.uuid.isEmpty() || uuidLike ? QCoreApplication::translate("MainWindow", "mentioned member") : range.uuid;
            }
            if (range.uuid.isEmpty()) {
                result.text += QLatin1Char('@') + label;
            } else {
                const int newStart = result.text.size();
                result.text += label;
                result.mentions.append({newStart, static_cast<int>(label.size()), range.uuid});
            }
            ++pos;
            offsetMap[pos] = result.text.size();
            continue;
        }
        if (mentionStarts) {
            const MentionRange range = ranges.at(rangeIndex++);
            const int mappedStart = result.text.size();
            const int length = qMin(range.length, n - pos);
            if (!range.uuid.isEmpty()) result.mentions.append({mappedStart, length, range.uuid});
        }
        result.text += source.text.at(pos);
        ++pos;
        offsetMap[pos] = result.text.size();
    }
    offsetMap[n] = result.text.size();
    for (const TextStyleRange &style : source.textStyles) {
        if (style.start < 0 || style.length <= 0 || style.style.isEmpty()) continue;
        const int oldStart = qBound(0, style.start, n);
        const int oldEnd = qBound(oldStart, style.start + style.length, n);
        const int newStart = offsetMap.at(oldStart);
        const int newEnd = offsetMap.at(oldEnd);
        if (newEnd > newStart) result.textStyles.append({newStart, newEnd - newStart, style.style});
    }
    return result;
}

static AppIcon::Mode iconMode(const Appearance &a)
{
    switch (a.appIcon) {
    case Appearance::IconLight: return AppIcon::Mode::Light;
    case Appearance::IconDark: return AppIcon::Mode::Dark;
    default: return AppIcon::Mode::FollowTheme;
    }
}

// Composer controls use painted vector icons instead of Unicode emoji. The latter
// depend on an emoji font being installed by the host, which is not guaranteed on
// minimal Linux installations or in an AppImage. These icons are painted from the
// active palette every time Qt requests them, so they remain visible and theme-aware.
namespace {
class ComposerIconEngine final : public QIconEngine
{
public:
    enum class Kind { Emoji, Microphone };

    explicit ComposerIconEngine(Kind kind) : m_kind(kind) {}
    QIconEngine *clone() const override { return new ComposerIconEngine(m_kind); }

    void paint(QPainter *p, const QRect &rect, QIcon::Mode mode, QIcon::State) override
    {
        const QPalette::ColorGroup group = mode == QIcon::Disabled
            ? QPalette::Disabled : QPalette::Active;
        const QColor color = QGuiApplication::palette().color(group, QPalette::ButtonText);
        const qreal side = qMin(rect.width(), rect.height());
        const QPointF c = QRectF(rect).center();

        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        p->setPen(QPen(color, side * 0.075, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->setBrush(Qt::NoBrush);

        if (m_kind == Kind::Emoji) {
            const QRectF face(c.x() - side * 0.35, c.y() - side * 0.35,
                              side * 0.70, side * 0.70);
            p->drawEllipse(face);

            p->setPen(Qt::NoPen);
            p->setBrush(color);
            const qreal eyeRadius = side * 0.035;
            p->drawEllipse(QPointF(c.x() - side * 0.13, c.y() - side * 0.09),
                           eyeRadius, eyeRadius);
            p->drawEllipse(QPointF(c.x() + side * 0.13, c.y() - side * 0.09),
                           eyeRadius, eyeRadius);

            p->setPen(QPen(color, side * 0.075, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p->setBrush(Qt::NoBrush);
            QPainterPath smile;
            smile.moveTo(c.x() - side * 0.17, c.y() + side * 0.08);
            smile.cubicTo(c.x() - side * 0.09, c.y() + side * 0.25,
                          c.x() + side * 0.09, c.y() + side * 0.25,
                          c.x() + side * 0.17, c.y() + side * 0.08);
            p->drawPath(smile);
        } else {
            const QRectF capsule(c.x() - side * 0.16, c.y() - side * 0.39,
                                 side * 0.32, side * 0.56);
            p->drawRoundedRect(capsule, side * 0.16, side * 0.16);
            p->drawLine(QPointF(c.x() - side * 0.075, c.y() - side * 0.20),
                        QPointF(c.x() + side * 0.075, c.y() - side * 0.20));
            p->drawLine(QPointF(c.x() - side * 0.075, c.y() - side * 0.07),
                        QPointF(c.x() + side * 0.075, c.y() - side * 0.07));

            QPainterPath stand;
            stand.moveTo(c.x() - side * 0.31, c.y() - side * 0.01);
            stand.cubicTo(c.x() - side * 0.31, c.y() + side * 0.27,
                          c.x() - side * 0.14, c.y() + side * 0.39,
                          c.x(), c.y() + side * 0.39);
            stand.cubicTo(c.x() + side * 0.14, c.y() + side * 0.39,
                          c.x() + side * 0.31, c.y() + side * 0.27,
                          c.x() + side * 0.31, c.y() - side * 0.01);
            p->drawPath(stand);
            p->drawLine(QPointF(c.x(), c.y() + side * 0.39),
                        QPointF(c.x(), c.y() + side * 0.49));
            p->drawLine(QPointF(c.x() - side * 0.16, c.y() + side * 0.49),
                        QPointF(c.x() + side * 0.16, c.y() + side * 0.49));
        }

        p->restore();
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        QPixmap pm(size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        paint(&p, QRect(QPoint(0, 0), size), mode, state);
        return pm;
    }

private:
    Kind m_kind;
};

// Bold "+" for the attach button, drawn as two round-capped strokes like in Signal Desktop
// (the "+" glyph of the UI font is too thin). Painted with the current application palette
// each time it is drawn, so it follows theme changes and the disabled state.
class PlusIconEngine : public QIconEngine
{
public:
    QIconEngine *clone() const override { return new PlusIconEngine; }

    void paint(QPainter *p, const QRect &rect, QIcon::Mode mode, QIcon::State) override
    {
        const QColor color = QGuiApplication::palette().color(
            mode == QIcon::Disabled ? QPalette::Disabled : QPalette::Active, QPalette::ButtonText);
        const qreal side = qMin(rect.width(), rect.height());
        const qreal arm = side * 0.30; // half the length of each stroke
        const QPointF c = QRectF(rect).center();

        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        p->setPen(QPen(color, side * 0.09, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(QPointF(c.x() - arm, c.y()), QPointF(c.x() + arm, c.y()));
        p->drawLine(QPointF(c.x(), c.y() - arm), QPointF(c.x(), c.y() + arm));
        p->restore();
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        QPixmap pm(size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        paint(&p, QRect(QPoint(0, 0), size), mode, state);
        return pm;
    }
};
} // namespace

namespace {

// The backend that owns a chat or an account registry entry. Unknown ids fall
// back to Signal, like the account registry did before more backends existed.
Backends::Kind backendKind(const QString &id)
{
    Backends::Kind kind = Backends::Kind::Signal;
    Backends::fromId(id, &kind);
    return kind;
}

// IRC, XMPP and Telegram are plain-text backends in Corvus: edits, receipts and
// the other Signal/Matrix features are not offered for them. Telegram still has
// attachments, groups and profiles; secret chats are not supported.
bool isPlainTextBackend(Backends::Kind kind)
{
    return kind == Backends::Kind::Irc || kind == Backends::Kind::Xmpp || kind == Backends::Kind::Telegram;
}

// Protocols whose backend can send typing notifications. IRC and XMPP have none.
bool supportsTyping(Backends::Kind kind)
{
    return kind == Backends::Kind::Signal || kind == Backends::Kind::Matrix ||
           kind == Backends::Kind::Telegram;
}

// Protocols whose backend can show the profile of a contact or group member.
// IRC has no profile card (WHOIS stays in the member list menu).
bool supportsContactProfile(Backends::Kind kind)
{
    return kind == Backends::Kind::Signal || kind == Backends::Kind::Matrix ||
           kind == Backends::Kind::Telegram || kind == Backends::Kind::Xmpp;
}

// IRC cannot send files. XMPP supports attachments (XEP-0363, XEP-0447 and
// OMEMO or confirmed plaintext).
bool supportsAttachments(Backends::Kind kind)
{
    return kind != Backends::Kind::Irc;
}

// GIFs are sent as attachments: Signal, Matrix and Telegram can do that.
// IRC cannot send files and XMPP stays plain text in Corvus.
bool supportsGifs(Backends::Kind kind)
{
    return kind == Backends::Kind::Signal || kind == Backends::Kind::Matrix ||
           kind == Backends::Kind::Telegram;
}

// Per-account switch: the user never wants unencrypted XMPP messages.
QString xmppPlaintextBlockedKey(const QString &accountId)
{
    return QStringLiteral("backend/xmpp/") + QString::fromLatin1(QUrl::toPercentEncoding(accountId)) +
           QStringLiteral("/noPlaintext");
}

} // namespace

MainWindow::MainWindow()
{
    m_readSyncTimer.setSingleShot(true);
    connect(&m_readSyncTimer, &QTimer::timeout, this, [this] {
        const QString key = m_readSyncScheduledKey;
        m_readSyncScheduledKey.clear();
        flushPendingReadSyncs(key);
        if (key != m_current) schedulePendingReadSyncs(m_current);
    });

    setWindowTitle(QStringLiteral("Corvus"));
    resize(1020, 680);
    setAcceptDrops(true);

    auto *split = new QSplitter(this);
    auto *leftPane = new QWidget;
    auto *leftLayout = new QVBoxLayout(leftPane);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(4);
    // Contact management: live search over the chats and the address book. The field
    // stays hidden until it is asked for: the File menu entry ("Search chats …", Ctrl+K)
    // reveals it, pressing Ctrl+K again or Esc hides it and resets the filter.
    m_contactSearch = new QLineEdit(leftPane);
    m_contactSearch->setObjectName(QStringLiteral("contactSearch"));
    m_contactSearch->setPlaceholderText(tr("Search chats and contacts"));
    m_contactSearch->setClearButtonEnabled(true);
    m_contactSearch->setVisible(false); // hidden until asked for
    leftLayout->addWidget(m_contactSearch);
    m_contactSearch->installEventFilter(this); // Esc closes the field again
    m_accountFilter = new QComboBox(leftPane);
    m_accountFilter->setObjectName(QStringLiteral("accountFilter"));
    m_accountFilter->setToolTip(tr("Show the chats of one account"));
    leftLayout->addWidget(m_accountFilter);
    connect(m_accountFilter, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        refreshList();
    });
    m_list = new QListWidget;
    m_list->setObjectName(QStringLiteral("conversationList")); // tests look the list up by name
    m_list->setMinimumWidth(240);
    m_list->setIconSize(QSize(32, 32));
    m_list->setItemDelegate(new ChatListDelegate(m_list));
    leftLayout->addWidget(m_list, 1);
    connect(m_contactSearch, &QLineEdit::textChanged, this, [this] { refreshList(); });
    split->addWidget(leftPane);
#ifdef Q_OS_MACOS
    // Sidebar like a macOS source list: no frame, no focus ring, hairline divider.
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setAttribute(Qt::WA_MacShowFocusRect, false);
    split->setHandleWidth(1);
#endif

    auto *right = new QWidget;
    auto *rightLayout = new QHBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(0);
    auto *chatColumn = new QWidget(right);
    auto *v = new QVBoxLayout(chatColumn);
    m_title = new QLabel(tr("No conversation selected"));
    // Profile and group names come from the network: never interpret them as rich text.
    m_title->setTextFormat(Qt::PlainText);
    QFont f = m_title->font();
    f.setBold(true);
    f.setPointSize(f.pointSize() + 2);
    m_title->setFont(f);
    auto *titleRow = new QHBoxLayout;
    titleRow->addWidget(m_title, 1);
    m_typingLabel = new QLabel(right);
    m_typingLabel->setObjectName(QStringLiteral("typingIndicator"));
    // Keep the peer typing status on its own line. In the title row the expanding
    // conversation title can consume the available width and make this label
    // effectively invisible in narrow windows or with long contact names.
    m_typingLabel->setStyleSheet(QStringLiteral(
        "color: palette(text); font-size: 0.9em; font-style: italic; padding: 1px 0;"));
    m_typingLabel->setTextFormat(Qt::PlainText);
    m_typingLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_typingLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    m_typingLabel->setMinimumHeight(m_typingLabel->fontMetrics().height() + 4);
    m_typingLabel->setMinimumWidth(0);
    m_typingLabel->hide();
    auto *findMessages = new QToolButton(right);
    findMessages->setObjectName(QStringLiteral("openMessageSearch"));
    findMessages->setText(tr("Search"));
    findMessages->setToolTip(tr("Search this conversation (Ctrl+F)"));
    findMessages->setAccessibleName(tr("Search this conversation"));
    titleRow->addWidget(findMessages);
    m_memberToggle = new QToolButton(right);
    m_memberToggle->setObjectName(QStringLiteral("toggleMemberList"));
    m_memberToggle->setText(tr("Members"));
    m_memberToggle->setToolTip(tr("Show or hide the member list"));
    m_memberToggle->setAccessibleName(tr("Show or hide the member list"));
    m_memberToggle->setCheckable(true);
    m_memberToggle->hide();
    titleRow->addWidget(m_memberToggle);
    v->addLayout(titleRow);

    // "Safety number changed" warning above the chat (shown by updateSafetyBar()).
    m_safetyBar = new QWidget;
    m_safetyBar->setObjectName(QStringLiteral("safetyChangedBar"));
    m_safetyBar->setStyleSheet(QStringLiteral(
        "#safetyChangedBar { background: #fff3cd; border: 1px solid #e0c36a; border-radius: 4px; }"
        "#safetyChangedBar QLabel { color: #664d03; }"));
    {
        auto *l = new QHBoxLayout(m_safetyBar);
        l->setContentsMargins(8, 6, 8, 6);
        m_safetyLabel = new QLabel;
        m_safetyLabel->setTextFormat(Qt::PlainText);
        m_safetyLabel->setWordWrap(true);
        m_safetyLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        l->addWidget(m_safetyLabel, 1);
        auto *verifyBtn = new QPushButton(tr("Verify …"));
        verifyBtn->setObjectName(QStringLiteral("safetyVerifyButton"));
        connect(verifyBtn, &QPushButton::clicked, this, [this] { showSafetyNumber(m_current); });
        l->addWidget(verifyBtn);
        auto *dismissBtn = new QToolButton;
        dismissBtn->setObjectName(QStringLiteral("safetyDismissButton"));
        dismissBtn->setText(QStringLiteral("✕"));
        dismissBtn->setToolTip(tr("Dismiss"));
        connect(dismissBtn, &QToolButton::clicked, this, [this] { dismissSafetyChange(m_current); });
        l->addWidget(dismissBtn);
    }
    m_safetyBar->hide();
    v->addWidget(m_safetyBar);

    // A Matrix invitation opens as a chat with the invitation and two buttons.
    m_matrixInviteBar = new QWidget;
    m_matrixInviteBar->setObjectName(QStringLiteral("matrixInviteBar"));
    m_matrixInviteBar->setStyleSheet(QStringLiteral(
        "#matrixInviteBar { background: palette(window); border: 1px solid palette(mid); border-radius: 4px; }"
        "#matrixInviteBar QLabel { color: palette(window-text); }"));
    {
        auto *lay = new QVBoxLayout(m_matrixInviteBar);
        lay->setContentsMargins(8, 6, 8, 6);
        auto *row = new QHBoxLayout;
        m_matrixInviteLabel = new QLabel;
        m_matrixInviteLabel->setObjectName(QStringLiteral("matrixInviteLabel"));
        m_matrixInviteLabel->setTextFormat(Qt::PlainText);
        m_matrixInviteLabel->setWordWrap(true);
        m_matrixInviteLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        row->addWidget(m_matrixInviteLabel, 1);
        m_matrixInviteAccept = new QPushButton(tr("Accept"));
        m_matrixInviteAccept->setObjectName(QStringLiteral("matrixInviteAccept"));
        connect(m_matrixInviteAccept, &QPushButton::clicked, this,
                [this] { acceptMatrixInvite(m_current); });
        row->addWidget(m_matrixInviteAccept);
        m_matrixInviteDecline = new QPushButton(tr("Decline"));
        m_matrixInviteDecline->setObjectName(QStringLiteral("matrixInviteDecline"));
        connect(m_matrixInviteDecline, &QPushButton::clicked, this,
                [this] { declineMatrixInvite(m_current); });
        row->addWidget(m_matrixInviteDecline);
        lay->addLayout(row);
        m_matrixInviteStatus = new QLabel;
        m_matrixInviteStatus->setObjectName(QStringLiteral("matrixInviteStatus"));
        m_matrixInviteStatus->setTextFormat(Qt::PlainText);
        m_matrixInviteStatus->setWordWrap(true);
        m_matrixInviteStatus->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_matrixInviteStatus->hide();
        lay->addWidget(m_matrixInviteStatus);
    }
    m_matrixInviteBar->hide();
    v->addWidget(m_matrixInviteBar);

    m_view = new ChatView;
    m_view->installEventFilter(this);
    m_view->setNameResolver([this](const QString &k) { return displayName(k); });
    m_view->setAvatarResolver([this](const QString &key, const QString &name) { return memberAvatar(key, name); });
    m_appearance = Appearance::load(palette());
    m_view->setAppearance(m_appearance);
    v->addWidget(m_view, 1);
    // main() set the application icon before the icon choice was known
    AppIcon::setMode(iconMode(m_appearance));
    QApplication::setWindowIcon(AppIcon::app());

    // reply / attachment bars above the input
    auto makeBar = [&](QLabel *&label, std::function<void()> onClose) {
        auto *bar = new QWidget;
        auto *l = new QHBoxLayout(bar);
        l->setContentsMargins(4, 0, 4, 0);
        label = new QLabel;
        label->setTextFormat(Qt::PlainText);
        // Ignored: the label's text width must not count towards the window's minimum width,
        // otherwise showing a long reply / edit / file bar makes a small window grow by itself.
        label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        label->setMinimumWidth(0);
        l->addWidget(label, 1);
        auto *x = new QToolButton;
        x->setText(QStringLiteral("✕"));
        x->setAutoRaise(true);
        connect(x, &QToolButton::clicked, this, [onClose] { onClose(); });
        l->addWidget(x);
        bar->hide();
        v->addWidget(bar);
        return bar;
    };
    m_editBar = makeBar(m_editLabel, [this] { cancelEdit(); });
    m_replyBar = makeBar(m_replyLabel, [this] {
        m_replyQuote = Quote();
        updateReplyBar();
    });
    m_attachBar = makeBar(m_attachLabel, [this] {
        for (const QString &f : std::as_const(m_pendingFiles)) {
            const QString abs = QFileInfo(f).absoluteFilePath();
            if (m_voiceFiles.remove(abs)) QFile::remove(abs); // a discarded recording is deleted
        }
        m_pendingFiles.clear();
        m_pendingGifAnalyticsUrl.clear();
        if (m_viewOnceBtn) m_viewOnceBtn->setChecked(false);
        updateAttachBar();
    });
    m_attachThumb = new QLabel;
    m_attachThumb->setFixedSize(44, 44);
    m_attachThumb->setAlignment(Qt::AlignCenter);
    m_attachThumb->hide();
    static_cast<QHBoxLayout *>(m_attachBar->layout())->insertWidget(0, m_attachThumb);

    m_linkPreviewBar = new QWidget;
    m_linkPreviewBar->setObjectName(QStringLiteral("linkPreviewBar"));
    auto *previewBarLayout = new QHBoxLayout(m_linkPreviewBar);
    previewBarLayout->setContentsMargins(8, 6, 4, 6);
    previewBarLayout->setSpacing(8);
    m_linkPreviewImageLabel = new QLabel;
    m_linkPreviewImageLabel->setFixedSize(64, 56);
    m_linkPreviewImageLabel->setAlignment(Qt::AlignCenter);
    previewBarLayout->addWidget(m_linkPreviewImageLabel);
    auto *previewTextLayout = new QVBoxLayout;
    previewTextLayout->setContentsMargins(0, 0, 0, 0);
    previewTextLayout->setSpacing(1);
    m_linkPreviewTitleLabel = new QLabel;
    m_linkPreviewTitleLabel->setObjectName(QStringLiteral("linkPreviewTitle"));
    m_linkPreviewTitleLabel->setTextFormat(Qt::PlainText);
    m_linkPreviewTitleLabel->setStyleSheet(QStringLiteral("font-weight: 600;"));
    m_linkPreviewTitleLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_linkPreviewDescriptionLabel = new QLabel;
    m_linkPreviewDescriptionLabel->setObjectName(QStringLiteral("linkPreviewDescription"));
    m_linkPreviewDescriptionLabel->setTextFormat(Qt::PlainText);
    m_linkPreviewDescriptionLabel->setWordWrap(true);
    m_linkPreviewDescriptionLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_linkPreviewUrlLabel = new QLabel;
    m_linkPreviewUrlLabel->setObjectName(QStringLiteral("linkPreviewUrl"));
    m_linkPreviewUrlLabel->setTextFormat(Qt::PlainText);
    m_linkPreviewUrlLabel->setStyleSheet(QStringLiteral("color: palette(mid); font-size: 11px;"));
    previewTextLayout->addWidget(m_linkPreviewTitleLabel);
    previewTextLayout->addWidget(m_linkPreviewDescriptionLabel);
    previewTextLayout->addWidget(m_linkPreviewUrlLabel);
    previewBarLayout->addLayout(previewTextLayout, 1);
    m_linkPreviewCloseButton = new QToolButton;
    m_linkPreviewCloseButton->setText(QStringLiteral("✕"));
    m_linkPreviewCloseButton->setToolTip(tr("Remove link preview"));
    m_linkPreviewCloseButton->setAccessibleName(tr("Remove link preview"));
    m_linkPreviewCloseButton->setAutoRaise(true);
    previewBarLayout->addWidget(m_linkPreviewCloseButton, 0, Qt::AlignTop);
    m_linkPreviewBar->hide();
    v->addWidget(m_linkPreviewBar);
    connect(m_linkPreviewCloseButton, &QToolButton::clicked, this, [this] {
        m_dismissedPreviewUrl = m_draftLinkPreview.url.isEmpty() ? m_previewRequestedUrl : m_draftLinkPreview.url;
        ++m_linkPreviewGeneration;
        if (m_linkPreviewReply) { m_linkPreviewReply->abort(); m_linkPreviewReply = nullptr; }
        if (m_linkPreviewImageReply) { m_linkPreviewImageReply->abort(); m_linkPreviewImageReply = nullptr; }
        m_linkPreviewLoading = false;
        m_draftLinkPreview = LinkPreview();
        refreshLinkPreviewBar();
        finishPendingLinkPreviewSend();
    });

    auto *h = new QHBoxLayout;
    m_attachBtn = new QToolButton;
    m_attachBtn->setIcon(QIcon(new PlusIconEngine));
    m_attachBtn->setIconSize(QSize(24, 24));
    m_attachBtn->setToolTip(tr("Add photos & videos, files, contacts or polls"));
    m_attachBtn->setAccessibleName(tr("Add attachments"));
    m_attachBtn->setFixedSize(40, 40);
    m_viewOnceBtn = new QToolButton;
    m_viewOnceBtn->setText(QStringLiteral("1×"));
    m_viewOnceBtn->setCheckable(true);
    m_viewOnceBtn->setToolTip(tr("Send one photo that can be viewed once"));
    m_viewOnceBtn->setAccessibleName(tr("View Once"));
    m_viewOnceBtn->setFixedSize(40, 40);
    m_viewOnceBtn->setEnabled(false);
    m_viewOnceBtn->hide(); // Shown only while an eligible image is staged in the composer.
    m_viewOnceBtn->setStyleSheet(QStringLiteral("QToolButton:checked { background: palette(highlight); color: palette(highlighted-text); border-radius: 8px; }"));
    m_micBtn = new QToolButton;
    m_micBtn->setObjectName(QStringLiteral("voiceButton"));
    m_micBtn->setIcon(QIcon(new ComposerIconEngine(ComposerIconEngine::Kind::Microphone)));
    m_micBtn->setIconSize(QSize(24, 24));
    m_micBtn->setToolTip(tr("Record a voice message"));
    m_micBtn->setAccessibleName(tr("Record a voice message"));
    m_micBtn->setFixedSize(40, 40);
    m_emojiBtn = new QToolButton;
    m_emojiBtn->setObjectName(QStringLiteral("emojiButton"));
    m_emojiBtn->setIcon(QIcon(new ComposerIconEngine(ComposerIconEngine::Kind::Emoji)));
    m_emojiBtn->setIconSize(QSize(24, 24));
    m_emojiBtn->setToolTip(tr("Emoji, GIFs and stickers"));
    m_emojiBtn->setAccessibleName(tr("Emoji, GIFs and stickers"));
    m_emojiBtn->setFixedSize(40, 40);
#ifdef Q_OS_MACOS
    // Flat, borderless buttons next to the input field, as in Messages.
    for (QToolButton *b : {m_attachBtn, m_emojiBtn, m_micBtn, m_viewOnceBtn})
        b->setAutoRaise(true);
#endif
    m_input = new MessageInput;
    m_input->setPlaceholderText(tr("Write a message …"));

    // Spell checking: the choices of the context menu are stored like the ones in the settings.
    m_spell = new SpellChecker(this);
    m_spell->setLanguage(m_appearance.spellLanguage);
    m_input->setSpellChecker(m_spell);
    m_input->setSpellCheckEnabled(m_appearance.spellCheck);
    connect(m_input, &MessageInput::spellCheckEnableRequested, this, [this](bool enable) {
        Appearance ap = m_appearance;
        ap.spellCheck = enable;
        applyAppearance(ap);
    });
    connect(m_input, &MessageInput::spellLanguageRequested, this, [this](const QString &code) {
        Appearance ap = m_appearance;
        ap.spellLanguage = code;
        applyAppearance(ap);
    });

    // A non-activating popup keeps keyboard focus in the composer while offering
    // native Signal-style @mentions for the members of the open group.
    m_mentionPopup = new QFrame(right);
    m_mentionPopup->setObjectName(QStringLiteral("mentionSuggestionPopup"));
    m_mentionPopup->setAttribute(Qt::WA_ShowWithoutActivating);
    m_mentionPopup->setFocusPolicy(Qt::NoFocus);
    m_mentionPopup->setFrameShape(QFrame::StyledPanel);
    auto *mentionPopupLayout = new QVBoxLayout(m_mentionPopup);
    mentionPopupLayout->setContentsMargins(4, 4, 4, 4);
    mentionPopupLayout->setSpacing(0);
    m_mentionList = new QListWidget(m_mentionPopup);
    m_mentionList->setObjectName(QStringLiteral("mentionSuggestionList"));
    m_mentionList->setFocusPolicy(Qt::NoFocus);
    m_mentionList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_mentionList->setIconSize(QSize(32, 32));
    m_mentionList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_mentionList->setMaximumHeight(200);
    mentionPopupLayout->addWidget(m_mentionList);
    m_mentionPopup->hide();
    connect(m_mentionList, &QListWidget::itemClicked, this, &MainWindow::acceptMention);
    // Floating "popout" handle: it hovers centered above the message field,
    // overlapping the chat view, and is only shown while the mouse is over the field or over
    // the spot where the handle sits (see positionExpandButton()).
    // It is a child of the right-hand panel (not part of any layout) and is
    // positioned in positionExpandButton().
    m_expandInputBtn = new QToolButton(right);
    m_expandInputBtn->setObjectName(QStringLiteral("expandInputButton"));
    m_expandInputBtn->setText(QStringLiteral("⌃"));
    m_expandInputBtn->setToolTip(tr("Expand message field"));
    m_expandInputBtn->setAccessibleName(tr("Expand message field"));
    m_expandInputBtn->setFocusPolicy(Qt::NoFocus); // clicking must not steal focus from the field
    m_expandInputBtn->setCursor(Qt::PointingHandCursor);
    m_expandInputBtn->setFixedSize(40, 20);
    m_expandInputBtn->setStyleSheet(QStringLiteral(
        "QToolButton { background: palette(window); color: palette(window-text);"
        " border: 1px solid palette(mid); border-radius: 10px; padding: 0px; margin: 0px; font-size: 14px; }"
        "QToolButton:hover { background: palette(button); }"
        "QToolButton:disabled { color: palette(mid); }"));
    m_expandInputBtn->hide();

    m_sendBtn = new QPushButton(tr("Send"));
    m_sendBtn->setFixedHeight(40);
    m_sendBtn->setVisible(m_appearance.alwaysShowSend); // otherwise shown while the field is expanded

    h->addWidget(m_emojiBtn);
    h->addWidget(m_input, 1);
    h->addWidget(m_sendBtn);
    // The voice recording button sits to the LEFT of the add-attachments (+) button.
    h->addWidget(m_micBtn);
    h->addWidget(m_attachBtn);
    h->addWidget(m_viewOnceBtn);

    // Shown instead of the message field while a voice message is being recorded.
    m_recordBar = new QWidget;
    m_recordBar->setObjectName(QStringLiteral("recordBar"));
    {
        auto *rl = new QHBoxLayout(m_recordBar);
        rl->setContentsMargins(4, 0, 4, 0);
        m_recordDot = new QLabel(QStringLiteral("●"));
        m_recordDot->setStyleSheet(QStringLiteral("color: #c0392b;"));
        m_recordTime = new QLabel(QStringLiteral("0:00"));
        m_recordTime->setObjectName(QStringLiteral("recordTime"));
        auto *hint = new QLabel(tr("Recording a voice message …"));
        hint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        hint->setMinimumWidth(0);
        rl->addWidget(m_recordDot);
        rl->addWidget(m_recordTime);
        rl->addWidget(hint, 1);
        auto *discard = new QPushButton(tr("Discard"));
        discard->setObjectName(QStringLiteral("recordCancelButton"));
        auto *stop = new QPushButton(tr("Stop"));
        stop->setObjectName(QStringLiteral("recordStopButton"));
        stop->setToolTip(tr("Stop and attach the recording to the message. You can add text before sending."));
        auto *send = new QPushButton(tr("Send"));
        send->setObjectName(QStringLiteral("recordSendButton"));
        rl->addWidget(discard);
        rl->addWidget(stop);
        rl->addWidget(send);
        connect(discard, &QPushButton::clicked, this, &MainWindow::cancelVoiceRecording);
        connect(stop, &QPushButton::clicked, this, [this] { stopVoiceRecording(false); });
        connect(send, &QPushButton::clicked, this, [this] { stopVoiceRecording(true); });
        m_recordBar->hide();
    }
    m_recordBlink = new QTimer(this);
    m_recordBlink->setInterval(600);
    connect(m_recordBlink, &QTimer::timeout, this, [this] {
        const bool on = m_recordDot->property("blinkOff").toBool();
        m_recordDot->setProperty("blinkOff", !on);
        m_recordDot->setStyleSheet(on ? QStringLiteral("color: #c0392b;") : QStringLiteral("color: transparent;"));
    });
    m_recorder = VoiceRecording::create(this);
    connect(m_recorder, &VoiceRecorder::durationChanged, this,
            [this](qint64 ms) { m_recordTime->setText(VoiceRecording::durationText(ms)); });
    connect(m_recorder, &VoiceRecorder::finished, this, &MainWindow::onVoiceRecorded);
    connect(m_recorder, &VoiceRecorder::failed, this, [this](const QString &error) {
        updateRecordingUi();
        m_recordKey.clear();
        m_recordSendWhenDone = false;
        QMessageBox::warning(this, tr("Voice message"), tr("The recording failed: %1").arg(error));
    });
    connect(m_micBtn, &QToolButton::clicked, this, &MainWindow::startVoiceRecording);

    m_searchBar = new QWidget(right);
    auto *searchLayout = new QHBoxLayout(m_searchBar);
    searchLayout->setContentsMargins(0, 0, 0, 0);
    m_searchEdit = new QLineEdit(m_searchBar);
    m_searchEdit->setObjectName(QStringLiteral("messageSearchInput"));
    m_searchEdit->setPlaceholderText(tr("Search this conversation"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->installEventFilter(this);
    searchLayout->addWidget(m_searchEdit, 1);
    m_searchCount = new QLabel(m_searchBar);
    m_searchCount->setObjectName(QStringLiteral("messageSearchCount"));
    m_searchCount->setMinimumWidth(48);
    m_searchCount->setAlignment(Qt::AlignCenter);
    searchLayout->addWidget(m_searchCount);
    auto *previousMatch = new QToolButton(m_searchBar);
    previousMatch->setText(QStringLiteral("↑"));
    previousMatch->setToolTip(tr("Previous match"));
    previousMatch->setAccessibleName(tr("Previous match"));
    searchLayout->addWidget(previousMatch);
    auto *nextMatch = new QToolButton(m_searchBar);
    nextMatch->setText(QStringLiteral("↓"));
    nextMatch->setToolTip(tr("Next match"));
    nextMatch->setAccessibleName(tr("Next match"));
    searchLayout->addWidget(nextMatch);
    auto *closeSearch = new QToolButton(m_searchBar);
    closeSearch->setText(QStringLiteral("×"));
    closeSearch->setToolTip(tr("Close search"));
    closeSearch->setAccessibleName(tr("Close search"));
    searchLayout->addWidget(closeSearch);
    m_searchBar->hide();
    v->insertWidget(1, m_searchBar);
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this] { updateMessageSearch(true); });
    connect(m_searchEdit, &QLineEdit::returnPressed, this, [this] { navigateMessageSearch(false); });
    connect(previousMatch, &QToolButton::clicked, this, [this] { navigateMessageSearch(true); });
    connect(nextMatch, &QToolButton::clicked, this, [this] { navigateMessageSearch(false); });
    connect(closeSearch, &QToolButton::clicked, this, &MainWindow::closeMessageSearch);
    connect(findMessages, &QToolButton::clicked, this, &MainWindow::openMessageSearch);
    connect(m_memberToggle, &QToolButton::clicked, this, &MainWindow::toggleMemberList);
    m_input->installEventFilter(this);
    right->installEventFilter(this);
    v->addWidget(m_recordBar);
    // Signal Desktop places the typing status directly above the composer, so it
    // remains visible without competing with the conversation title or actions.
    v->addWidget(m_typingLabel, 0, Qt::AlignLeft);
    v->addLayout(h);
    rightLayout->addWidget(chatColumn, 1);

    // Optional member sidebar on the right side of the chat, toggled from the
    // title row next to the message search button.
    m_memberPanel = new QWidget(right);
    m_memberPanel->setObjectName(QStringLiteral("memberListPanel"));
    m_memberPanel->setMinimumWidth(180);
    m_memberPanel->setMaximumWidth(260);
    m_memberPanel->setStyleSheet(QStringLiteral(
        "#memberListPanel { border-left: 1px solid palette(mid); }"));
    auto *memberLayout = new QVBoxLayout(m_memberPanel);
    memberLayout->setContentsMargins(8, 6, 6, 6);
    memberLayout->setSpacing(4);
    auto *memberTitle = new QLabel(tr("Members"), m_memberPanel);
    memberTitle->setObjectName(QStringLiteral("memberListTitle"));
    QFont memberFont = memberTitle->font();
    memberFont.setBold(true);
    memberTitle->setFont(memberFont);
    memberLayout->addWidget(memberTitle);
    m_memberList = new QListWidget(m_memberPanel);
    m_memberList->setObjectName(QStringLiteral("memberList"));
    m_memberList->setUniformItemSizes(true);
    m_memberList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_memberList, &QListWidget::customContextMenuRequested, this,
            &MainWindow::showMemberListMenu);
    memberLayout->addWidget(m_memberList, 1);
    m_memberPanel->hide();
    rightLayout->addWidget(m_memberPanel);
    split->addWidget(right);
    split->setStretchFactor(1, 1);
    setCentralWidget(split);

    m_picker = new EmojiPicker(this);
    m_picker->setSignalCli(&cliFor(Backends::Kind::Signal));


    // Menus. Everything in the first menu is about chats, and both backends have their
    // own entry wherever the answer differs (a phone number, a Matrix user id).
    QMenu *chat = menuBar()->addMenu(tr("&Chat"));
    m_newConversationMenu = chat->addMenu(tr("New conversation"));
    m_newConversationMenu->setObjectName(QStringLiteral("chatNewConversationMenu"));
    m_newGroupMenu = chat->addMenu(tr("New group"));
    m_newGroupMenu->setObjectName(QStringLiteral("chatNewGroupMenu"));
    m_joinGroupMenu = chat->addMenu(tr("Join group"));
    m_joinGroupMenu->setObjectName(QStringLiteral("chatJoinGroupMenu"));
    // A switch, not a one-way door: the entry (and Ctrl+K) hides the field again when
    // it is already visible, so no second control is needed to get rid of it.
    m_contactSearchAction =
        chat->addAction(tr("Search chats …"), QKeySequence(Qt::CTRL | Qt::Key_K), this, &MainWindow::toggleContactSearch);
    m_invitesAction = chat->addAction(tr("Group invitations …"), this, &MainWindow::openGroupInvitations);
    m_invitesAction->setEnabled(false);
    updateChatMenuActions();
    chat->addAction(tr("Reconnect"), QKeySequence(Qt::CTRL | Qt::Key_R), this, &MainWindow::reconnect);
    chat->addSeparator();
    chat->addAction(tr("Quit"), QKeySequence::Quit, this, &MainWindow::quitApplication);

    // One entry per backend that is switched on and installed. The list is built
    // again on every change, so a backend that is missing does not appear at all.
    m_accountsMenu = menuBar()->addMenu(tr("&Accounts"));
    refreshAccountsMenu();

    QMenu *settings = menuBar()->addMenu(tr("&Settings"));
    settings->addAction(tr("Configure Corvus …"), QKeySequence::Preferences, this, [this] { openSettings(); });

    QMenu *help = menuBar()->addMenu(tr("&Help"));
    // Flatpak ships corvus-cli together with Corvus; it is updated through Flatpak.
    if (qEnvironmentVariableIsEmpty("FLATPAK_ID"))
        help->addAction(tr("Check for backend update"), this, [this] { checkForUpdates(); });
    help->addAction(tr("About"), this, &MainWindow::showAbout);

    for (int index = 0; index < 9; ++index) {
        auto *action = new QAction(this);
        action->setShortcut(QKeySequence(Qt::CTRL | (Qt::Key_1 + index)));
        action->setShortcutContext(Qt::WindowShortcut);
        addAction(action);
        connect(action, &QAction::triggered, this, [this, index] {
            int conversationIndex = 0;
            for (int row = 0; row < m_list->count(); ++row) {
                QListWidgetItem *item = m_list->item(row);
                const QString key = item->data(Qt::UserRole).toString();
                if (isSpecialKey(key)) continue;
                if (conversationIndex++ == index) {
                    m_list->setCurrentItem(item);
                    return;
                }
            }
        });
    }

    // Ctrl+Up / Ctrl+Down: previous / next conversation in the list
    for (const int delta : {-1, 1}) {
        auto *action = new QAction(this);
        action->setShortcut(QKeySequence(Qt::CTRL | (delta < 0 ? Qt::Key_Up : Qt::Key_Down)));
        action->setShortcutContext(Qt::WindowShortcut);
        addAction(action);
        connect(action, &QAction::triggered, this, [this, delta] { stepConversation(delta); });
    }

    // List: selection, folder navigation, context menu
    connect(m_list, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem *cur, QListWidgetItem *) { onSelectionChanged(cur); });
    connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem *it) {
        const QString key = it->data(Qt::UserRole).toString();
        if (key == kInvitesKey) {
            openGroupInvitations();
        } else if (key == kRequestsKey) {
            openMessageRequests();
        } else if (key == kFolderKey || key == kBackKey) {
            m_showArchived = (key == kFolderKey);
            refreshList();
        } else if (key.startsWith(kContactPrefix)) {
            // An address book hit: start the conversation with that contact.
            const QString target = key.mid(kContactPrefix.size());
            conv(target); // create the chat (title comes from the address book)
            m_showArchived = false;
            switchConversation(target);
            m_convs.setField(target, QStringLiteral("unread"), 0);
            refreshList();
            showConversation();
            focusComposer();
        }
    });
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_list, &QListWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QListWidgetItem *it = m_list->itemAt(pos);
        if (!it) return;
        const QString key = it->data(Qt::UserRole).toString();
        if (!m_convs.contains(key)) return;
        QMenu menu(this);
        const Conversation conversation = m_convs.value(key);
        const bool selfChat = isNoteToSelf(key);
        menu.addAction(tr("Media gallery …"), this, [this, key] { openMediaGallery(key); });
        // Each backend has its own settings dialog: the Signal one has members,
        // permissions and the invite link, the Matrix one name, topic, members and
        // leaving the room. A Matrix direct chat is a room too, so it gets the
        // same dialog and not only a group chat.
        if ((conversation.isGroup || Backends::kindOfConversation(key) == Backends::Kind::Matrix) &&
            Backends::kindOfConversation(key) != Backends::Kind::Xmpp &&
            Backends::kindOfConversation(key) != Backends::Kind::Telegram)
            menu.addAction(tr("Group settings …"), this, [this, key] { openGroupSettings(key); });
        if (conversation.isGroup && Backends::kindOfConversation(key) == Backends::Kind::Matrix)
            menu.addAction(tr("Invite …"), this, [this, key] { inviteToGroup(key); });
        if (conversation.isGroup && Backends::kindOfConversation(key) == Backends::Kind::Irc)
            menu.addAction(tr("Leave channel"), this, [this, key] { leaveIrcChannel(key); });
        if (conversation.isGroup && Backends::kindOfConversation(key) == Backends::Kind::Xmpp)
            menu.addAction(tr("Leave room"), this, [this, key] { leaveXmppRoom(key); });
        if (conversation.isGroup && Backends::kindOfConversation(key) == Backends::Kind::Telegram)
            menu.addAction(tr("Leave group"), this, [this, key] { leaveTelegramRoom(key); });
        menu.addSeparator();
        if (!conversation.isGroup && !selfChat) {
            menu.addAction(conversation.localNickname.isEmpty() ? tr("Set nickname…") : tr("Change nickname…"),
                           this, [this, key] {
                const QString current = m_convs.value(key).localNickname;
                bool ok = false;
                const QString nickname = QInputDialog::getText(this, tr("Contact nickname"), tr("Nickname:"),
                                                               QLineEdit::Normal, current, &ok);
                if (ok) setNickname(key, nickname.trimmed());
            });
            if (!conversation.localNickname.isEmpty())
                menu.addAction(tr("Remove nickname"), this, [this, key] { setNickname(key, QString()); });
            if (supportsContactProfile(Backends::kindOfConversation(key)))
                menu.addAction(tr("View profile …"), this, [this, key] { showContactProfile(key); });
            // A safety number is a Signal thing. A Matrix device is verified with
            // its own dialog, so the entry is not offered for a Matrix chat.
            if (!isNoteToSelf(key) && Backends::kindOfConversation(key) == Backends::Kind::Signal)
                menu.addAction(tr("View safety number …"), this, [this, key] { showSafetyNumber(key); });
            menu.addSeparator();
        }
        const bool archived = m_convs.value(key).archived;
        // Note to Self can be archived, but never deleted (like the official client).
        menu.addAction(archived ? tr("Unarchive") : tr("Archive"), this, [this, key, archived] { setArchived(key, !archived); });
        const bool muted = m_convs.value(key).muted;
        menu.addAction(muted ? tr("Unmute notifications") : tr("Mute notifications"), this, [this, key, muted] { setMuted(key, !muted); });
        if (!isPlainTextBackend(Backends::kindOfConversation(key)))
            menu.addAction(tr("Disappearing messages …"), this, [this, key] { editExpiration(key); });
        if (!selfChat)
            menu.addAction(tr("Delete conversation …"), this, [this, key] { deleteConversation(key); });
        if (!conversation.isGroup && !selfChat && !isPlainTextBackend(Backends::kindOfConversation(key))) {
            // Contact management, like the official client offers in the conversation menu.
            menu.addSeparator();
            if (conversation.blocked) {
                menu.addAction(tr("Unblock contact"), this, [this, key] { setBlocked(key, false); });
            } else {
                menu.addAction(tr("Block contact …"), this, [this, key] { blockContact(key); });
            }
        }
        menu.exec(m_list->viewport()->mapToGlobal(pos));
    });

    // Chat view actions
    connect(m_view, &ChatView::replyRequested, this, &MainWindow::startReply);
    connect(m_view, &ChatView::forwardRequested, this, &MainWindow::forwardMessage);
    connect(m_view, &ChatView::messageDetailsRequested, this, &MainWindow::showMessageDetails);
    connect(m_view, &ChatView::editRequested, this, &MainWindow::startEdit);
    connect(m_view, &ChatView::deleteRequested, this, &MainWindow::deleteMessage);
    connect(m_view, &ChatView::reactionChosen, this, &MainWindow::sendReaction);
    connect(m_view, &ChatView::pinRequested, this, &MainWindow::sendPin);
    connect(m_view, &ChatView::unpinRequested, this, &MainWindow::sendUnpin);
    connect(m_view, &ChatView::pinBannerMenuRequested, this, &MainWindow::showPinBannerMenu);
    connect(m_view, &ChatView::pollOptionClicked, this, &MainWindow::sendPollVote);
    connect(m_view, &ChatView::pollTerminateRequested, this, &MainWindow::sendPollTerminate);
    connect(m_view, &ChatView::pollVotesRequested, this, &MainWindow::showPollVotes);
    connect(m_view, &ChatView::moreReactionsRequested, this, [this](int idx, const QPoint &gp) {
        m_pickAction = [this, idx](const QString &e) { sendReaction(idx, e); };
        m_picker->setGifsAvailable(false); // GIFs and stickers cannot be reactions
        m_picker->setStickersAvailable(false);
        m_picker->popup(gp);
    });
    connect(m_view, &ChatView::attachmentActivated, this, &MainWindow::openAttachment);
    connect(m_view, &ChatView::animatedAttachmentRequested, this, &MainWindow::loadAnimatedAttachment);

    connect(m_view, &ChatView::linkClicked, this, [this](const QString &url) {
        static const QString mentionScheme = QStringLiteral("corvus-mention:");
        if (url.startsWith(mentionScheme)) {
            openMentionChat(QUrl::fromPercentEncoding(url.mid(mentionScheme.size()).toUtf8()));
            return;
        }
        const QUrl u(url);
        if (u.scheme() == QLatin1String("http") || u.scheme() == QLatin1String("https")) QDesktopServices::openUrl(u);
    });
    connect(m_view, &ChatView::attachmentSaveRequested, this, &MainWindow::saveAttachment);
    connect(m_view, &ChatView::contactCardActivated, this, &MainWindow::openContactChat);
    connect(m_view, &ChatView::avatarClicked, this,
            [this](const QString &authorKey, const QPoint &) { showMemberMenu(authorKey); });

    // Input actions
    connect(m_input, &MessageInput::returnPressed, this, &MainWindow::sendMessage);
    // The field swallows Esc, so it hands it over here: cancel an edit if there is one.
    connect(m_input, &MessageInput::escapePressed, this, [this] {
        if (!m_editKey.isEmpty()) cancelEdit();
    });
    connect(m_input, &MessageInput::lockRequested, this, &MainWindow::lockOnEscape);
    connect(m_sendBtn, &QPushButton::clicked, this, &MainWindow::sendMessage);
    connect(m_expandInputBtn, &QToolButton::clicked, this, [this] {
        m_input->setExpanded(!m_input->isExpanded());
    });
    connect(m_input, &MessageInput::expandedChanged, this, [this](bool expanded) {
        m_expandInputBtn->setText(expanded ? QStringLiteral("⌄") : QStringLiteral("⌃"));
        m_expandInputBtn->setToolTip(expanded ? tr("Collapse message field") : tr("Expand message field"));
        m_expandInputBtn->setAccessibleName(expanded ? tr("Collapse message field") : tr("Expand message field"));
        updateSendButton();
        if (expanded) m_input->setFocus();
        positionExpandButton();
        updateEditBar(); // the save hint depends on the mode
    });
    connect(m_input, &MessageInput::upPressed, this, &MainWindow::editLastMessage);
    connect(m_attachBtn, &QToolButton::clicked, this, &MainWindow::showAttachMenu);
    connect(m_viewOnceBtn, &QToolButton::toggled, this, [this] { updateAttachBar(); });
    connect(m_input, &QTextEdit::textChanged, this, [this] {
        updateAttachBar();
        updateDraftLinkPreview();
        updateLocalTypingState();
        updateMentionSuggestions();
    });
    connect(m_emojiBtn, &QToolButton::clicked, this, &MainWindow::showComposerPicker);
    connect(m_picker, &EmojiPicker::emojiSelected, this, [this](const QString &e) {
        if (m_pickAction) m_pickAction(e);
    });
    // The GIF tab of the emoji popup: the key is only read from the key store when
    // the tab is actually opened.
    connect(m_picker, &EmojiPicker::giphyKeyRequested, this, [this] {
        QString apiKey;
        QString error;
        if (!GiphyApiKeyStore::load(apiKey, error)) apiKey.clear();
        m_picker->setGiphyApiKey(apiKey, apiKey.isEmpty() ? error : QString());
    });
    connect(m_picker, &EmojiPicker::giphyConfigureRequested, this, [this] {
        configureGiphyApiKey();
        showComposerPicker(); // back to the GIF tab, now with the new key
    });
    connect(m_picker, &EmojiPicker::stickerSelected, this, [this](const QString &packId, int stickerId, const QByteArray &data) {
        if (!m_editKey.isEmpty()) {
            return;
        }
        if (m_current.isEmpty() || !m_convs.contains(m_current)) {
            return;
        }
        sendSticker(packId, stickerId, data);
    });
    connect(m_picker, &EmojiPicker::gifSelected, this, [this](const QUrl &url, const QUrl &analytics) {
        if (m_current.isEmpty() || !m_convs.contains(m_current)) {
            return;
        }
        downloadAndSendGif(m_current, url, analytics);
    });
    // Ctrl+V / Shift+Insert / context menu: screenshots and copied files become attachments
    m_input->setPasteHook([this](const QMimeData *md) { return attachFromMimeData(md); });

    // Tray icon, notifications, sound
    m_notify = NotificationSettings::load();
    setWindowIcon(AppIcon::app());
    m_sound = new SoundPlayer(this);
    m_audioPlayer = new QMediaPlayer(this);
    m_audioPlayer->setObjectName(QStringLiteral("chatAudioPlayer"));
    connect(m_audioPlayer, &QMediaPlayer::positionChanged, this, [this](qint64 position) {
        m_audioPositionMs = position;
        updateAudioPlaybackView();
    });
    connect(m_audioPlayer, &QMediaPlayer::durationChanged, this, [this](qint64 duration) {
        m_audioDurationMs = duration;
        updateAudioPlaybackView();
    });
    connect(m_audioPlayer, &QMediaPlayer::playbackStateChanged, this, [this] {
        updateAudioPlaybackView();
    });
    connect(m_audioPlayer, &QMediaPlayer::errorOccurred, this,
            [this](QMediaPlayer::Error, const QString &error) {
        m_audioLoading = false;
        updateAudioPlaybackView();
    });
    m_notifier = new Notifier(this);
    // History appends are written by a background thread; failures come back here.
    // Appends are not worth a dialog (the message stays visible in the chat either
    // way), but they must never be lost silently.
    m_store.setAppendErrorHandler(this, [this](int rc) {
        qWarning() << "History append failed:" << HistoryStore::errorText(rc);
    });
    m_tray = new QSystemTrayIcon(AppIcon::tray(0), this);
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &MainWindow::applyTheme);
    m_trayMenu = new QMenu(this);
    m_trayMenu->addAction(tr("Show / hide window"), this, &MainWindow::toggleWindow);
    m_trayMenu->addSeparator();
    m_trayMenu->addAction(tr("Quit"), this, &MainWindow::quitApplication);
    m_tray->setContextMenu(m_trayMenu);
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
        if (r == QSystemTrayIcon::Trigger || r == QSystemTrayIcon::DoubleClick) toggleWindow();
    });
    m_notifier->setTrayIcon(m_tray);
    // Contacts change their picture at any time and signal-cli does not announce it: look again regularly.
    m_avatarRefreshTimer.setInterval(15 * 60 * 1000);
    connect(&m_avatarRefreshTimer, &QTimer::timeout, this, [this] {
        m_avatarTried.clear(); // keeps the shown pictures; they are only replaced when a result arrives
        fetchMissingAvatars();
    });
    m_avatarRefreshTimer.start();
    connect(m_notifier, &Notifier::activated, this, &MainWindow::activateConversation);
    connect(qApp, &QGuiApplication::commitDataRequest, this, [this] { m_quitting = true; }); // session end
    applyNotificationSettings();
    installInputWatcher();

    // Sessions are wired as they are created; the fallback clients are wired for tests
    // that inspect the window before startup.
    // signal-cli

    m_catchUpTimer.setSingleShot(true); // started with kCatchUpFirstMs / kCatchUpIdleMs, see beginCatchUp()
    connect(&m_catchUpTimer, &QTimer::timeout, this, [this] {
        // Messages are still queued (they are worked off in the background): not through yet.
        int pending = 0;
        for (AccountSession *s : sessions()) if (s->cli) pending += s->cli->pendingBacklog();
        if (pending > 0 || stagedCount() > 0) m_catchUpTimer.start(kCatchUpIdleMs);
        else endCatchUp();
    });

    m_stageTimer.setSingleShot(true);
    connect(&m_stageTimer, &QTimer::timeout, this, &MainWindow::processStaged);
    // Queued messages were already read from the backend: they are written to the history
    // before the application ends, whichever way it ends.
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { flushStaged(); });
    m_refreshListTimer.setSingleShot(true);
    connect(&m_refreshListTimer, &QTimer::timeout, this, &MainWindow::rebuildList);
    m_downloadedScanTimer.setSingleShot(true);
    connect(&m_downloadedScanTimer, &QTimer::timeout, this, &MainWindow::scanDownloadedAttachments);
    m_expirationTimer.setInterval(1000);
    connect(&m_expirationTimer, &QTimer::timeout, this, &MainWindow::expireMessages);
    m_expirationTimer.start();

    // Pins with a duration (24 h / 7 d / 30 d) expire without an unpin message arriving.
    m_pinExpiryTimer.setInterval(60 * 1000);
    connect(&m_pinExpiryTimer, &QTimer::timeout, this, &MainWindow::pruneExpiredPins);
    m_pinExpiryTimer.start();

    // signal-cli typing notifications expire after roughly 15 seconds; send a keepalive
    // while the user is still writing and expire stale incoming indicators promptly.
    m_localTypingTimer.setInterval(5000);
    connect(&m_localTypingTimer, &QTimer::timeout, this, [this] {
        if (m_localTypingKey.isEmpty() || !m_notify.typingIndicators ||
            m_localTypingKey != m_current || !m_input || m_input->text().trimmed().isEmpty()) {
            stopLocalTyping();
            return;
        }
        sendTypingStatus(m_localTypingKey, false);
    });
    m_typingIdleTimer.setSingleShot(true);
    m_typingIdleTimer.setInterval(3500);
    connect(&m_typingIdleTimer, &QTimer::timeout, this, &MainWindow::stopLocalTyping);
    m_typingSweepTimer.setInterval(500);
    connect(&m_typingSweepTimer, &QTimer::timeout, this, [this] {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        bool changed = false;
        for (auto conversation = m_typingUntil.begin(); conversation != m_typingUntil.end();) {
            auto peer = conversation.value().begin();
            while (peer != conversation.value().end()) {
                if (peer.value() <= now) { peer = conversation.value().erase(peer); changed = true; }
                else ++peer;
            }
            if (conversation.value().isEmpty()) conversation = m_typingUntil.erase(conversation);
            else ++conversation;
        }
        if (changed) updateTypingIndicator();
    });
    m_typingSweepTimer.start();

    // The handle is invisible (and so cannot receive hover events itself, nor steal clicks from the
    // chat view), so the mouse position is polled to show it when the pointer gets near. The timer
    // only runs while the pointer is inside the right-hand panel (see eventFilter()), so nothing
    // wakes up while the window is idle, minimized or in the tray.
    m_expandHoverTimer.setInterval(80);
    connect(&m_expandHoverTimer, &QTimer::timeout, this, &MainWindow::positionExpandButton);

    setConnected(false);
    m_appLock = AppLockSettings::load();
    m_locked = m_appLock.enabled; // the first unlock happens before the window is shown
    m_lockTimer.setSingleShot(true);
    connect(&m_lockTimer, &QTimer::timeout, this, &MainWindow::lockNow);
    QSettings s;
    restoreGeometry(s.value(QStringLiteral("geometry")).toByteArray());
    // Keep the maximized state separately: on Wayland restoring the saved geometry
    // does not always make show() request a maximized surface from the compositor.
    m_restoreMaximized = s.value(QStringLiteral("maximized"), isMaximized()).toBool();
    m_restoreFullScreen = s.value(QStringLiteral("fullScreen"), isFullScreen()).toBool();
    QTimer::singleShot(0, this, &MainWindow::initialise);

    // The window must never resize itself: showing the edit / reply / file bars or expanding the
    // input field raises the layout's minimum size, and Qt would then grow a small window to fit.
    // Fix the floor at the minimum of the plain layout (bars hidden, compact input) and stop the
    // layout from raising it later.
    QTimer::singleShot(0, this, [this] {
        setMinimumSize(minimumSizeHint());
        if (layout()) layout()->setSizeConstraint(QLayout::SetNoConstraint);
    });
}

namespace {
// Remembers when the user last used keyboard or mouse in the main window. Qt reports a window as
// "active" even while another window without keyboard focus (overlay, always-on-top window, …)
// covers it, so activity is the only hint that somebody is really looking at the chat.
class InputWatcher : public QObject
{
public:
    InputWatcher(QWidget *window, qint64 *stamp, QObject *parent) : QObject(parent), m_window(window), m_stamp(stamp) {}

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::MouseMove:
        case QEvent::MouseButtonPress:
        case QEvent::KeyPress:
        case QEvent::Wheel:
        case QEvent::TouchBegin: {
            const auto *w = qobject_cast<QWidget *>(watched);
            if (w && w->window() == m_window) *m_stamp = QDateTime::currentMSecsSinceEpoch();
            break;
        }
        default:
            break;
        }
        return false;
    }

private:
    QWidget *m_window;
    qint64 *m_stamp;
};
} // namespace

void MainWindow::installInputWatcher()
{
    qApp->installEventFilter(new InputWatcher(this, &m_lastInputMs, this));
}

bool MainWindow::userIsLooking() const
{
    if (!isVisible() || isMinimized() || !isActiveWindow()) return false;
    if (QGuiApplication::applicationState() != Qt::ApplicationActive) return false;
    // Pointer really above our window (a covering window of another program would be found there instead)?
    const QWidget *under = QApplication::widgetAt(QCursor::pos());
    if (under && under->window() == this) return true;
    // Otherwise the user must have been working in this window a moment ago.
    return QDateTime::currentMSecsSinceEpoch() - m_lastInputMs < 30 * 1000;
}

bool MainWindow::event(QEvent *event)
{
    const bool result = QMainWindow::event(event);
    // The chat colours follow the palette (and so does the icon with an unknown colour scheme).
    if (event->type() == QEvent::ApplicationPaletteChange) applyTheme();
    if (event->type() == QEvent::WindowStateChange) {
        if (isMinimized()) {
            // The lock countdown starts when the window leaves the screen; the immediate
            // option locks right now and asks for the password on the next restore.
            if (m_appLock.enabled && !m_locked) armAutoLock();
        } else {
            m_restoreMaximized = isMaximized();
            m_restoreFullScreen = isFullScreen();
            if (m_locked) {
                // Do not paint the chat for a moment before the lock screen appears.
                hide();
                QTimer::singleShot(0, this, [this] {
                    if (m_locked && promptUnlock()) showAndActivate();
                });
            } else {
                m_lockTimer.stop(); // back in use before the timeout elapsed
            }
        }
    }
    if (event->type() == QEvent::WindowActivate) {
        if (m_locked) {
            hide();
            QTimer::singleShot(0, this, [this] {
                if (m_locked && promptUnlock()) showAndActivate();
            });
            return result;
        }
        m_lastInputMs = QDateTime::currentMSecsSinceEpoch();
        // Messages that arrived in the open chat while the window was covered are read now.
        if (m_convs.contains(m_current) && m_convs.value(m_current).unread > 0) {
            m_convs.setField(m_current, QStringLiteral("unread"), 0);
            m_notifier->close(m_current);
            refreshList();
        }
        flushPendingReadReceipts(m_current);
        // When returning to the app (e.g. via Alt+Tab), put the caret back into
        // the composer so typing can start immediately. Do this after Qt has
        // finished activation so another child widget cannot steal the focus.
        QTimer::singleShot(0, this, [this] {
            if (!isVisible() || !isActiveWindow() || !m_searchBar || m_searchBar->isVisible()) return;
            if (QApplication::activeModalWidget() || QApplication::activePopupWidget()) return;
            if (!m_input || !m_input->isEnabled() || m_current.isEmpty()) return;
            // Qt already restores the last focused widget on activation. Calling
            // setFocus() on a widget that has focus again only confuses the input
            // method (caret blinks, keys are lost), so leave it alone then.
            if (QApplication::focusWidget() == m_input) return;
            m_input->setFocus(Qt::ActiveWindowFocusReason);
        });
    }
    return result;
}

void MainWindow::keyPressEvent(QKeyEvent *e)
{
    // Shift+Esc locks Corvus at once while the main window is in front. Plain Esc keeps its
    // usual meaning (closing search fields, cancelling an edit), and widgets that handle it
    // themselves accept the key before it gets here.
    if (e->key() == Qt::Key_Escape && e->modifiers() == Qt::ShiftModifier) {
        e->accept();
        lockOnEscape();
        return;
    }
    QMainWindow::keyPressEvent(e);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_input && event->type() == QEvent::KeyPress &&
        m_mentionPopup && m_mentionPopup->isVisible() && m_mentionList && m_mentionList->count() > 0) {
        auto *keyEvent = static_cast<QKeyEvent *>(event);
        if (keyEvent->key() == Qt::Key_Down || keyEvent->key() == Qt::Key_Up) {
            const int count = m_mentionList->count();
            int row = m_mentionList->currentRow();
            if (row < 0) row = 0;
            else row = (row + (keyEvent->key() == Qt::Key_Down ? 1 : count - 1)) % count;
            m_mentionList->setCurrentRow(row);
            keyEvent->accept();
            return true;
        }
        if (keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter || keyEvent->key() == Qt::Key_Tab) {
            if (m_mentionList->currentItem()) acceptMention(m_mentionList->currentItem());
            keyEvent->accept();
            return true;
        }
        if (keyEvent->key() == Qt::Key_Escape) {
            hideMentionSuggestions();
            keyEvent->accept();
            return true;
        }
    }
    if (event->type() == QEvent::KeyPress) {
        auto *keyEvent = static_cast<QKeyEvent *>(event);
        if (keyEvent->matches(QKeySequence::Find)) {
            openMessageSearch();
            return true;
        }
        if (watched == m_searchEdit && keyEvent->key() == Qt::Key_Escape) {
            closeMessageSearch();
            return true;
        }
        if (watched == m_contactSearch && keyEvent->key() == Qt::Key_Escape) {
            hideContactSearch();
            return true;
        }
    }
    if (m_savedToast && watched == m_savedToast->parentWidget() && event->type() == QEvent::Resize)
        positionSavedToast();
    // m_input / m_expandInputBtn are QPointers (null until built, null again once
    // destroyed), because this filter is already active on m_view while the
    // constructor is still running.
    if (m_expandInputBtn && m_input
        && (watched == m_input.data() || watched == m_expandInputBtn->parentWidget())) {
        switch (event->type()) {
        case QEvent::Enter:
            // Pointer entered the panel. Moving on to a child (field, handle) does not leave it.
            if (watched == m_expandInputBtn->parentWidget()) {
                m_expandHoverTimer.start();
                positionExpandButton();
            }
            break;
        case QEvent::Leave:
            if (watched == m_expandInputBtn->parentWidget()) {
                m_expandHoverTimer.stop();
                m_expandInputBtn->hide();
            }
            break;
        case QEvent::FocusIn:
        case QEvent::FocusOut:
        case QEvent::Show:
        case QEvent::Hide:
        case QEvent::Move:
        case QEvent::Resize:
        case QEvent::LayoutRequest:
        case QEvent::EnabledChange:
            // Defer so the layout has settled before we read the field's geometry.
            QTimer::singleShot(0, this, &MainWindow::positionExpandButton);
            break;
        default:
            break;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

// Opens the file manager with the saved file selected (or at least its folder).
static void revealInFolder(const QString &path)
{
    const QFileInfo fi(path);
#if defined(Q_OS_WIN)
    QProcess::startDetached(QStringLiteral("explorer.exe"),
                            {QStringLiteral("/select,") + QDir::toNativeSeparators(fi.absoluteFilePath())});
#elif defined(Q_OS_MACOS)
    QProcess::startDetached(QStringLiteral("open"), {QStringLiteral("-R"), fi.absoluteFilePath()});
#else
#ifdef HAVE_QT_DBUS
    QDBusInterface fm(QStringLiteral("org.freedesktop.FileManager1"), QStringLiteral("/org/freedesktop/FileManager1"),
                      QStringLiteral("org.freedesktop.FileManager1"), QDBusConnection::sessionBus());
    if (fm.isValid()) {
        fm.asyncCall(QStringLiteral("ShowItems"), QStringList{QUrl::fromLocalFile(fi.absoluteFilePath()).toString()},
                     QString());
        return;
    }
#endif
    QDesktopServices::openUrl(QUrl::fromLocalFile(fi.absolutePath()));
#endif
}

void MainWindow::showSavedToast(const QString &path)
{
    if (!m_expandInputBtn) return;
    QWidget *panel = m_expandInputBtn->parentWidget(); // the right-hand chat panel
    m_savedToastPath = path;
    if (!m_savedToast) {
        auto *toast = new QFrame(panel);
        toast->setObjectName(QStringLiteral("savedToast"));
        toast->setStyleSheet(QStringLiteral(
            "#savedToast { background: palette(window); border: 1px solid palette(mid); border-radius: 8px; }"
            "#savedToast QLabel { color: palette(window-text); }"
            "#savedToast QPushButton { border: none; background: transparent; color: palette(link);"
            " padding: 2px 4px; }"
            "#savedToast QPushButton:hover { text-decoration: underline; }"));
        auto *lay = new QHBoxLayout(toast);
        lay->setContentsMargins(14, 8, 10, 8);
        lay->setSpacing(10);
        lay->addWidget(new QLabel(tr("Attachment saved"), toast));
        auto *show = new QPushButton(tr("Show in folder"), toast);
        show->setCursor(Qt::PointingHandCursor);
        show->setFocusPolicy(Qt::NoFocus); // must not take focus from the message field
        lay->addWidget(show);
        connect(show, &QPushButton::clicked, this, [this] {
            revealInFolder(m_savedToastPath);
            if (m_savedToast) m_savedToast->hide();
        });
        m_savedToast = toast;
        m_savedToastTimer.setSingleShot(true);
        m_savedToastTimer.setInterval(5000);
        connect(&m_savedToastTimer, &QTimer::timeout, this, [this] {
            if (m_savedToast) m_savedToast->hide();
        });
    }
    m_savedToast->adjustSize();
    positionSavedToast();
    m_savedToast->show();
    m_savedToast->raise();
    m_savedToastTimer.start(); // a new save restarts the countdown
}

void MainWindow::positionSavedToast()
{
    if (!m_savedToast || !m_input) return;
    QWidget *panel = m_savedToast->parentWidget();
    m_savedToast->adjustSize();
    const int inputTop = m_input->mapTo(panel, QPoint(0, 0)).y();
    const int x = (panel->width() - m_savedToast->width()) / 2;
    const int y = qMax(0, inputTop - m_savedToast->height() - 12);
    m_savedToast->move(qMax(0, x), y);
}

// The Send button is shown while the message field is expanded, or always if the
// appearance option says so.
void MainWindow::updateSendButton()
{
    if (!m_sendBtn || !m_input) return;
    m_sendBtn->setVisible(m_appearance.alwaysShowSend || m_input->isExpanded());
    positionExpandButton(); // the field's width changes with the button
}

void MainWindow::positionExpandButton()
{
    if (!m_expandInputBtn || !m_input) return;
    QWidget *panel = m_expandInputBtn->parentWidget();
    if (!m_input->isEnabled() || !m_input->isVisible() || !isVisible() || isMinimized()) {
        m_expandInputBtn->hide();
        m_expandHoverTimer.stop();
        return;
    }
    const QPoint topLeft = m_input->mapTo(panel, QPoint(0, 0));
    const int x = topLeft.x() + (m_input->width() - m_expandInputBtn->width()) / 2;
    // Hover half over the chat view, half over the field's top edge.
    const int y = qMax(0, topLeft.y() - m_expandInputBtn->height() / 2);
    const QRect spot(QPoint(x, y), m_expandInputBtn->size());
    const QRect field(topLeft, m_input->size());

    // Shown only while the mouse is over the message field or over the spot of the handle.
    // A window or menu covering the panel at the pointer does not count.
    const QPoint globalPos = QCursor::pos();
    const QPoint pos = panel->mapFromGlobal(globalPos);
    QWidget *under = QApplication::widgetAt(globalPos);
    const bool hover = (spot.contains(pos) || field.contains(pos))
                       && under && (under == panel || panel->isAncestorOf(under));

    if (!hover) {
        m_expandInputBtn->hide();
        // Pointer outside the panel (e.g. Leave got lost): stop polling until the next Enter.
        if (!panel->rect().contains(pos)) m_expandHoverTimer.stop();
        return;
    }
    m_expandInputBtn->move(x, y);
    if (m_expandInputBtn->isHidden()) m_expandInputBtn->show();
    m_expandInputBtn->raise();
}

bool MainWindow::shouldHideOnClose(bool trayVisible, bool closeToTray, bool quitting)
{
    return trayVisible && closeToTray && !quitting;
}

bool MainWindow::shouldStartMinimizedInTray(bool trayVisible, bool startMinimizedInTray)
{
    return trayVisible && startMinimizedInTray;
}

void MainWindow::showAtStartup()
{
    if (shouldStartMinimizedInTray(m_tray && m_tray->isVisible(), m_notify.startMinimizedInTray)) {
        QApplication::setQuitOnLastWindowClosed(false);
        return;
    }
    showAndActivate();
}

void MainWindow::showAndActivate()
{
    if (m_wiping) return;
    // Every path that brings the window back goes through the lock screen first.
    if (m_locked && !promptUnlock()) return;
    m_lockTimer.stop();
    // Request maximization explicitly instead of relying on show() to infer it from
    // restoreGeometry(); this is important for Qt windows running on Wayland.
    if (m_restoreFullScreen)
        showFullScreen();
    else if (m_restoreMaximized)
        showMaximized();
    else
        showNormal();
    raise();
    activateWindow();
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    QSettings settings;
    // Keep the last non-minimized state; minimizing a maximized/full-screen window
    // must not turn the next launch into a normal-sized window.
    if (!isMinimized()) {
        m_restoreMaximized = isMaximized();
        m_restoreFullScreen = isFullScreen();
    }
    settings.setValue(QStringLiteral("geometry"), saveGeometry());
    settings.setValue(QStringLiteral("maximized"), m_restoreMaximized);
    settings.setValue(QStringLiteral("fullScreen"), m_restoreFullScreen);
    if (shouldHideOnClose(m_tray && m_tray->isVisible(), m_notify.closeToTray, m_quitting)) {
        // Keep running in the tray. A hidden main window must not quit the app when a
        // dialog closes, so "quit on last window closed" is off while hidden (see showEvent).
        QApplication::setQuitOnLastWindowClosed(false);
        e->ignore();
        armAutoLock();
        hide();
        QSettings s;
        if (!s.value(QStringLiteral("trayHintShown")).toBool()) {
            s.setValue(QStringLiteral("trayHintShown"), true);
            m_tray->showMessage(tr("Corvus is still running"),
                                tr("Click the tray icon to open it again. Use the tray menu or File → Quit to quit."),
                                QSystemTrayIcon::NoIcon, 7000);
        }
        return;
    }
    // Really closing: leave immediately. The window and the tray icon disappear right
    // away and quit() is explicit, so the app ends even if "quit on last window closed"
    // is off (e.g. after starting minimized in the tray). signal-cli is stopped in the
    // SignalCli destructor while the event loop is already gone, not while the window
    // is still on screen.
    m_quitting = true;
    e->accept();
    if (m_tray) m_tray->hide();
    QCoreApplication::quit();
}

void MainWindow::showEvent(QShowEvent *e)
{
    QMainWindow::showEvent(e);
    if (m_locked && !m_wiping) {
        // Another path tried to show the window (task bar, desktop, tray) while locked.
        hide();
        QTimer::singleShot(0, this, [this] {
            if (m_locked && promptUnlock()) showAndActivate();
        });
        return;
    }
    QApplication::setQuitOnLastWindowClosed(true);
    // Mark the selected chat read again when the window is shown from the tray.
    if (!m_current.isEmpty()) {
        startIncomingExpirationTimers(m_current);
        if (m_convs.contains(m_current) && m_convs.value(m_current).unread > 0) {
            m_convs.setField(m_current, QStringLiteral("unread"), 0);
            refreshList();
        }
    }
}

void MainWindow::quitApplication()
{
    m_quitting = true;
    if (isVisible()) close(); // closeEvent accepts instead of hiding to the tray
    if (m_tray) m_tray->hide();
    QCoreApplication::quit(); // signal-cli is stopped when MainWindow is destroyed
    // A lock prompt at startup runs before main() enters the event loop, where quit()
    // would be a no-op. Repeat it once the loop is running.
    QTimer::singleShot(0, qApp, [] { QCoreApplication::quit(); });
}

void MainWindow::toggleWindow()
{
    if (isVisible() && !isMinimized() && isActiveWindow()) {
        close(); // goes through closeEvent: hides to the tray
    } else {
        showAndActivate();
    }
}

void MainWindow::dragEnterEvent(QDragEnterEvent *e)
{
    if (e->mimeData()->hasUrls() || e->mimeData()->hasImage()
#ifdef HAVE_QT_DBUS
        || e->mimeData()->hasFormat(QString::fromLatin1(kPortalFileTransferMime))
#endif
    ) e->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *e)
{
    if (attachFromMimeData(e->mimeData())) e->acceptProposedAction();
}

QString MainWindow::displayName(const QString &key) const
{
    const QString r = resolveKey(key);
    if (!m_account.isEmpty() && (key == m_account || r == m_account)) return tr("You");
    for (AccountSession *s : sessions()) {
        if (s->accountId.isEmpty()) continue;
        const QString selfKey = Accounts::chatKey(s->key, s->accountId);
        if (key == selfKey || r == selfKey) return tr("You");
    }
    auto it = m_convs.constFind(r);
    if (it != m_convs.constEnd() && !it->title.isEmpty() && it->title != r) return it->title;
    const QString contactName = m_contactNames.value(r);
    if (!contactName.isEmpty()) return contactName;
    // People who are not in the address book (e.g. other group members) only have a profile name.
    for (const QString &candidate : {r, key}) {
        const QString profileName = m_profileNames.value(candidate);
        if (!profileName.isEmpty()) return profileName;
    }
    return r.isEmpty() ? key : r; // the number is better than a raw UUID
}

// Click on a mention: open (or create) the 1:1 chat with the mentioned person, like Signal Desktop.
void MainWindow::openMentionChat(const QString &id)
{
    if (id.isEmpty()) return;
    QString key = resolveKey(id);
    if (isNoteToSelf(key)) key = selfKeyForChat(m_current); // mention of ourselves: Note to Self
    if (!m_convs.contains(key) && m_convs.contains(id)) key = id; // chat exists under the other identifier
    if (!m_convs.contains(key)) {
        const QString name = isNoteToSelf(key) ? QString() : displayName(key);
        conv(key, name == key ? QString() : name, false);
    }
    openConversation(key);
}

// ---------------------------------------------------------------- Start

MainWindow::AccountSession *MainWindow::session(const QString &accountKey) const
{
    return m_sessions.value(accountKey, nullptr);
}

QString MainWindow::primaryAccountKey(Backends::Kind kind) const
{
    const QString backend = Backends::id(kind);
    for (const QString &key : m_sessionOrder) {
        AccountSession *s = session(key);
        if (s && s->backend == backend && s->enabled && s->status != QLatin1String("off"))
            return key;
    }
    for (const QString &key : m_sessionOrder) {
        AccountSession *s = session(key);
        if (s && s->backend == backend) return key;
    }
    return QString();
}

QString MainWindow::activeAccountKey() const
{
    if (!m_current.isEmpty()) {
        const QString key = Accounts::chatAccountKey(m_current);
        if (session(key)) return key;
    }
    if (session(m_activeAccountKey)) return m_activeAccountKey;
    return primaryAccountKey(m_backend);
}

QString MainWindow::accountIdOfKey(const QString &accountKey) const
{
    if (AccountSession *s = session(accountKey)) return s->accountId;
    for (const Accounts::Entry &e : Accounts::load())
        if (e.key == accountKey) return e.accountId;
    return QString();
}

MainWindow::AccountSession *MainWindow::sessionForConversation(const QString &chatKey) const
{
    const QString account = Accounts::chatAccountKey(chatKey);
    if (!account.isEmpty()) {
        if (AccountSession *s = session(account)) return s;
    }
    return session(primaryAccountKey(Backends::kindOfConversation(chatKey)));
}

QList<MainWindow::AccountSession *> MainWindow::sessions() const
{
    QList<AccountSession *> out;
    for (const QString &key : m_sessionOrder)
        if (AccountSession *s = session(key)) out.append(s);
    return out;
}

MainWindow::AccountSession *MainWindow::ensureSession(const Accounts::Entry &entry)
{
    if (entry.key.isEmpty()) return nullptr;
    if (AccountSession *existing = session(entry.key)) {
        existing->enabled = entry.enabled;
        return existing;
    }
    auto *s = new AccountSession;
    s->key = entry.key;
    s->backend = entry.backend;
    s->accountId = entry.accountId;
    s->enabled = entry.enabled;
    s->cli = new SignalCli(this);
    s->store = new HistoryStore();
    s->store->setAppendErrorHandler(this, [this](int rc) {
        qWarning() << "History append failed:" << HistoryStore::errorText(rc);
    });
    m_sessions.insert(s->key, s);
    m_sessionOrder.append(s->key);
    wireSession(s);
    refreshSessionStatus(s);
    return s;
}

void MainWindow::deleteSession(const QString &accountKey)
{
    AccountSession *s = m_sessions.take(accountKey);
    if (!s) return;
    m_sessionOrder.removeAll(accountKey);
    if (s->cli) {
        s->cli->stop();
        s->cli->deleteLater();
    }
    if (s->store) {
        s->store->close();
        delete s->store;
    }
    delete s;
    if (m_activeAccountKey == accountKey) m_activeAccountKey.clear();
}

void MainWindow::refreshSessionStatus(AccountSession *s)
{
    if (!s) return;
    const auto kind = backendKind(s->backend);
    if (!s->enabled) {
        s->status = QStringLiteral("off");
        s->statusText = tr("Off");
    } else if (!Backends::enabled(kind)) {
        s->status = QStringLiteral("off");
        s->statusText = tr("Backend turned off");
    } else if (Backends::resolve(kind).isEmpty()) {
        s->status = QStringLiteral("missing");
        s->statusText = tr("Program not found");
    } else if (s->connected && s->cli && s->cli->isRunning()) {
        s->status = QStringLiteral("connected");
        s->statusText = tr("Connected");
    } else if (s->status == QLatin1String("connecting")) {
        s->statusText = tr("Connecting");
    } else if (s->status == QLatin1String("error")) {
        if (s->statusText.isEmpty()) s->statusText = tr("Error");
    } else {
        s->status = QStringLiteral("offline");
        s->statusText = tr("Disconnected");
    }
    if (m_backend == kind && s->key == activeAccountKey()) syncSettingsDialog();
    if (m_accountsMenu) refreshAccountsMenu();
}

SignalCli &MainWindow::cliFor(Backends::Kind kind)
{
    if (AccountSession *s = session(primaryAccountKey(kind))) {
        if (s->cli) return *s->cli;
    }
    if (kind == Backends::Kind::Matrix) return m_matrixCli;
    if (kind == Backends::Kind::Irc) return m_ircCli;
    if (kind == Backends::Kind::Xmpp) return m_xmppCli;
    if (kind == Backends::Kind::Telegram) return m_telegramCli;
    return m_cli;
}

SignalCli &MainWindow::cliForChat(const QString &key)
{
    if (AccountSession *s = sessionForConversation(key)) {
        if (s->cli) return *s->cli;
    }
    return cliFor(Backends::kindOfConversation(key));
}

SignalCli &MainWindow::cli()
{
    return cliForChat(m_current);
}

HistoryStore *MainWindow::storeFor(const QString &accountKey)
{
    if (AccountSession *s = session(accountKey)) {
        if (s->store) return s->store;
    }
    return &m_store;
}

HistoryStore *MainWindow::storeForChat(const QString &key)
{
    return storeFor(Accounts::chatAccountKey(key));
}

QString MainWindow::historyPath(const QString &accountKey) const
{
    QDir().mkpath(Accounts::historyDir());
    const QString key = accountKey.isEmpty() ? activeAccountKey() : accountKey;
    if (!key.isEmpty()) return Accounts::historyPathFor(key);
    return Accounts::legacyHistoryPath();
}

QString MainWindow::accountOf(Backends::Kind kind) const
{
    const QString key = primaryAccountKey(kind);
    if (key.isEmpty()) {
        if (kind == Backends::Kind::Matrix) return m_matrixAccount;
        if (kind == Backends::Kind::Irc) return m_ircAccount;
        if (kind == Backends::Kind::Xmpp) return m_xmppAccount;
        if (kind == Backends::Kind::Telegram) return m_telegramAccount;
        return m_account;
    }
    return accountIdOfKey(key);
}

int &MainWindow::connectGenOf(Backends::Kind kind)
{
    if (AccountSession *s = session(primaryAccountKey(kind))) return s->connectGen;
    if (kind == Backends::Kind::Matrix) return m_matrixConnectGen;
    if (kind == Backends::Kind::Irc) return m_ircConnectGen;
    if (kind == Backends::Kind::Xmpp) return m_xmppConnectGen;
    if (kind == Backends::Kind::Telegram) return m_telegramConnectGen;
    return m_connectGen;
}

int &MainWindow::connectGenOfSession(AccountSession *s)
{
    if (s) return s->connectGen;
    return m_connectGen;
}

QString MainWindow::accountOfChat(const QString &key) const
{
    const QString account = Accounts::chatAccountKey(key);
    if (!account.isEmpty()) {
        const QString id = accountIdOfKey(account);
        if (!id.isEmpty()) return Accounts::chatKey(account, id);
    }
    return accountOf(Backends::kindOfConversation(key));
}

QString MainWindow::selfKeyForChat(const QString &key) const
{
    const QString account = Accounts::chatAccountKey(key);
    if (account.isEmpty()) return accountOfChat(key);
    return Accounts::chatKey(account, accountIdOfKey(account));
}

QString MainWindow::backendDescription() const
{
    if (AccountSession *s = session(activeAccountKey())) {
        QString d = QStringLiteral("%1 %2").arg(Backends::program(backendKind(s->backend)), s->backendVersion);
        if (!s->backendBuild.isEmpty()) d += QStringLiteral(" (%1)").arg(s->backendBuild.left(7));
        return d;
    }
    QString d = QStringLiteral("%1 %2").arg(Backends::program(m_backend), m_backendVersion);
    if (!m_backendBuild.isEmpty()) d += QStringLiteral(" (%1)").arg(m_backendBuild.left(7));
    return d;
}

QList<Accounts::Entry> MainWindow::accountEntriesWithStatus()
{
    QList<Accounts::Entry> out;
    for (const QString &key : m_sessionOrder) {
        AccountSession *s = session(key);
        if (!s) continue;
        Accounts::Entry e{s->key, s->backend, s->accountId, s->enabled};
        out.append(e);
    }
    return out;
}

// ---------------------------------------------------------------- Start

MainWindow::~MainWindow()
{
    // Stop every client before deleting any session: stop() fails pending
    // callbacks, and those callbacks may still look up sessions by key.
    for (AccountSession *s : sessions()) {
        if (s->cli) s->cli->stop();
    }
    m_cli.stop();
    m_matrixCli.stop();
    m_ircCli.stop();
    m_xmppCli.stop();
    m_telegramCli.stop();
    for (AccountSession *s : sessions()) {
        if (s->store) {
            s->store->close();
            delete s->store;
        }
        delete s;
    }
    m_sessions.clear();
    m_sessionOrder.clear();
    m_store.close();
}

void MainWindow::wireSession(AccountSession *s)
{
    if (!s || !s->cli) return;
    SignalCli *client = s->cli;
    const QString accountKey = s->key;
    connect(client, &SignalCli::envelopeReceived, this,
            [this, accountKey](const QJsonObject &env) { onEnvelopeFrom(accountKey, env); });
    connect(client, &SignalCli::attachmentDownloaded, this, &MainWindow::onAttachmentDownloaded);
    connect(client, &SignalCli::verificationUpdated, this, &MainWindow::onBackendVerification);
    connect(client, &SignalCli::roomsChanged, this, [this, accountKey] {
        if (AccountSession *session = this->session(accountKey)) refreshGroups({}, session);
    });
    connect(client, &SignalCli::contactsChanged, this, [this, accountKey] {
        if (AccountSession *session = this->session(accountKey)) loadContactsAndGroups(session);
    });
    connect(client, &SignalCli::backlogChanged, this, [this] { updateBacklogTitle(); });
    connect(client, &SignalCli::started, this, [this, accountKey] {
        AccountSession *session = this->session(accountKey);
        if (!session) return;
        session->connected = true;
        refreshSessionStatus(session);
        refreshAccountsMenu();
    });
    connect(client, &SignalCli::stopped, this, [this, accountKey](const QString &reason) {
        Q_UNUSED(reason)
        AccountSession *session = this->session(accountKey);
        if (!session) return;
        session->connected = false;
        if (session->status != QLatin1String("connecting") && session->status != QLatin1String("error"))
            session->status = QStringLiteral("offline");
        refreshSessionStatus(session);
        refreshAccountsMenu();
        if (accountKey == activeAccountKey()) {
            m_localTypingTimer.stop();
            m_localTypingKey.clear();
            m_typingUntil.clear();
            updateTypingIndicator();
            setConnected(false);
        }
    });
}

void MainWindow::initialise()
{
    if (m_locked && !m_wiping) {
        m_initialisePending = true;
        return;
    }
    m_initialisePending = false;
    for (const Accounts::Entry &entry : Accounts::load()) ensureSession(entry);
    if (!finishHistoryRotation() || !unlockHistory()) {
        close();
        return;
    }
    resumeBackendRotation();
    for (AccountSession *s : sessions()) {
        if (!s->cli) continue;
        const auto kind = backendKind(s->backend);
        s->cli->setExecutable(Backends::resolve(kind));
        s->cli->setSecret(m_historySecret);
        s->cli->setPreviousSecret(m_pendingRekey.contains(s->key) ? m_prevCliSecret : QString());
    }
    if (!ensureExecutable()) return;
    startBackends();
}

bool MainWindow::ensureExecutable()
{
    m_backend = Backends::active();
    if (!Backends::enabled(m_backend) || Backends::resolve(m_backend).isEmpty()) {
        for (const Backends::Kind other : Backends::all()) {
            if (other == m_backend || !Backends::enabled(other)) continue;
            if (Backends::resolve(other).isEmpty()) continue;
            m_backend = other;
            Backends::setActive(other);
            break;
        }
    }
    QString exe = Backends::resolve(m_backend);
    while (exe.isEmpty()) {
        QMessageBox box(this);
        box.setIcon(QMessageBox::Warning);
        box.setWindowTitle(tr("%1 backend not found").arg(Backends::name(m_backend)));
        box.setText(tr("%1 was not found.\n\n"
                       "This GUI needs %1 as its %2 backend.")
                        .arg(Backends::program(m_backend), Backends::name(m_backend)));
        QPushButton *dl = nullptr;
        if (m_backend == Backends::Kind::Signal)
            dl = box.addButton(tr("Get corvus-cli"), QMessageBox::HelpRole);
        QPushButton *pick = box.addButton(tr("Choose path …"), QMessageBox::AcceptRole);
        box.addButton(QMessageBox::Close);
        box.exec();
        if (dl && box.clickedButton() == dl) {
            QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/ada-h00k/corvus-cli/releases/latest")));
        } else if (box.clickedButton() == pick) {
            exe = QFileDialog::getOpenFileName(this, tr("Select the %1 program").arg(Backends::name(m_backend)));
            if (!exe.isEmpty() && QFileInfo(exe).isExecutable()) {
                Backends::setPath(m_backend, exe);
                exe = Backends::resolve(m_backend);
            } else {
                exe.clear();
            }
        } else {
            return false;
        }
    }
    cliFor(m_backend).setExecutable(exe);
    return true;
}

void MainWindow::chooseExecutable()
{
    chooseBackend(m_backend);
}

void MainWindow::chooseBackend(Backends::Kind kind)
{
    const QString exe = QFileDialog::getOpenFileName(this, tr("Select the %1 program").arg(Backends::name(kind)),
                                                     Backends::resolve(kind));
    if (exe.isEmpty()) return;
    Backends::setPath(kind, exe);
    for (AccountSession *s : sessions()) {
        const auto sk = backendKind(s->backend);
        if (sk != kind) continue;
        if (s->cli) s->cli->setExecutable(exe);
    }
    if (kind == m_backend || cliFor(kind).isRunning()) connectBackend(kind);
    refreshAccountsMenu();
    updateChatMenuActions();
}

void MainWindow::connectSession(AccountSession *s, bool verifyRotation)
{
    if (!s || !s->cli || s->removing) return;
    const auto kind = backendKind(s->backend);
    const int gen = ++s->connectGen;
    const QString path = Backends::resolve(kind);
    updateChatMenuActions();
    s->connected = false;
    if (!s->enabled || !Backends::enabled(kind) || path.isEmpty()) {
        s->cli->stop();
        s->status = !s->enabled || !Backends::enabled(kind) ? QStringLiteral("off") : QStringLiteral("missing");
        s->statusText.clear();
        refreshSessionStatus(s);
        refreshAccountsMenu();
        return;
    }
    flushStaged();
    s->cli->stop();
    if (kind == Backends::Kind::Telegram) {
        m_telegramHistoryLoaded.clear();
        m_telegramFullyImported.clear();
    }
    s->cli->setExecutable(path);
    s->cli->setSecret(m_historySecret);
    const bool migrating = !verifyRotation && m_pendingRekey.contains(s->key) && !m_prevCliSecret.isEmpty();
    s->cli->setPreviousSecret(migrating ? m_prevCliSecret : QString());
    if (!s->store->isOpen()) {
        const int hrc = ensureSessionHistory(s);
        if (hrc != SC_OK) {
            s->status = QStringLiteral("error");
            s->statusText = HistoryStore::errorText(hrc);
            refreshSessionStatus(s);
            return;
        }
    }
    s->status = QStringLiteral("connecting");
    s->statusText = tr("Connecting");
    refreshSessionStatus(s);

    s->cli->queryVersion([this, key = s->key, kind, gen, migrating](const SignalCli::Result &r, const QString &version) {
        AccountSession *s = session(key);
        if (!s || gen != s->connectGen || s->removing || m_wiping) return;
        if (!r.ok) {
            s->status = QStringLiteral("error");
            s->statusText = tr("Error");
            s->connected = false;
            refreshSessionStatus(s);
            refreshAccountsMenu();
            if (kind == m_backend && s->key == primaryAccountKey(kind))
                showCliProblem(tr("%1 could not be run.").arg(Backends::program(kind)), r);
            return;
        }
        Backends::Kind reported = Backends::Kind::Signal;
        if (!Backends::kindOfVersionLine(version, &reported) || reported != kind) {
            s->status = QStringLiteral("error");
            s->statusText = tr("Unsupported backend");
            refreshSessionStatus(s);
            if (kind == m_backend && s->key == primaryAccountKey(kind)) showUnsupportedBackend(version);
            return;
        }
        static const QRegularExpression backendVersion(
            QStringLiteral(R"(^(?:corvus-cli|corvus-matrix|corvus-irc|corvus-xmpp|corvus-gram)\s+(\S+)(?:\s+\(([0-9a-fA-F]{7,40})\))?(?:\s+compatible with signal-cli\s+(\S+))?)"));
        const QRegularExpressionMatch cm = backendVersion.match(version);
        if (!cm.hasMatch()) {
            s->status = QStringLiteral("error");
            s->statusText = tr("Unsupported backend");
            refreshSessionStatus(s);
            if (kind == m_backend && s->key == primaryAccountKey(kind)) showUnsupportedBackend(version);
            return;
        }
        s->backendVersion = cm.captured(1);
        s->backendBuild = cm.captured(2).toLower();
        if (kind == Backends::Kind::Signal) s->version = cm.captured(3);
        s->supportsPolls = QVersionNumber::fromString(s->backendVersion) >= QVersionNumber(1, 4, 0);
        s->supportsContacts = QVersionNumber::fromString(s->backendVersion) >= QVersionNumber(1, 5, 0);
        if (s->key == activeAccountKey()) {
            m_version = s->version;
            m_backendVersion = s->backendVersion;
            m_backendBuild = s->backendBuild;
        }
        syncSettingsDialog();

        // The backend program may know more accounts than the registry (for example after
        // updating from an older version). Listed accounts are offered, removed ones stay out.
        s->cli->queryAccounts([this, key = s->key, kind, gen, migrating](const SignalCli::Result &r, const QStringList &accounts) {
            AccountSession *s = session(key);
            if (!s || gen != s->connectGen || s->removing || m_wiping) return;
            if (!r.ok && accounts.isEmpty()) {
                s->status = QStringLiteral("error");
                s->statusText = tr("Error");
                refreshSessionStatus(s);
                if (kind == m_backend && s->key == primaryAccountKey(kind))
                    showCliProblem(tr("The accounts could not be listed."), r);
                return;
            }
            s->cli->start(s->accountId);
            if (m_pendingRekey.contains(s->key)) {
                // A responding daemon has opened the account. Verify a fresh
                // process with only the new secret before retiring the old one.
                s->cli->call(QStringLiteral("listContacts"), {},
                             [this, key = s->key, gen, migrating](const QJsonValue &, const QString &error) {
                    AccountSession *current = session(key);
                    if (!current || current->connectGen != gen || m_wiping || !error.isEmpty()) return;
                    if (migrating) {
                        QTimer::singleShot(0, this, [this, key, gen] {
                            AccountSession *next = session(key);
                            if (next && next->connectGen == gen && !m_wiping) connectSession(next, true);
                        });
                    } else {
                        backendRotationComplete(key);
                    }
                });
            }
            s->status = QStringLiteral("connected");
            s->statusText = tr("Connected");
            s->connected = true;
            refreshSessionStatus(s);
            m_convs.setAccount(s->accountId);
            if (s->backend == QLatin1String("signal")) {
                m_importActive = false;
                m_importSeen.clear();
                closeImportScreen();
                beginCatchUp();
            }
            loadContactsAndGroups(s);
            if (s->backend == QLatin1String("signal")) startHistoryImportReplay(s);
            else if (kind == Backends::Kind::Telegram) startTelegramHistoryImport(s);
            if (s->key == activeAccountKey()) {
                setConnected(true);
                m_view->setSelfKey(selfKeyForChat(Accounts::chatKey(s->key, s->accountId)));
            }
            refreshAccountsMenu();
            refreshList();
        });
    });
}

void MainWindow::connectBackend(Backends::Kind kind)
{
    const QString backend = Backends::id(kind);
    bool any = false;
    for (const QString &key : m_sessionOrder) {
        AccountSession *s = session(key);
        if (!s || s->backend != backend) continue;
        any = true;
        if (s->enabled) connectSession(s);
    }
    if (any) return;

    // No configured account for this backend yet: ask the program which accounts exist.
    const QString path = Backends::resolve(kind);
    if (path.isEmpty() || !Backends::enabled(kind)) return;
    SignalCli &probe = cliFor(kind);
    probe.stop();
    probe.setExecutable(path);
    probe.setSecret(m_historySecret);
    probe.setPreviousSecret(QString());
    const int gen = ++connectGenOf(kind);
    probe.queryVersion([this, kind, gen](const SignalCli::Result &r, const QString &version) {
        if (gen != connectGenOf(kind)) return;
        if (!r.ok) {
            if (kind == m_backend) {
                setConnected(false);
                showCliProblem(tr("%1 could not be run.").arg(Backends::program(kind)), r);
            }
            return;
        }
        Backends::Kind reported = Backends::Kind::Signal;
        if (!Backends::kindOfVersionLine(version, &reported) || reported != kind) {
            if (kind == m_backend) showUnsupportedBackend(version);
            return;
        }
        if (kind == m_backend) {
            m_backendVersion = version.section(QLatin1Char(' '), 1, 1);
            m_version = version.section(QStringLiteral("compatible with signal-cli "), 1, 1);
            syncSettingsDialog();
        }
        cliFor(kind).queryAccounts([this, kind, gen](const SignalCli::Result &r, const QStringList &accounts) {
            if (gen != connectGenOf(kind)) return;
            if (!r.ok && accounts.isEmpty()) {
                if (kind == m_backend) {
                    setConnected(false);
                    showCliProblem(tr("The accounts could not be listed."), r);
                }
                return;
            }
            QStringList available = accounts;
            const QStringList removed = QSettings().value(Backends::removedAccountsKey(kind)).toStringList();
            if (!removed.isEmpty())
                available.removeIf([&removed](const QString &a) { return removed.contains(a); });
            if (available.isEmpty()) {
                if (kind == m_backend) setConnected(false);
                refreshAccountsMenu();
                if (kind != m_backend) return;
                // On a fresh first start no protocol has been chosen yet. Do not single out
                // one backend; open the accounts overview where the user can add any.
                if (sessions().isEmpty()) {
                    QMessageBox::information(this, tr("No account"),
                                             tr("No account is set up yet.\n\n"
                                                "Use the accounts overview to add one."));
                    if (gen == connectGenOf(kind)) openAccountsDialog();
                    return;
                }
                const bool add = QMessageBox::question(
                                     this, tr("No %1 account").arg(Backends::name(kind)),
                                     tr("%1 reports that no account is set up yet.\n\nAdd one now?")
                                         .arg(Backends::program(kind))) == QMessageBox::Yes;
                if (add && gen == connectGenOf(kind)) addBackendAccount(static_cast<int>(kind));
                return;
            }
            QString account = QSettings().value(Backends::accountKey(kind)).toString();
            if (!available.contains(account)) account = available.first();
            if (gen != connectGenOf(kind)) return;
            if (kind == Backends::Kind::Matrix) m_matrixAccount = account;
            else if (kind == Backends::Kind::Irc) m_ircAccount = account;
            else if (kind == Backends::Kind::Xmpp) m_xmppAccount = account;
            else if (kind == Backends::Kind::Telegram) m_telegramAccount = account;
            else m_account = account;
            QSettings s;
            s.setValue(Backends::accountKey(kind), account);
            QString activeKey;
            QList<AccountSession *> discovered;
            for (const QString &id : available) {
                const QString key = Accounts::add(Backends::id(kind), id, true);
                if (key.isEmpty()) continue;
                AccountSession *added = ensureSession(Accounts::Entry{key, Backends::id(kind), id, true});
                if (!added) continue;
                discovered.append(added);
                if (id == account) activeKey = key;
            }
            if (!activeKey.isEmpty()) {
                m_activeAccountKey = activeKey;
                m_backend = kind;
            }
            refreshAccountsMenu();
            for (AccountSession *added : discovered) {
                if (added->enabled) connectSession(added);
            }
        });
    });
}

void MainWindow::startBackends()
{
    for (const Backends::Kind kind : Backends::all()) {
        if (!Backends::enabled(kind) || Backends::resolve(kind).isEmpty()) continue;
        connectBackend(kind);
    }
}

void MainWindow::connectAccount()
{
    connectBackend(m_backend);
}

void MainWindow::showCliProblem(const QString &title, const SignalCli::Result &r)
{
    setConnected(false);
    QMessageBox box(this);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(tr("%1 problem").arg(Backends::program(m_backend)));
    box.setText(title + QStringLiteral("\n\n") + r.describe());
    box.setInformativeText(tr("Command: %1\n\nThis does not mean that no account is linked. Check that the command "
                              "works in a terminal.")
                               .arg(SignalCli::maskNumbers(r.command)));
    QPushButton *retry = box.addButton(tr("Retry"), QMessageBox::AcceptRole);
    QPushButton *pick = box.addButton(tr("Choose backend program …"), QMessageBox::ActionRole);
    box.addButton(QMessageBox::Close);
    box.exec();
    if (box.clickedButton() == retry)
        QTimer::singleShot(0, this, &MainWindow::connectAccount);
    else if (box.clickedButton() == pick)
        chooseExecutable();
}

// The selected program does not identify itself as corvus-cli (e.g. a signal-cli was chosen).
void MainWindow::showUnsupportedBackend(const QString &reportedVersion)
{
    setConnected(false);
    QMessageBox box(this);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(tr("Unsupported backend"));
    box.setText(tr("The selected program is not a Corvus backend.\n\nCorvus needs corvus-cli for Signal, "
                    "corvus-matrix for Matrix, corvus-irc for IRC, corvus-xmpp for XMPP or corvus-gram for Telegram."));
    box.setInformativeText(tr("It reports: %1").arg(reportedVersion.trimmed().left(200)));
    QPushButton *dl = box.addButton(tr("Get corvus-cli"), QMessageBox::HelpRole);
    QPushButton *pick = box.addButton(tr("Choose backend program …"), QMessageBox::ActionRole);
    box.addButton(QMessageBox::Close);
    box.exec();
    if (box.clickedButton() == dl)
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/ada-h00k/corvus-cli/releases/latest")));
    else if (box.clickedButton() == pick)
        QTimer::singleShot(0, this, &MainWindow::chooseExecutable);
}

void MainWindow::reconnect()
{
    connectAccount();
}

void MainWindow::linkDevice()
{
    if (cliFor(Backends::Kind::Signal).executable().isEmpty() && !ensureExecutable()) return;
    flushStaged();
    const bool hadSession = !primaryAccountKey(Backends::Kind::Signal).isEmpty();
    SignalCli &primary = cliFor(Backends::Kind::Signal);
    primary.stop();
    LinkDialog dlg(primary.executable(), this);
    dlg.setSecret(m_historySecret);
    if (dlg.exec() != QDialog::Accepted) {
        if (hadSession) connectBackend(Backends::Kind::Signal);
        return;
    }
    // `corvus-cli link` adds a new account without touching the linked ones. Ask the
    // backend which accounts exist now and add the ones not in the registry yet.
    primary.setSecret(m_historySecret);
    primary.setPreviousSecret(QString());
    primary.queryAccounts([this](const SignalCli::Result &r, const QStringList &accounts) {
        QStringList added;
        for (const QString &account : accounts) {
            const QString key = Accounts::add(QStringLiteral("signal"), account, true);
            if (key.isEmpty()) continue;
            if (!session(key)) {
                ensureSession(Accounts::Entry{key, QStringLiteral("signal"), account, true});
                added.append(key);
            }
        }
        if (added.isEmpty()) {
            connectBackend(Backends::Kind::Signal);
            return;
        }
        const QString first = added.first();
        m_activeAccountKey = first;
        m_backend = Backends::Kind::Signal;
        for (const QString &key : added) {
            AccountSession *s = session(key);
            if (!s) continue;
            if (ensureSessionHistory(s) != SC_OK) {
                QMessageBox::critical(this, tr("Chat history"), HistoryStore::errorText(SC_ERR_IO));
                return;
            }
        }
        refreshAccountsMenu();
        // Linking stops the primary session before the dialog opens. Reconnect every
        // enabled Signal account, not only the new one, or the accounts that were
        // already there stay disconnected and their chats keep a disabled composer.
        connectBackend(Backends::Kind::Signal);
    });
}

// After a successful re-link the old account is gone. Its chat history file goes too, and
// everything remembered about the old account is dropped so the UI starts from zero. The
// fresh history is created with the same unlock: the backend's new keyring was wrapped with
// this secret while linking (LinkDialog passes it), and every corvus-cli process gets it,
// so backend and history stay in sync.
bool MainWindow::resetForFreshStart()
{
    if (m_recorder && m_recorder->isRecording()) stopVoiceRecording(false);
    stopLocalTyping();
    m_store.close();
    QFile::remove(historyPath());

    m_convs.clear();
    m_groupMembers.clear();
    m_groupInfos.clear();
    m_memberAvatarKeys.clear();
    m_placeholderAvatars.clear();
    m_knownSafety.clear();
    m_knownSafetyAccount.clear();
    m_safetyChanged.clear();
    m_identityCheckedMs.clear();
    m_invitations.clear();
    m_invitationsByAccount.clear();
    m_matrixInvites.clear();
    m_pendingSends.clear();
    ++m_thumbGen;
    m_thumbQueue.clear();
    m_thumbInFlight = 0;
    m_thumbPending.clear();
    m_downloadedIds.clear();
    m_alias.clear();
    m_contactNames.clear();
    m_profileNames.clear();
    m_contacts.clear();
    m_phoneArchived.clear();
    m_newChats.clear();
    m_hiddenContacts.clear();
    m_declined.clear(); // persisted as history records; the fresh store starts without any
    m_leftGroups.clear();
    m_unlistedGroups.clear();
    m_drafts.clear();
    m_pendingReadReceipts.clear();
    m_typingUntil.clear();
    m_voiceFiles.clear();
    m_importSeen.clear();
    m_importActive = false;
    m_importTelegram = false;
    m_importTotal = 0;
    m_importDone = 0;
    m_importChatsTotal = 0;
    m_importChatsDone = 0;
    m_importMessagesDone = 0;
    m_telegramHistoryLoaded.clear();
    m_telegramFullyImported.clear();
    closeImportScreen();
    if (m_audioPlayer) {
        m_audioPlayer->stop();
        m_audioPlayer->setSource(QUrl());
    }
    m_audioKey.clear();
    m_audioMessageTs = 0;
    m_audioAttachmentIndex = -1;
    m_audioLoading = false;
    m_audioPositionMs = 0;
    m_audioDurationMs = 0;
    m_replyQuote = Quote();
    updateReplyBar();
    m_draftLinkPreview = LinkPreview();
    m_previewRequestedUrl.clear();
    m_previewRequestedText.clear();
    m_dismissedPreviewUrl.clear();
    m_pendingPreviewSendText.clear();
    m_linkPreviewGeneration++;
    m_linkPreviewLoading = false;
    m_sendAfterLinkPreview = false;
    m_contactSearch->clear();
    m_searchEdit->clear();
    m_showArchived = false;
    m_current.clear();
    m_trayUnread = -1; // force an icon refresh
    updateTray();

    // Safety numbers accepted for the old account mean nothing for the new one, and the
    // account choice starts over.
    QSettings settings;
    if (!m_account.isEmpty())
        settings.remove(QStringLiteral("knownSafetyNumbers/") + m_account);
    else
        settings.remove(QStringLiteral("knownSafetyNumbers"));
    settings.remove(QStringLiteral("account"));
    m_account.clear();

    QApplication::setOverrideCursor(Qt::WaitCursor);
    int rc = SC_OK;
    QFile::remove(historyPath());
    if (!sessions().isEmpty()) {
        if (AccountSession *s = sessions().first()) {
            if (s->store && s->store->isOpen()) s->store->close();
            rc = ensureSessionHistory(s);
        }
    } else {
        rc = m_store.create(historyPath(), m_historySecret);
    }
    QApplication::restoreOverrideCursor();
    if (rc != SC_OK) {
        QMessageBox::critical(this, tr("Chat history"), HistoryStore::errorText(rc));
        return false;
    }
    refreshList();
    showConversation();
    return true;
}

void MainWindow::setConnected(bool connected)
{
    QTimer::singleShot(0, this, [this] { syncSettingsDialog(); });
    m_input->setEnabled(connected);
    m_expandInputBtn->setEnabled(connected);
    m_sendBtn->setEnabled(connected);
    m_attachBtn->setEnabled(connected);
    m_emojiBtn->setEnabled(connected);
    m_composerConnected = connected;
    updateAttachBar();
    updateRecordingUi();
}

// ----------------------------------------------------- Contacts / groups

// Best human-readable name signal-cli knows for a listContacts entry: the address-book name,
// else the Signal profile name (given + family name).
static QString contactProfileName(const QJsonObject &c)
{
    QString name = c.value(QStringLiteral("name")).toString().trimmed();
    if (!name.isEmpty()) return name;
    const QJsonObject profile = c.value(QStringLiteral("profile")).toObject();
    name = (profile.value(QStringLiteral("givenName")).toString() + QLatin1Char(' ') +
            profile.value(QStringLiteral("familyName")).toString()).simplified();
    if (!name.isEmpty()) return name;
    name = (c.value(QStringLiteral("givenName")).toString() + QLatin1Char(' ') +
            c.value(QStringLiteral("familyName")).toString()).simplified();
    if (!name.isEmpty()) return name;
    return c.value(QStringLiteral("profileName")).toString().trimmed();
}

void MainWindow::loadContactsAndGroups(AccountSession *session)
{
    if (!session || !session->cli) return;
    const auto kind = backendKind(session->backend);
    if (kind == Backends::Kind::Xmpp || kind == Backends::Kind::Telegram) {
        const QString accountKey = session->key;
        auto q = [accountKey](const QString &localKey) {
            return localKey.isEmpty() ? QString() : Accounts::chatKey(accountKey, localKey);
        };
        SignalCli *client = session->cli;
        const QString selfKey = q(session->accountId);
        client->call(QStringLiteral("listContacts"), {}, [this, q, accountKey, selfKey, kind](const QJsonValue &res, const QString &err) {
            if (!err.isEmpty()) return;
            QSet<QString> freshContacts;
            QSet<QString> freshHidden;
            for (const QJsonValue &cv : res.toArray()) {
                const QJsonObject c = cv.toObject();
                const QString uuid = c.value(QStringLiteral("uuid")).toString();
                if (uuid.isEmpty()) continue;
                const QString key = q(uuid);
                if (key == selfKey) continue;
                QString title = c.value(QStringLiteral("name")).toString().trimmed();
                if (title.isEmpty()) title = c.value(QStringLiteral("profileName")).toString().trimmed();
                if (title.isEmpty()) title = uuid;
                m_contactNames.insert(key, title);
                m_profileNames.insert(key, title);
                if (c.value(QStringLiteral("isHidden")).toBool()) {
                    if (!m_declined.contains(key)) {
                        m_hiddenContacts.insert(key, title);
                        freshHidden.insert(key);
                    }
                    continue;
                }
                m_hiddenContacts.remove(key);
                m_contacts.insert(key, title);
                freshContacts.insert(key);
                if (kind == Backends::Kind::Xmpp) {
                    // XMPP servers keep a real contact list (roster). Keep a chat row
                    // for every roster contact so it shows up before the first message.
                    if (c.value(QStringLiteral("isContact")).toBool())
                        conv(key, title);
                }
                if (kind == Backends::Kind::Telegram) {
                    // Telegram also lists address book contacts without any chat
                    // history. Keep a chat row for them so they show up in Corvus.
                    if (c.value(QStringLiteral("isContact")).toBool() ||
                        c.value(QStringLiteral("isChat")).toBool())
                        conv(key, title);
                    const QJsonObject lastMessage = c.value(QStringLiteral("lastMessage")).toObject();
                    if (!lastMessage.isEmpty()) onHistoryEnvelope(lastMessage, accountKey);
                }
            }
            for (const QString &key : m_contacts.keys())
                if (Accounts::chatAccountKey(key) == accountKey && !freshContacts.contains(key))
                    m_contacts.remove(key);
            for (const QString &key : m_hiddenContacts.keys())
                if (Accounts::chatAccountKey(key) == accountKey && !freshHidden.contains(key))
                    m_hiddenContacts.remove(key);
            refreshList();
        });
        refreshGroups({}, session);
        return;
    }
    if (kind != Backends::Kind::Signal) {
        refreshGroups({}, session);
        return;
    }
    const QString accountKey = session->key;
    const QString selfAccount = session->accountId;
    auto q = [accountKey](const QString &localKey) {
        return localKey.isEmpty() ? QString() : Accounts::chatKey(accountKey, localKey);
    };
    SignalCli *client = session->cli;
    const QString selfKey = q(selfAccount);

    // Our own UUID: messages from others mention us by UUID, but the account id is the
    // phone number. The alias maps the qualified UUID to the qualified phone number.
    if (!selfAccount.isEmpty() && selfAccount.startsWith(QLatin1Char('+'))) {
        client->call(QStringLiteral("listContacts"), {{QStringLiteral("recipients"), QJsonArray{selfAccount}}},
                     [this, q, accountKey, selfAccount, selfKey](const QJsonValue &res, const QString &err) {
            if (!err.isEmpty()) {
                qWarning() << "[corvus-mention-dbg] self listContacts failed:" << err;
                return;
            }
            bool changed = false;
            for (const QJsonValue &cv : res.toArray()) {
                const QJsonObject c = cv.toObject();
                const QString uuid = c.value(QStringLiteral("uuid")).toString();
                const QString number = c.value(QStringLiteral("number")).toString();
                if (uuid.isEmpty() || (number != selfAccount && uuid != selfAccount)) continue;
                const QString qualifiedUuid = q(uuid);
                if (qualifiedUuid != selfKey && m_alias.value(qualifiedUuid) != selfKey) {
                    m_alias.insert(qualifiedUuid, selfKey);
                    changed = true;
                }
            }
            if (changed && m_convs.contains(m_current) && m_convs.value(m_current).isGroup
                && Accounts::chatAccountKey(m_current) == accountKey)
                showConversation(true);
        });
    }
    // Names for people who are not in the address book (group members) for @mentions.
    client->call(QStringLiteral("listContacts"), {{QStringLiteral("allRecipients"), true}},
                 [this, q, accountKey](const QJsonValue &res, const QString &err) {
        if (!err.isEmpty()) return;
        for (const QJsonValue &cv : res.toArray()) {
            const QJsonObject c = cv.toObject();
            const QString name = contactProfileName(c);
            if (name.isEmpty()) continue;
            for (const QString &id : {c.value(QStringLiteral("number")).toString(),
                                      c.value(QStringLiteral("uuid")).toString()})
                if (!id.isEmpty()) m_profileNames.insert(q(id), name);
        }
        if (m_convs.contains(m_current) && m_convs.value(m_current).isGroup
            && Accounts::chatAccountKey(m_current) == accountKey)
            showConversation(true);
    });
    m_avatarTried.clear();
    m_avatarBusy.clear();
    m_avatarInFlight = 0;
    client->call(QStringLiteral("listContacts"), {}, [this, q, accountKey, selfKey](const QJsonValue &res, const QString &err) {
        if (!err.isEmpty()) return;
        for (const QJsonValue &cv : res.toArray()) {
            const QJsonObject c = cv.toObject();
            const QString number = c.value(QStringLiteral("number")).toString();
            const QString uuid = c.value(QStringLiteral("uuid")).toString();
            const QString localKey = !number.isEmpty() ? number : uuid;
            if (localKey.isEmpty()) continue;
            const QString key = q(localKey);
            if (!number.isEmpty() && !uuid.isEmpty()) m_alias.insert(q(uuid), key);
            if (key == selfKey) continue; // Note to Self is managed locally

            QString title = c.value(QStringLiteral("name")).toString();
            if (title.isEmpty()) title = c.value(QStringLiteral("profileName")).toString();
            if (!title.isEmpty()) m_contactNames.insert(key, title);
            {
                const QString profileName = contactProfileName(c);
                if (!profileName.isEmpty()) {
                    m_profileNames.insert(key, profileName);
                    if (!uuid.isEmpty()) m_profileNames.insert(q(uuid), profileName);
                }
            }

            const bool blocked = c.value(QStringLiteral("isBlocked")).toBool();
            if (c.value(QStringLiteral("isHidden")).toBool()) {
                m_hiddenContacts.insert(key, title.isEmpty() ? key : title);
                continue;
            }
            m_hiddenContacts.remove(key);
            const QJsonValue isContactValue = c.value(QStringLiteral("isContact"));
            const bool phoneHasContact = !isContactValue.isBool() || isContactValue.toBool();
            if ((!blocked || m_convs.contains(key)) && (phoneHasContact || m_convs.contains(key)))
                m_contacts.insert(key, title.isEmpty() ? key : title);

            const bool sig = c.value(QStringLiteral("isArchived")).toBool();
            m_phoneArchived.insert(key, sig); // a chat created later records the phone state in sigArchived
            const bool createdBeforeSync = m_newChats.remove(key);
            if (!m_convs.contains(key)) continue;

            const Conversation cv2 = conv(key, key);
            if (blocked != cv2.blocked) {
                m_convs.setField(key, QStringLiteral("blocked"), blocked);
                persist(Records::blocked(key, blocked));
            }
            const int expiration = c.value(QStringLiteral("messageExpirationTime")).toInt();
            if (cv2.expirationSeconds != expiration) {
                m_convs.setField(key, QStringLiteral("expirationSeconds"), expiration);
                persist(Records::expiration(key, expiration));
            }
            if (title.isEmpty()) title = cv2.storedName.isEmpty() ? key : cv2.storedName;
            title = cv2.localNickname.isEmpty() ? title : cv2.localNickname;
            if (cv2.title != title) m_convs.setField(key, QStringLiteral("title"), title);

            if (sig != cv2.sigArchived) {
                m_convs.setField(key, QStringLiteral("sigArchived"), sig);
                // A chat created in this run keeps its unarchived state; only a phone
                // folder change for a known chat moves it into or out of the archive.
                if (!createdBeforeSync) {
                    m_convs.setField(key, QStringLiteral("archived"), sig);
                    persist(Records::archive(key, sig, sig));
                }
            }
        }
        pruneEmptyChats();
        refreshList();
        checkIdentities();
    });

    refreshGroups({}, session);
}

// An empty one-to-one chat that nobody is using: no message, no draft, no pending send, not
// open, no nickname, not blocked, no disappearing-messages timer. Signal Desktop and the phone
// do not list those, and Corvus ended up with them for contacts that had been removed there (a
// chat typed in under a username, an archive flag that stayed set, ...).
bool MainWindow::isEmptyGhost(const Conversation &c) const
{
    if (c.isGroup || c.key.startsWith(QLatin1String("g:")) || !c.msgs.isEmpty() || c.blocked) return false;
    // Telegram address book contacts and XMPP roster contacts stay visible even
    // before the first message, so people without a chat history are not missing
    // from the list.
    const Backends::Kind kind = Backends::kindOfConversation(c.key);
    if ((kind == Backends::Kind::Telegram || kind == Backends::Kind::Xmpp) &&
        m_contacts.contains(c.key))
        return false;
    if (isNoteToSelf(c.key) || c.key == m_current || !c.localNickname.isEmpty() || c.expirationSeconds > 0) return false;
    if (m_drafts.contains(c.key)) return false;
    for (auto p = m_pendingSends.cbegin(); p != m_pendingSends.cend(); ++p)
        if (p->conversationKey == c.key) return false;
    return true;
}

// What the chat list, the archive counter, the unread badge and the forward dialog leave out: empty
// ghost chats, and groups that are gone from the account: the backend reports them as not a member,
// or they are missing from the phone's own group list (a group left or deleted on the phone or in
// Signal Desktop, where this device never learned about it). Signal Desktop and the phone show only
// that list, so a group left elsewhere disappears here as well; its history stays on disk and it is
// listed again if the phone's list has it again. The open chat is always kept.
bool MainWindow::isHiddenChat(const Conversation &c) const
{
    if (isEmptyGhost(c)) return true;
    if (!c.isGroup || c.key == m_current) return false;
    return m_leftGroups.contains(c.key) || m_unlistedGroups.contains(c.key);
}

// Removes those chats for good (the history file is compacted), once per connect.
void MainWindow::pruneEmptyChats()
{
    QStringList stale;
    for (auto it = m_convs.cbegin(); it != m_convs.cend(); ++it)
        if (isEmptyGhost(it.value())) stale.append(it.key());
    if (stale.isEmpty()) return;
    for (const QString &key : std::as_const(stale)) {
        qInfo() << "[corvus] removing empty chat:" << SignalCli::maskNumbers(key);
        m_convs.remove(key);
    }
    rewriteHistoryAsync(QString(), [this](int rc) {
        if (rc != SC_OK) handleHistoryWriteError(rc);
    });
}

void MainWindow::refreshGroups(std::function<void()> done, AccountSession *sess)
{
    if (!sess) sess = session(activeAccountKey());
    if (!sess || !sess->cli) return;
    const auto kind = backendKind(sess->backend);
    const QString accountKey = sess->key;
    const QString selfAccount = sess->accountId;
    auto q = [accountKey](const QString &localKey) {
        return localKey.isEmpty() ? QString() : Accounts::chatKey(accountKey, localKey);
    };
    SignalCli *client = sess->cli;
    client->call(QStringLiteral("listGroups"), {}, [this, done, kind, accountKey, selfAccount, q, client](const QJsonValue &res, const QString &err) {
        if (!err.isEmpty()) return;
        QList<GroupInfo::Info> invitations;
        QSet<QString> matrixInvites;
        QSet<QString> matrixJoined;
        QList<QPair<QString, QString>> matrixRooms; // qualified chat key, raw room id
        QSet<QString> left;
        QSet<QString> ircJoined;
        QSet<QString> unlisted;
        QHash<QString, GroupInfo::Info> inviteInfos;
        for (const QJsonValue &gv : res.toArray()) {
            const QJsonObject g = gv.toObject();
            if (g.contains(QStringLiteral("isMember")) && !g.value(QStringLiteral("isMember")).toBool()) {
                const QString leftId = g.value(QStringLiteral("id")).toString();
                const GroupInfo::Info info = GroupInfo::parseOne(g);
                if (kind == Backends::Kind::Matrix) {
                    if (g.value(QStringLiteral("invited")).toBool() && !info.id.isEmpty()
                        && !info.isTerminated) {
                        const QString key = q(QStringLiteral("g:") + info.id);
                        matrixInvites.insert(key);
                        inviteInfos.insert(key, info);
                    } else if (!leftId.isEmpty())
                        left.insert(q(QStringLiteral("g:") + leftId));
                    continue;
                }
                if (!leftId.isEmpty()) left.insert(q(QStringLiteral("g:") + leftId));
                bool invited = false;
                for (const GroupInfo::Member &m : info.pending)
                    if (m.is(selfAccount)) invited = true;
                if (invited && !info.id.isEmpty() && !info.isTerminated) invitations.append(info);
                continue;
            }
            const QString id = g.value(QStringLiteral("id")).toString();
            if (id.isEmpty()) continue;
            const QString localGroup = QStringLiteral("g:") + id;
            const QString qualifiedGroup = q(localGroup);
            if (kind == Backends::Kind::Matrix) {
                matrixJoined.insert(qualifiedGroup);
                matrixRooms.append({qualifiedGroup, id});
            } else if (kind == Backends::Kind::Irc || kind == Backends::Kind::Xmpp ||
                       kind == Backends::Kind::Telegram) {
                ircJoined.insert(qualifiedGroup);
            }
            const QJsonValue listedValue = g.value(QStringLiteral("isListed"));
            if (listedValue.isBool() && !listedValue.toBool()) unlisted.insert(qualifiedGroup);
            QString title = g.value(QStringLiteral("name")).toString();
            if (title.isEmpty()) title = tr("Group");
            const Conversation c = conv(qualifiedGroup, title, true);
            m_convs.setField(c.key, QStringLiteral("title"), title);
            const GroupInfo::Info groupInfo = GroupInfo::parseOne(g);
            m_groupInfos.insert(c.key, groupInfo);
            if (kind == Backends::Kind::Irc || kind == Backends::Kind::Xmpp ||
                kind == Backends::Kind::Telegram) {
                // IRC member entries carry the server's spelling of the nick; XMPP
                // room members carry their room nick or real JID; Telegram members
                // carry their user id as uuid and their display name.
                for (const QJsonValue &mv : g.value(QStringLiteral("members")).toArray()) {
                    const QJsonObject mo = mv.toObject();
                    const QString name = mo.value(QStringLiteral("name")).toString().trimmed();
                    if (name.isEmpty()) continue;
                    for (const QString &id : {mo.value(QStringLiteral("uuid")).toString(),
                                              mo.value(QStringLiteral("number")).toString()}) {
                        if (id.isEmpty()) continue;
                        m_profileNames.insert(resolveKey(q(id)), name);
                    }
                }
            }
            QStringList memberKeys;
            const QString selfKey = q(selfAccount);
            for (const GroupInfo::Member &member : groupInfo.members) {
                if (member.is(selfAccount)) continue;
                const QString memberKey = resolveKey(q(member.id()));
                if (memberKey.isEmpty() || memberKey == selfKey) continue;
                if (!memberKeys.contains(memberKey)) memberKeys.append(memberKey);
            }
            if (kind != Backends::Kind::Matrix || !m_groupMembers.contains(c.key))
                m_groupMembers.insert(c.key, memberKeys);
            const int expiration = g.value(QStringLiteral("messageExpirationTime")).toInt();
            if (c.expirationSeconds != expiration) {
                m_convs.setField(c.key, QStringLiteral("expirationSeconds"), expiration);
                persist(Records::expiration(c.key, expiration));
            }
        }
        // Matrix listGroups does not include the members (they are Signal-shaped);
        // roomInfo has the joined Matrix users and their display names. Fetch them
        // so @mentions in Matrix rooms can suggest the same people as Signal.
        if (kind == Backends::Kind::Matrix && !matrixRooms.isEmpty()) {
            const QString selfKey = q(selfAccount);
            for (const auto &room : std::as_const(matrixRooms)) {
                const QString qualifiedGroup = room.first;
                const QString roomId = room.second;
                client->call(QStringLiteral("roomInfo"), {{QStringLiteral("roomId"), roomId}},
                           [this, qualifiedGroup, accountKey, selfKey, q](const QJsonValue &roomRes, const QString &roomErr) {
                               if (!roomErr.isEmpty() || !m_convs.contains(qualifiedGroup)) return;
                               if (Accounts::chatAccountKey(qualifiedGroup) != accountKey) return;
                               QStringList memberKeys;
                               for (const QJsonValue &mv : roomRes.toObject().value(QStringLiteral("members")).toArray()) {
                                   const QJsonObject member = mv.toObject();
                                   const QString userId = member.value(QStringLiteral("userId")).toString();
                                   if (userId.isEmpty() || userId == selfKey) continue;
                                   const QString memberKey = resolveKey(q(userId));
                                   if (memberKey.isEmpty() || memberKey == selfKey) continue;
                                   if (!memberKeys.contains(memberKey)) memberKeys.append(memberKey);
                                   const QString name = member.value(QStringLiteral("name")).toString().trimmed();
                                   if (!name.isEmpty() && name != userId) m_profileNames.insert(memberKey, name);
                               }
                               if (!memberKeys.isEmpty() || m_groupMembers.value(qualifiedGroup).isEmpty())
                                   m_groupMembers.insert(qualifiedGroup, memberKeys);
                               if (m_current == qualifiedGroup) {
                                   updateMentionSuggestions();
                                   updateMemberList();
                               }
                           });
            }
        }
        bool currentInviteGone = false;
        auto own = [accountKey](const QString &key) { return Accounts::chatAccountKey(key) == accountKey; };
        if (kind == Backends::Kind::Matrix) {
            const QList<QString> oldInvites = m_matrixInvites.keys();
            for (const QString &key : oldInvites) {
                if (!own(key)) continue;
                if (matrixInvites.contains(key)) continue;
                m_matrixInvites.remove(key);
                // A joined room is a real chat now: keep its conversation and
                // only drop the pending invitation. An invitation that simply
                // disappeared (declined elsewhere, revoked) leaves no chat.
                if (matrixJoined.contains(key)) continue;
                if (m_convs.contains(key) && m_convs.value(key).msgs.isEmpty()) {
                    m_convs.remove(key);
                    if (m_current == key) {
                        currentInviteGone = true;
                        m_current.clear();
                        updateReplyBar();
                        updateAttachBar();
                    }
                }
            }
            for (const QString &key : matrixInvites) {
                const GroupInfo::Info info = inviteInfos.value(key);
                m_matrixInvites.insert(key, info);
                const QString title = info.name.trimmed().isEmpty() ? tr("Group") : info.name.trimmed();
                const Conversation c = conv(key, title, true);
                m_convs.setField(c.key, QStringLiteral("title"), title);
                m_groupInfos.insert(c.key, info);
                m_groupMembers.insert(c.key, QStringList());
            }
        }
        // Replace only this account's entries; other accounts keep theirs.
        auto replaceOwn = [&](QSet<QString> &target, const QSet<QString> &fresh) {
            for (const QString &k : QSet<QString>(target)) if (own(k)) target.remove(k);
            target.unite(fresh);
        };
        if (kind == Backends::Kind::Irc || kind == Backends::Kind::Xmpp ||
            kind == Backends::Kind::Telegram) {
            // IRC, XMPP and Telegram list joined rooms only, so a locally left room
            // stays hidden until the backend reports it as joined again.
            for (const QString &k : QSet<QString>(m_leftGroups))
                if (own(k) && ircJoined.contains(k)) m_leftGroups.remove(k);
        } else {
            replaceOwn(m_leftGroups, left);
        }
        replaceOwn(m_unlistedGroups, unlisted);
        updateInvitations(accountKey, invitations);
        updateMatrixInviteBar();
        refreshList();
        if (currentInviteGone)
            showConversation();
        else if (m_convs.contains(m_current) && m_convs.value(m_current).isGroup)
            m_title->setText(m_convs.value(m_current).title);
        updateMemberList();
        if (done) done();
    });
}

QString MainWindow::memberName(const QString &id) const
{
    const QString key = resolveKey(id);
    if (isNoteToSelf(id) || isNoteToSelf(key)) return tr("You");
    const auto it = m_convs.constFind(key);
    if (it != m_convs.constEnd() && !it->isGroup && it->title != key) return it->title;
    for (const QString &candidate : {key, id}) {
        const QString contactName = m_contactNames.value(candidate);
        if (!contactName.isEmpty()) return contactName;
        const QString profileName = m_profileNames.value(candidate);
        if (!profileName.isEmpty()) return profileName;
    }
    return id;
}

// The title of a group chat. A name the backend just sent with a message wins,
// because it is the name the group has now; then the last group data, then the
// title the chat already has. "Group" is only the last resort, and a room id is
// no name at all.
QString MainWindow::groupTitleFor(const QString &key, const QString &fromMessage)
{
    const QString sent = fromMessage.trimmed();
    const bool usable = !sent.isEmpty() && !sent.startsWith(QLatin1Char('!'));
    if (usable && m_convs.contains(key) && m_convs.value(key).title != sent)
        m_convs.setField(key, QStringLiteral("title"), sent);
    if (usable) return sent;

    const auto info = m_groupInfos.constFind(key);
    if (info != m_groupInfos.constEnd() && !info->name.trimmed().isEmpty()) return info->name.trimmed();
    if (m_convs.contains(key)) {
        const QString title = m_convs.value(key).title;
        if (!title.isEmpty() && title != tr("Group") && !title.startsWith(QLatin1Char('!'))) return title;
    }
    return tr("Group");
}

QList<GroupDialog::Contact> MainWindow::groupContacts(const QString &accountKey) const
{
    const bool scoped = !accountKey.isEmpty();
    const QString self = scoped ? Accounts::chatKey(accountKey, accountIdOfKey(accountKey)) : QString();
    QHash<QString, QString> people; // key -> name
    for (auto it = m_contactNames.cbegin(); it != m_contactNames.cend(); ++it) {
        if (scoped && Accounts::chatAccountKey(it.key()) != accountKey) continue;
        people.insert(backendLocalId(it.key()), it.value());
    }
    for (const Conversation &c : m_convs) {
        if (c.isGroup || isEmptyGhost(c)) continue;
        if (scoped && Accounts::chatAccountKey(c.key) != accountKey) continue;
        if (scoped && (c.key == self || isNoteToSelf(c.key))) continue;
        const QString local = backendLocalId(c.key);
        if (!people.contains(local)) people.insert(local, c.title.isEmpty() ? local : c.title);
    }
    QList<GroupDialog::Contact> list;
    for (auto it = people.cbegin(); it != people.cend(); ++it)
        list.append({it.key(), it.value()});
    std::sort(list.begin(), list.end(), [](const GroupDialog::Contact &a, const GroupDialog::Contact &b) {
        return a.name.localeAwareCompare(b.name) < 0;
    });
    return list;
}

void MainWindow::updateInvitations(const QString &accountKey, const QList<GroupInfo::Info> &invitations)
{
    if (invitations.isEmpty()) m_invitationsByAccount.remove(accountKey);
    else m_invitationsByAccount.insert(accountKey, invitations);
    m_invitations.clear();
    for (const auto &list : std::as_const(m_invitationsByAccount))
        m_invitations.append(list);
    if (m_invitesAction) m_invitesAction->setEnabled(!m_invitations.isEmpty());
}

void MainWindow::openGroupInvitations()
{
    if (m_invitations.isEmpty()) return;
    QList<GroupInfo::Info> all;
    QStringList accountKeys;
    QHash<QString, SignalCli *> clis;
    for (auto it = m_invitationsByAccount.cbegin(); it != m_invitationsByAccount.cend(); ++it) {
        AccountSession *s = session(it.key());
        if (!s || !s->cli || !s->cli->isRunning()) continue;
        clis.insert(it.key(), s->cli);
        for (const GroupInfo::Info &info : it.value()) {
            all.append(info);
            accountKeys.append(it.key());
        }
    }
    if (all.isEmpty()) return;
    auto *dialog = new GroupInvitesDialog(all, clis, accountKeys, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &GroupInvitesDialog::joinedIn, this,
            [this](const QString &accountKey, const QString &id) {
        const QString key = Accounts::chatKey(accountKey, QStringLiteral("g:") + id);
        refreshGroups([this, key] {
            if (!m_convs.contains(key)) return;
            m_showArchived = false;
            switchConversation(key);
            refreshList();
            showConversation();
        }, session(accountKey));
    });
    connect(dialog, &GroupInvitesDialog::declinedIn, this, [this](const QString &accountKey, const QString &) {
        refreshGroups({}, session(accountKey));
    });
    dialog->show();
}

// An open Matrix invitation: the chat shows the invitation and two buttons.
void MainWindow::updateMatrixInviteBar()
{
    const auto it = m_matrixInvites.constFind(m_current);
    const bool show = it != m_matrixInvites.constEnd();
    if (!m_matrixInviteBar) return;
    m_matrixInviteBar->setVisible(show);
    if (show) {
        const QString title = it->name.trimmed().isEmpty() ? tr("Group") : it->name.trimmed();
        m_matrixInviteLabel->setText(tr("You have been invited to join “%1”.").arg(title));
        if (m_matrixInviteShownKey != m_current) {
            m_matrixInviteShownKey = m_current;
            m_matrixInviteStatus->clear();
            m_matrixInviteStatus->hide();
        }
        m_matrixInviteAccept->setEnabled(true);
        m_matrixInviteDecline->setEnabled(true);
    } else if (!m_matrixInviteShownKey.isEmpty()) {
        m_matrixInviteShownKey.clear();
    }
    updateRecordingUi();
}

void MainWindow::acceptMatrixInvite(const QString &key)
{
    if (!m_matrixInvites.contains(key) || !cliForChat(key).isRunning()) return;
    const QString localKey = Accounts::chatLocalKey(key);
    const QString roomId = localKey.startsWith(QLatin1String("g:")) ? localKey.mid(2) : localKey;
    m_matrixInviteAccept->setEnabled(false);
    m_matrixInviteDecline->setEnabled(false);
    m_matrixInviteStatus->setStyleSheet(QString());
    m_matrixInviteStatus->setText(tr("Joining …"));
    m_matrixInviteStatus->show();
    QPointer<MainWindow> self(this);
    cliForChat(key).call(QStringLiteral("joinRoom"), {{QStringLiteral("roomId"), roomId}},
                     [self, key](const QJsonValue &, const QString &err) {
        if (!self) return;
        if (!err.isEmpty()) {
            self->m_matrixInviteStatus->setText(tr("Could not join the group: %1").arg(err));
            self->m_matrixInviteStatus->setStyleSheet(QStringLiteral("color: #c0392b;"));
            self->m_matrixInviteStatus->show();
            self->m_matrixInviteAccept->setEnabled(true);
            self->m_matrixInviteDecline->setEnabled(true);
            return;
        }
        self->refreshGroups([self, key] {
            if (!self || !self->m_convs.contains(key)) return;
            self->m_showArchived = false;
            self->switchConversation(key);
            self->refreshList();
            self->showConversation();
        }, self ? self->sessionForConversation(key) : nullptr);
    });
}

void MainWindow::declineMatrixInvite(const QString &key)
{
    if (!m_matrixInvites.contains(key) || !cliForChat(key).isRunning()) return;
    const QString localKey = Accounts::chatLocalKey(key);
    const QString roomId = localKey.startsWith(QLatin1String("g:")) ? localKey.mid(2) : localKey;
    const QString title = m_convs.contains(key) ? m_convs.value(key).title : tr("the group");
    if (QMessageBox::question(this, tr("Decline invitation"),
                              tr("Decline the invitation to “%1”?").arg(title.toHtmlEscaped())) != QMessageBox::Yes)
        return;
    m_matrixInviteAccept->setEnabled(false);
    m_matrixInviteDecline->setEnabled(false);
    m_matrixInviteStatus->setStyleSheet(QString());
    m_matrixInviteStatus->setText(tr("Declining …"));
    m_matrixInviteStatus->show();
    QPointer<MainWindow> self(this);
    cliForChat(key).call(QStringLiteral("leaveRoom"), {{QStringLiteral("roomId"), roomId}},
                     [self, key](const QJsonValue &, const QString &err) {
        if (!self) return;
        if (!err.isEmpty()) {
            self->m_matrixInviteStatus->setText(tr("Could not decline the invitation: %1").arg(err));
            self->m_matrixInviteStatus->setStyleSheet(QStringLiteral("color: #c0392b;"));
            self->m_matrixInviteStatus->show();
            self->m_matrixInviteAccept->setEnabled(true);
            self->m_matrixInviteDecline->setEnabled(true);
            return;
        }
        self->refreshGroups({}, self->sessionForConversation(key));
    });
}

// ------------------------------------------------------ Voice messages

bool MainWindow::allVoiceNotes(const QStringList &files) const
{
    if (files.isEmpty()) return false;
    for (const QString &f : files)
        if (!m_voiceFiles.contains(QFileInfo(f).absoluteFilePath())) return false;
    return true;
}

void MainWindow::updateRecordingUi()
{
    const bool recording = m_recorder && m_recorder->isRecording();
    m_recordBar->setVisible(recording);
    if (recording) {
        if (!m_recordBlink->isActive()) m_recordBlink->start();
    } else {
        m_recordBlink->stop();
        m_recordDot->setProperty("blinkOff", false);
        m_recordDot->setStyleSheet(QStringLiteral("color: #c0392b;"));
    }
    // While recording the composer is not usable: what is sent is the recording.
    const bool plainText = isPlainTextBackend(Backends::kindOfConversation(m_current));
    const bool on = m_composerConnected && !recording && !m_matrixInvites.contains(m_current);
    m_input->setEnabled(on);
    m_expandInputBtn->setEnabled(on);
    m_sendBtn->setEnabled(on);
    m_emojiBtn->setEnabled(on);
    m_attachBtn->setVisible(supportsAttachments(Backends::kindOfConversation(m_current)));
    m_micBtn->setVisible(!plainText);
    m_attachBtn->setEnabled(on);
    m_micBtn->setEnabled(on);
}

void MainWindow::startVoiceRecording()
{
    if (!cli().isRunning() || !m_convs.contains(m_current) || m_recorder->isRecording()) return;
    if (!m_editKey.isEmpty()) {
        return;
    }
    const QString why = m_recorder->unavailableReason();
    if (!why.isEmpty()) {
        QMessageBox::warning(this, tr("Voice message"), why);
        return;
    }
    m_recordKey = m_current;
    m_recordSendWhenDone = false;
    m_recordTime->setText(VoiceRecording::durationText(0));
    m_recorder->start(m_tmp.path() + QStringLiteral("/voice"), VoiceRecording::baseName(QDateTime::currentDateTime()));
    updateRecordingUi();
}

void MainWindow::stopVoiceRecording(bool sendWhenDone)
{
    if (!m_recorder->isRecording()) return;
    m_recordSendWhenDone = sendWhenDone;
    m_recorder->stop(); // onVoiceRecorded() follows
}

void MainWindow::cancelVoiceRecording()
{
    if (!m_recorder->isRecording()) return;
    m_recordKey.clear();
    m_recordSendWhenDone = false;
    m_recorder->cancel();
    updateRecordingUi();
}

void MainWindow::onVoiceRecorded(const QString &path, qint64 durationMs)
{
    const bool send = m_recordSendWhenDone;
    const QString key = m_recordKey;
    m_recordSendWhenDone = false;
    m_recordKey.clear();
    updateRecordingUi();
    if (key.isEmpty() || !m_convs.contains(key)) {
        QFile::remove(path);
        return;
    }
    if (durationMs < VoiceRecording::kMinDurationMs) { // an accidental click
        QFile::remove(path);
        return;
    }
    const QString abs = QFileInfo(path).absoluteFilePath();
    m_voiceFiles.insert(abs, durationMs);
    if (key == m_current) {
        addPendingFiles({abs});
        if (send) sendMessage();
    } else {
        Draft &d = m_drafts[key];
        if (!d.files.contains(abs)) d.files << abs;
    }
}

void MainWindow::newGroup(const QString &accountKey)
{
    AccountSession *sig = session(accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Signal) : accountKey);
    if (!sig || !sig->enabled || !sig->cli || !sig->cli->isRunning()) return;
    auto *dialog = new GroupDialog(*sig->cli, sig->accountId, QString(), groupContacts(sig->key),
                                   [this, accountKey = sig->key](const QString &id) {
                                       return memberName(Accounts::chatKey(accountKey, id));
                                   }, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    const QString createdBy = sig->key;
    connect(dialog, &GroupDialog::groupCreated, this, [this, createdBy](const QString &id) {
        const QString key = Accounts::chatKey(createdBy, QStringLiteral("g:") + id);
        refreshGroups([this, key] {
            if (!m_convs.contains(key)) return;
            m_showArchived = false;
            switchConversation(key);
            refreshList();
            showConversation();
        }, session(createdBy));
    });
    dialog->show();
}

// Chat > New conversation > Matrix > account: a direct chat needs only the user id.
// The room itself is created by the backend when the first message goes out.
void MainWindow::newMatrixConversation(const QString &accountKey)
{
    AccountSession *s = session(accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Matrix) : accountKey);
    if (!s || !s->enabled || !s->cli || !s->cli->isRunning()) {
        QMessageBox::warning(this, tr("Matrix"),
                             tr("Matrix is not connected. Check the account in the Accounts menu."));
        return;
    }
    bool ok = false;
    const QString recipient = QInputDialog::getText(this, tr("New Matrix conversation"),
                                                    tr("Matrix user id (e.g. @name:server.org):"),
                                                    QLineEdit::Normal, QString(), &ok)
                                  .trimmed();
    if (!ok || recipient.isEmpty()) return;
    if (!recipient.startsWith(QLatin1Char('@')) || !recipient.contains(QLatin1Char(':'))) {
        QMessageBox::warning(this, tr("New Matrix conversation"),
                             tr("A Matrix user id looks like @name:server.org."));
        return;
    }
    const QString key = Accounts::chatKey(s->key, recipient);
    const QString contactName = m_contactNames.value(key);
    const Conversation c = conv(key, contactName.isEmpty() ? recipient : contactName);
    if (c.archived) setArchived(key, false);
    m_showArchived = false;
    openConversation(key);
    refreshList();
}

// Chat > New group > Matrix > account: the backend creates a private, encrypted room.
void MainWindow::newMatrixGroup(const QString &accountKey)
{
    AccountSession *s = session(accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Matrix) : accountKey);
    if (!s || !s->enabled || !s->cli || !s->cli->isRunning()) {
        QMessageBox::warning(this, tr("Matrix"),
                             tr("Matrix is not connected. Check the account in the Accounts menu."));
        return;
    }
    MatrixGroupDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted) return;
    QJsonObject params;
    params[QStringLiteral("name")] = dialog.groupName();
    if (!dialog.topic().isEmpty()) params[QStringLiteral("topic")] = dialog.topic();
    QJsonArray invite;
    for (const QString &id : dialog.invitees()) invite.append(id);
    params[QStringLiteral("invite")] = invite;
    const QString createdBy = s->key;
    s->cli->call(QStringLiteral("createRoom"), params, [this, createdBy](const QJsonValue &res, const QString &err) {
        if (!err.isEmpty()) {
            QMessageBox::warning(this, tr("New Matrix group"),
                                 tr("Could not create the group: %1").arg(err.toHtmlEscaped()));
            return;
        }
        openMatrixGroup(res.toObject().value(QStringLiteral("roomId")).toString(), createdBy);
    });
}

// Chat > Join group > Matrix > account: join from an id, an alias or an invite link,
// search the public room directory, or pick a room of a space. A joined room
// opens as a chat; a joined space stays in the dialog, which then lists the
// rooms the space holds.
void MainWindow::joinMatrixGroup(const QString &accountKey)
{
    AccountSession *s = session(accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Matrix) : accountKey);
    if (!s || !s->enabled || !s->cli || !s->cli->isRunning()) {
        QMessageBox::warning(this, tr("Matrix"),
                             tr("Matrix is not connected. Check the account in the Accounts menu."));
        return;
    }
    MatrixJoinDialog dialog(*s->cli, this);
    if (dialog.exec() != QDialog::Accepted) return;
    openMatrixGroup(dialog.joinedRoomId(), s->key);
}

// Chat > New conversation > IRC > account: one nickname, the chat is a private message.
void MainWindow::newIrcConversation(const QString &accountKey)
{
    AccountSession *s = session(accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Irc) : accountKey);
    if (!s || !s->enabled || !s->cli || !s->cli->isRunning()) {
        QMessageBox::warning(this, tr("IRC"),
                             tr("IRC is not connected. Check the account in the Accounts menu."));
        return;
    }
    bool ok = false;
    const QString nick = QInputDialog::getText(this, tr("New IRC conversation"),
                                               tr("Nickname:"), QLineEdit::Normal, QString(), &ok)
                             .trimmed();
    if (!ok || nick.isEmpty()) return;
    if (nick.startsWith(QLatin1Char('#')) || nick.startsWith(QLatin1Char('&'))) {
        QMessageBox::warning(this, tr("New IRC conversation"),
                             tr("Enter a nickname. To open a channel use Chat → Join group."));
        return;
    }
    if (nick.contains(QLatin1Char(' ')) || nick.contains(QLatin1Char(','))) {
        QMessageBox::warning(this, tr("New IRC conversation"), tr("That is not a valid nickname."));
        return;
    }
    // The backend keys private chats by the lower-case nickname.
    const QString key = Accounts::chatKey(s->key, QStringLiteral("irc:") + nick.toLower());
    const Conversation existing = conv(key, nick);
    if (existing.archived) setArchived(key, false);
    m_showArchived = false;
    openConversation(key);
    refreshList();
}

// IRC command helpers. The composer treats a line starting with `/` as an
// IRC command and keeps the usual slash commands working.
static void showIrcText(QMainWindow *parent, const QString &title, const QString &text, bool warning)
{
    QMessageBox box(parent);
    box.setWindowTitle(title);
    box.setIcon(warning ? QMessageBox::Warning : QMessageBox::Information);
    box.setTextFormat(Qt::PlainText);
    box.setText(text);
    box.setTextInteractionFlags(Qt::TextSelectableByMouse);
    box.exec();
}

static QString takeIrcToken(QString &rest)
{
    rest = rest.trimmed();
    if (rest.isEmpty()) return QString();
    int index = 0;
    while (index < rest.size() && !rest.at(index).isSpace()) ++index;
    const QString token = rest.left(index);
    rest = rest.mid(index).trimmed();
    return token;
}

static QString normalizeIrcChannelInput(QString channel)
{
    channel = channel.trimmed();
    if (channel.isEmpty()) return QString();
    if (!channel.startsWith(QLatin1Char('#')) && !channel.startsWith(QLatin1Char('&')))
        channel.prepend(QLatin1Char('#'));
    return channel;
}

// Chat > Join group > IRC > account: the channel list of the server, with a
// filter and a field for entering a channel (and optional key) directly.
void MainWindow::joinIrcChannel(const QString &accountKey)
{
    const QString owner = accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Irc) : accountKey;
    AccountSession *s = session(owner);
    if (!s || !s->enabled || !s->cli || !s->cli->isRunning()) {
        QMessageBox::warning(this, tr("IRC"),
                             tr("IRC is not connected. Check the account in the Accounts menu."));
        return;
    }
    IrcJoinDialog dialog(*s->cli, this);
    if (dialog.exec() != QDialog::Accepted) return;
    const QString channel = dialog.joinedChannel();
    if (!channel.isEmpty()) openIrcChannel(owner, channel);
}

QString MainWindow::ircChannelKey(const QString &accountKey, const QString &channel) const
{
    const QString local = QStringLiteral("g:") + channel;
    for (const QString &key : m_convs.keys()) {
        if (Accounts::chatAccountKey(key) == accountKey &&
            Accounts::chatLocalKey(key).compare(local, Qt::CaseInsensitive) == 0)
            return key;
    }
    return Accounts::chatKey(accountKey, local);
}

void MainWindow::openIrcChannel(const QString &accountKey, const QString &channel)
{
    const QString owner = accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Irc) : accountKey;
    if (owner.isEmpty() || channel.isEmpty()) return;
    const QString key = ircChannelKey(owner, channel);
    m_leftGroups.remove(key);
    refreshGroups([this, key] {
        if (!m_convs.contains(key)) return;
        m_showArchived = false;
        switchConversation(key);
        refreshList();
        showConversation();
    }, session(owner));
}

void MainWindow::joinIrcChannelByName(const QString &accountKey, const QString &channel, const QString &key)
{
    const QString owner = accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Irc) : accountKey;
    AccountSession *s = session(owner);
    if (!s || !s->enabled || !s->cli || !s->cli->isRunning()) {
        QMessageBox::warning(this, tr("IRC"),
                             tr("IRC is not connected. Check the account in the Accounts menu."));
        return;
    }
    const QString normalized = normalizeIrcChannelInput(channel);
    if (normalized.isEmpty()) return;
    QJsonObject params;
    params[QStringLiteral("roomId")] = normalized;
    if (!key.trimmed().isEmpty()) params[QStringLiteral("key")] = key.trimmed();
    s->cli->call(QStringLiteral("joinRoom"), params,
                 [this, owner, normalized](const QJsonValue &res, const QString &err) {
        if (!err.isEmpty()) {
            QMessageBox::warning(this, tr("Join channel"),
                                 tr("Could not join the channel: %1").arg(err.toHtmlEscaped()));
            return;
        }
        const QString joined = res.toObject().value(QStringLiteral("roomId")).toString();
        openIrcChannel(owner, joined.isEmpty() ? normalized : joined);
    });
}

// Right click on an IRC channel → Leave channel. The chat keeps its history and is
// hidden until the channel is joined again.
void MainWindow::leaveIrcChannel(const QString &key)
{
    if (Backends::kindOfConversation(key) != Backends::Kind::Irc) return;
    const QString local = Accounts::chatLocalKey(key);
    if (!local.startsWith(QLatin1String("g:#")) && !local.startsWith(QLatin1String("g:&"))) return;
    SignalCli &client = cliForChat(key);
    if (!client.isRunning()) {
        QMessageBox::warning(this, tr("IRC"),
                             tr("IRC is not connected. Check the account in the Accounts menu."));
        return;
    }
    const QString title = m_convs.contains(key) ? m_convs.value(key).title : local.mid(2);
    if (QMessageBox::question(this, tr("Leave channel"), tr("Leave %1?").arg(title))
        != QMessageBox::Yes)
        return;
    leaveIrcChannelNow(key);
}

void MainWindow::leaveIrcChannelNow(const QString &key, const QString &reason)
{
    if (Backends::kindOfConversation(key) != Backends::Kind::Irc) return;
    const QString local = Accounts::chatLocalKey(key);
    if (!local.startsWith(QLatin1String("g:#")) && !local.startsWith(QLatin1String("g:&"))) return;
    SignalCli &client = cliForChat(key);
    if (!client.isRunning()) {
        QMessageBox::warning(this, tr("IRC"),
                             tr("IRC is not connected. Check the account in the Accounts menu."));
        return;
    }
    QJsonObject params;
    params[QStringLiteral("roomId")] = backendGroupId(key);
    if (!reason.trimmed().isEmpty()) params[QStringLiteral("reason")] = reason.trimmed();
    const QString accountKey = Accounts::chatAccountKey(key);
    client.call(QStringLiteral("leaveRoom"), params,
                [this, key, accountKey](const QJsonValue &, const QString &err) {
        if (!err.isEmpty()) {
            QMessageBox::warning(this, tr("Leave channel"),
                                 tr("Could not leave the channel: %1").arg(err.toHtmlEscaped()));
            return;
        }
        closeLeftGroup(key);
        refreshGroups({}, session(accountKey));
        refreshList();
        showConversation();
    });
}

// Chat → New conversation → XMPP → account: one-to-one chat with a bare JID.
void MainWindow::newXmppConversation(const QString &accountKey)
{
    AccountSession *s = session(accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Xmpp) : accountKey);
    if (!s || !s->enabled || !s->cli || !s->cli->isRunning()) {
        QMessageBox::warning(this, tr("XMPP"),
                             tr("XMPP is not connected. Check the account in the Accounts menu."));
        return;
    }
    bool ok = false;
    QString jid = QInputDialog::getText(this, tr("New XMPP conversation"),
                                        tr("XMPP address (bare JID):"), QLineEdit::Normal, QString(), &ok)
                      .trimmed().toLower();
    if (!ok || jid.isEmpty()) return;
    if (!jid.contains(QLatin1Char('@')) || jid.contains(QLatin1Char('/')) ||
        jid.contains(QLatin1Char(' ')) || jid.startsWith(QLatin1Char('@')) ||
        jid.endsWith(QLatin1Char('@'))) {
        QMessageBox::warning(this, tr("New XMPP conversation"),
                             tr("Enter a bare Jabber ID such as alice@example.org."));
        return;
    }
    const QString key = Accounts::chatKey(s->key, QStringLiteral("xmpp:") + jid);
    const Conversation existing = conv(key, jid);
    if (existing.archived) setArchived(key, false);
    m_showArchived = false;
    openConversation(key);
    refreshList();
}

// Chat → New group → XMPP → account: the backend discovers the MUC service
// and creates a new room there.
void MainWindow::newXmppGroup(const QString &accountKey)
{
    AccountSession *s = session(accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Xmpp) : accountKey);
    if (!s || !s->enabled || !s->cli || !s->cli->isRunning()) {
        QMessageBox::warning(this, tr("XMPP"),
                             tr("XMPP is not connected. Check the account in the Accounts menu."));
        return;
    }
    XmppGroupDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted) return;
    QJsonObject params;
    params[QStringLiteral("name")] = dialog.groupName();
    if (!dialog.topic().isEmpty()) params[QStringLiteral("topic")] = dialog.topic();
    const QString createdBy = s->key;
    s->cli->call(QStringLiteral("createRoom"), params, [this, createdBy](const QJsonValue &res, const QString &err) {
        if (!err.isEmpty()) {
            QMessageBox::warning(this, tr("New XMPP group"),
                                 tr("Could not create the group: %1").arg(err.toHtmlEscaped()));
            return;
        }
        const QString room = res.toObject().value(QStringLiteral("roomId")).toString();
        if (!room.isEmpty()) openXmppRoom(createdBy, room);
    });
}

// Chat → Join group → XMPP → account: pick a room from the server's MUC
// service or enter a room JID directly.
void MainWindow::joinXmppRoom(const QString &accountKey)
{
    const QString owner = accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Xmpp) : accountKey;
    AccountSession *s = session(owner);
    if (!s || !s->enabled || !s->cli || !s->cli->isRunning()) {
        QMessageBox::warning(this, tr("XMPP"),
                             tr("XMPP is not connected. Check the account in the Accounts menu."));
        return;
    }
    XmppJoinDialog dialog(*s->cli, this);
    if (dialog.exec() != QDialog::Accepted) return;
    const QString room = dialog.joinedRoomId();
    if (!room.isEmpty()) openXmppRoom(owner, room);
}

void MainWindow::openXmppRoom(const QString &accountKey, const QString &room)
{
    const QString owner = accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Xmpp) : accountKey;
    if (owner.isEmpty() || room.isEmpty()) return;
    const QString key = Accounts::chatKey(owner, QStringLiteral("g:") + room.toLower());
    m_leftGroups.remove(key);
    refreshGroups([this, key] {
        if (!m_convs.contains(key)) return;
        m_showArchived = false;
        switchConversation(key);
        refreshList();
        showConversation();
    }, session(owner));
}

// Right click on an XMPP room → Leave room. The chat keeps its history and is
// hidden until the room is joined again.
void MainWindow::leaveXmppRoom(const QString &key)
{
    if (Backends::kindOfConversation(key) != Backends::Kind::Xmpp || !Accounts::chatLocalKey(key).startsWith(QLatin1String("g:")))
        return;
    SignalCli &client = cliForChat(key);
    if (!client.isRunning()) {
        QMessageBox::warning(this, tr("XMPP"),
                             tr("XMPP is not connected. Check the account in the Accounts menu."));
        return;
    }
    const QString title = m_convs.contains(key) ? m_convs.value(key).title : Accounts::chatLocalKey(key).mid(2);
    if (QMessageBox::question(this, tr("Leave room"), tr("Leave %1?").arg(title)) != QMessageBox::Yes)
        return;
    leaveXmppRoomNow(key);
}

void MainWindow::leaveXmppRoomNow(const QString &key)
{
    if (Backends::kindOfConversation(key) != Backends::Kind::Xmpp || !Accounts::chatLocalKey(key).startsWith(QLatin1String("g:")))
        return;
    SignalCli &client = cliForChat(key);
    if (!client.isRunning()) {
        QMessageBox::warning(this, tr("XMPP"),
                             tr("XMPP is not connected. Check the account in the Accounts menu."));
        return;
    }
    const QString accountKey = Accounts::chatAccountKey(key);
    client.call(QStringLiteral("leaveRoom"), {{QStringLiteral("roomId"), backendGroupId(key)}},
                [this, key, accountKey](const QJsonValue &, const QString &err) {
        if (!err.isEmpty()) {
            QMessageBox::warning(this, tr("Leave room"),
                                 tr("Could not leave the room: %1").arg(err.toHtmlEscaped()));
            return;
        }
        closeLeftGroup(key);
        refreshGroups({}, session(accountKey));
        refreshList();
        showConversation();
    });
}

// Chat → New conversation → Telegram → account: a username, phone number or t.me link.
void MainWindow::newTelegramConversation(const QString &accountKey)
{
    AccountSession *s = session(accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Telegram) : accountKey);
    if (!s || !s->enabled || !s->cli || !s->cli->isRunning()) {
        QMessageBox::warning(this, tr("Telegram"),
                             tr("Telegram is not connected. Check the account in the Accounts menu."));
        return;
    }
    bool ok = false;
    const QString input = QInputDialog::getText(this, tr("New Telegram conversation"),
                                                tr("Telegram username (@name), phone number or t.me link:"),
                                                QLineEdit::Normal, QString(), &ok)
                              .trimmed();
    if (!ok || input.isEmpty()) return;
    const QString owner = s->key;
    s->cli->call(QStringLiteral("resolvePeer"), {{QStringLiteral("recipient"), input}},
                 [this, owner, input](const QJsonValue &res, const QString &err) {
        if (!err.isEmpty()) {
            QMessageBox::warning(this, tr("New Telegram conversation"),
                                 tr("Could not open the chat: %1").arg(err.toHtmlEscaped()));
            return;
        }
        const QJsonObject object = res.toObject();
        const QString room = object.value(QStringLiteral("roomId")).toString();
        if (!room.isEmpty()) {
            openTelegramRoom(owner, room);
            return;
        }
        const QString uuid = object.value(QStringLiteral("uuid")).toString();
        if (uuid.isEmpty()) {
            QMessageBox::warning(this, tr("New Telegram conversation"),
                                 tr("Telegram did not return a chat for %1.").arg(input.toHtmlEscaped()));
            return;
        }
        const QString key = Accounts::chatKey(owner, uuid);
        QString name = object.value(QStringLiteral("name")).toString().trimmed();
        if (name.isEmpty()) name = input;
        const Conversation existing = conv(key, name);
        if (existing.archived) setArchived(key, false);
        m_showArchived = false;
        openConversation(key);
        refreshList();
    });
}

// Chat → New group → Telegram → account: a name, optional topic and optional initial members.
void MainWindow::newTelegramGroup(const QString &accountKey)
{
    AccountSession *s = session(accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Telegram) : accountKey);
    if (!s || !s->enabled || !s->cli || !s->cli->isRunning()) {
        QMessageBox::warning(this, tr("Telegram"),
                             tr("Telegram is not connected. Check the account in the Accounts menu."));
        return;
    }
    XmppGroupDialog dialog(this, true);
    if (dialog.exec() != QDialog::Accepted) return;
    QJsonObject params;
    params[QStringLiteral("name")] = dialog.groupName();
    if (!dialog.topic().isEmpty()) params[QStringLiteral("topic")] = dialog.topic();
    if (!dialog.members().isEmpty()) params[QStringLiteral("members")] = dialog.members();
    const QString createdBy = s->key;
    s->cli->call(QStringLiteral("createRoom"), params, [this, createdBy](const QJsonValue &res, const QString &err) {
        if (!err.isEmpty()) {
            QMessageBox::warning(this, tr("New Telegram group"),
                                 tr("Could not create the group: %1").arg(err.toHtmlEscaped()));
            return;
        }
        const QString room = res.toObject().value(QStringLiteral("roomId")).toString();
        if (!room.isEmpty()) openTelegramRoom(createdBy, room);
    });
}

// Chat → Join group → Telegram → account: an invite link, t.me link or @username.
void MainWindow::joinTelegramRoom(const QString &accountKey)
{
    AccountSession *s = session(accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Telegram) : accountKey);
    if (!s || !s->enabled || !s->cli || !s->cli->isRunning()) {
        QMessageBox::warning(this, tr("Telegram"),
                             tr("Telegram is not connected. Check the account in the Accounts menu."));
        return;
    }
    bool ok = false;
    const QString input = QInputDialog::getText(this, tr("Join Telegram group"),
                                                tr("Invite link (t.me/+…), t.me link or @username:"),
                                                QLineEdit::Normal, QString(), &ok)
                              .trimmed();
    if (!ok || input.isEmpty()) return;
    const QString owner = s->key;
    s->cli->call(QStringLiteral("joinRoom"), {{QStringLiteral("link"), input}},
                 [this, owner, input](const QJsonValue &res, const QString &err) {
        if (!err.isEmpty()) {
            QMessageBox::warning(this, tr("Join Telegram group"),
                                 tr("Could not join the group: %1").arg(err.toHtmlEscaped()));
            return;
        }
        const QJsonObject object = res.toObject();
        const QString room = object.value(QStringLiteral("roomId")).toString();
        if (!room.isEmpty()) {
            openTelegramRoom(owner, room);
            return;
        }
        const QString uuid = object.value(QStringLiteral("uuid")).toString();
        if (uuid.isEmpty()) {
            QMessageBox::warning(this, tr("Join Telegram group"),
                                 tr("Telegram did not return a group for %1.").arg(input.toHtmlEscaped()));
            return;
        }
        const QString key = Accounts::chatKey(owner, uuid);
        QString name = object.value(QStringLiteral("name")).toString().trimmed();
        if (name.isEmpty()) name = input;
        const Conversation existing = conv(key, name);
        if (existing.archived) setArchived(key, false);
        m_showArchived = false;
        openConversation(key);
        refreshList();
    });
}

void MainWindow::openTelegramRoom(const QString &accountKey, const QString &room)
{
    const QString owner = accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Telegram) : accountKey;
    QString id = room.trimmed();
    if (id.startsWith(QLatin1String("g:"))) id = id.mid(2);
    if (owner.isEmpty() || id.isEmpty()) return;
    const QString key = Accounts::chatKey(owner, QStringLiteral("g:") + id);
    m_leftGroups.remove(key);
    refreshGroups([this, key] {
        if (!m_convs.contains(key)) return;
        m_showArchived = false;
        switchConversation(key);
        refreshList();
        showConversation();
    }, session(owner));
}

// Right click on a Telegram group → Leave group. The chat keeps its history and is
// hidden until the group is joined again.
void MainWindow::leaveTelegramRoom(const QString &key)
{
    if (Backends::kindOfConversation(key) != Backends::Kind::Telegram ||
        !Accounts::chatLocalKey(key).startsWith(QLatin1String("g:")))
        return;
    SignalCli &client = cliForChat(key);
    if (!client.isRunning()) {
        QMessageBox::warning(this, tr("Telegram"),
                             tr("Telegram is not connected. Check the account in the Accounts menu."));
        return;
    }
    const QString title = m_convs.contains(key) ? m_convs.value(key).title : Accounts::chatLocalKey(key).mid(2);
    if (QMessageBox::question(this, tr("Leave group"), tr("Leave %1?").arg(title)) != QMessageBox::Yes)
        return;
    const QString accountKey = Accounts::chatAccountKey(key);
    client.call(QStringLiteral("leaveRoom"), {{QStringLiteral("roomId"), backendGroupId(key)}},
                [this, key, accountKey](const QJsonValue &, const QString &err) {
        if (!err.isEmpty()) {
            QMessageBox::warning(this, tr("Leave group"),
                                 tr("Could not leave the group: %1").arg(err.toHtmlEscaped()));
            return;
        }
        closeLeftGroup(key);
        refreshGroups({}, session(accountKey));
        refreshList();
        showConversation();
    });
}

// Right click on an IRC channel → Group settings …: IRC channels only have a topic.
void MainWindow::setIrcTopic(const QString &key, const QString &topic)
{
    if (Backends::kindOfConversation(key) != Backends::Kind::Irc) return;
    const QString local = Accounts::chatLocalKey(key);
    if (!local.startsWith(QLatin1String("g:#")) && !local.startsWith(QLatin1String("g:&"))) return;
    SignalCli &client = cliForChat(key);
    if (!client.isRunning()) {
        QMessageBox::warning(this, tr("IRC"),
                             tr("IRC is not connected. Check the account in the Accounts menu."));
        return;
    }
    const QString accountKey = Accounts::chatAccountKey(key);
    client.call(QStringLiteral("updateRoom"),
                {{QStringLiteral("roomId"), backendGroupId(key)}, {QStringLiteral("topic"), topic}},
                [this, key, accountKey, topic](const QJsonValue &, const QString &err) {
        if (!err.isEmpty()) {
            QMessageBox::warning(this, tr("Channel topic"),
                                 tr("Could not change the topic: %1").arg(err.toHtmlEscaped()));
            return;
        }
        if (m_groupInfos.contains(key)) m_groupInfos[key].description = topic;
        refreshGroups({}, session(accountKey));
    });
}

void MainWindow::openIrcChannelSettings(const QString &key)
{
    if (Backends::kindOfConversation(key) != Backends::Kind::Irc) return;
    const QString local = Accounts::chatLocalKey(key);
    if (!local.startsWith(QLatin1String("g:#")) && !local.startsWith(QLatin1String("g:&"))) return;
    if (!cliForChat(key).isRunning()) {
        QMessageBox::warning(this, tr("IRC"),
                             tr("IRC is not connected. Check the account in the Accounts menu."));
        return;
    }
    const QString channel = local.mid(2);
    bool ok = false;
    const QString topic = QInputDialog::getText(this, tr("Channel topic"),
                                                tr("Topic of %1:").arg(channel), QLineEdit::Normal,
                                                m_groupInfos.value(key).description, &ok);
    if (!ok) return;
    setIrcTopic(key, topic);
}

void MainWindow::openIrcConversationKey(const QString &key, const QString &title, bool group)
{
    const Conversation existing = conv(key, title, group);
    if (existing.archived) setArchived(key, false);
    m_showArchived = false;
    switchConversation(key);
    refreshList();
    showConversation();
}

void MainWindow::sendIrcConversationMessage(const QString &key, const QString &title, bool group, const QString &text)
{
    openIrcConversationKey(key, title, group);
    if (text.trimmed().isEmpty()) return;
    m_ircLiteralSend = true;
    m_input->setText(text);
    sendMessage();
    m_ircLiteralSend = false;
}

bool MainWindow::handleIrcCommand(const QString &text)
{
    if (Backends::kindOfConversation(m_current) != Backends::Kind::Irc) return false;
    const QString raw = text.trimmed();
    if (!raw.startsWith(QLatin1Char('/'))) return false;
    QString rest = raw.mid(1);
    const QString command = takeIrcToken(rest).toLower();
    if (command.isEmpty()) return true;
    const QString accountKey = Accounts::chatAccountKey(m_current);
    const QString currentKey = m_current;
    auto currentChannel = [&]() -> QString {
        const QString local = Accounts::chatLocalKey(currentKey);
        if (local.startsWith(QLatin1String("g:#")) || local.startsWith(QLatin1String("g:&")))
            return local.mid(2);
        return QString();
    };
    auto fail = [this](const QString &message) {
        showIrcText(this, tr("IRC"), message, true);
    };
    auto sendRaw = [this, currentKey](const QString &line) {
        SignalCli &client = cliForChat(currentKey);
        if (!client.isRunning()) {
            showIrcText(this, tr("IRC"),
                        tr("IRC is not connected. Check the account in the Accounts menu."), true);
            return;
        }
        client.call(QStringLiteral("command"), {{QStringLiteral("line"), line}},
                    [this](const QJsonValue &, const QString &err) {
            if (!err.isEmpty())
                showIrcText(this, tr("IRC"),
                            tr("Could not send the IRC command: %1").arg(err), true);
        });
    };

    if (command == QLatin1String("join") || command == QLatin1String("j")) {
        if (rest.trimmed().isEmpty()) {
            joinIrcChannel(accountKey);
            return true;
        }
        const QString channelList = takeIrcToken(rest);
        const QString key = takeIrcToken(rest);
        const QStringList channels = channelList.split(QLatin1Char(','), Qt::SkipEmptyParts);
        if (channels.isEmpty()) {
            fail(tr("Usage: /join #channel [key]"));
            return true;
        }
        for (QString channel : channels) {
            channel = channel.trimmed();
            if (!channel.isEmpty()) joinIrcChannelByName(accountKey, channel, key);
        }
        return true;
    }
    if (command == QLatin1String("part") || command == QLatin1String("leave")) {
        QString channel = takeIrcToken(rest);
        QString reason = rest.trimmed();
        if (channel.startsWith(QLatin1Char('#')) || channel.startsWith(QLatin1Char('&'))) {
            // The first token was the channel; the rest is the part message.
        } else {
            if (!channel.isEmpty())
                reason = (channel + (reason.isEmpty() ? QString() : QStringLiteral(" ") + reason)).trimmed();
            channel = currentChannel();
        }
        if (channel.isEmpty()) {
            fail(tr("Not in a channel. Usage: /part [#channel] [reason]"));
            return true;
        }
        const QString key = ircChannelKey(accountKey, channel);
        leaveIrcChannelNow(key, reason);
        return true;
    }
    if (command == QLatin1String("topic") || command == QLatin1String("t")) {
        if (currentChannel().isEmpty()) {
            fail(tr("Not in a channel."));
            return true;
        }
        if (rest.trimmed().isEmpty())
            openIrcChannelSettings(currentKey);
        else
            setIrcTopic(currentKey, rest.trimmed());
        return true;
    }
    if (command == QLatin1String("nick") || command == QLatin1String("n")) {
        const QString nick = takeIrcToken(rest);
        if (nick.isEmpty() || !rest.trimmed().isEmpty()) {
            fail(tr("Usage: /nick nickname"));
            return true;
        }
        SignalCli &client = cliForChat(currentKey);
        if (!client.isRunning()) {
            fail(tr("IRC is not connected. Check the account in the Accounts menu."));
            return true;
        }
        client.call(QStringLiteral("nick"), {{QStringLiteral("nick"), nick}},
                    [this](const QJsonValue &, const QString &err) {
            if (!err.isEmpty())
                showIrcText(this, tr("IRC"), tr("Could not change the nickname: %1").arg(err), true);
        });
        return true;
    }
    if (command == QLatin1String("msg") || command == QLatin1String("query")) {
        const QString target = takeIrcToken(rest);
        const QString body = rest.trimmed();
        if (target.isEmpty()) {
            fail(tr("Usage: /msg target message"));
            return true;
        }
        if (target.startsWith(QLatin1Char('#')) || target.startsWith(QLatin1Char('&'))) {
            if (command == QLatin1String("query")) {
                fail(tr("Usage: /query nickname [message]"));
                return true;
            }
            const QString channel = normalizeIrcChannelInput(target);
            const QString key = ircChannelKey(accountKey, channel);
            const QString title = m_convs.contains(key) ? m_convs.value(key).title : channel;
            sendIrcConversationMessage(key, title, true, body);
        } else {
            if (target.contains(QLatin1Char(',')) || target.contains(QLatin1Char(':'))) {
                fail(tr("That is not a valid nickname."));
                return true;
            }
            const QString key = Accounts::chatKey(accountKey, QStringLiteral("irc:") + target.toLower());
            sendIrcConversationMessage(key, target, false, body);
        }
        return true;
    }
    if (command == QLatin1String("me")) {
        fail(tr("Usage: /me action"));
        return true;
    }
    if (command == QLatin1String("list") || command == QLatin1String("channels")) {
        joinIrcChannel(accountKey);
        return true;
    }
    if (command == QLatin1String("names")) {
        QString channel = takeIrcToken(rest);
        if (channel.isEmpty()) channel = currentChannel();
        if (channel.isEmpty()) {
            fail(tr("Usage: /names [#channel]"));
            return true;
        }
        const QString normalized = normalizeIrcChannelInput(channel);
        SignalCli &client = cliForChat(currentKey);
        if (!client.isRunning()) {
            fail(tr("IRC is not connected. Check the account in the Accounts menu."));
            return true;
        }
        client.call(QStringLiteral("names"), {{QStringLiteral("channel"), normalized}},
                    [this, normalized](const QJsonValue &res, const QString &err) {
            if (!err.isEmpty()) {
                showIrcText(this, tr("Names"), tr("Could not list the names: %1").arg(err), true);
                return;
            }
            QStringList names;
            for (const QJsonValue &value : res.toObject().value(QStringLiteral("names")).toArray())
                names << value.toString();
            QString shown = res.toObject().value(QStringLiteral("channel")).toString();
            if (shown.isEmpty()) shown = normalized;
            showIrcText(this, tr("Names in %1").arg(shown),
                        names.isEmpty() ? tr("No one is in this channel.") : names.join(QStringLiteral(", ")), false);
        });
        return true;
    }
    if (command == QLatin1String("whois")) {
        const QString nick = takeIrcToken(rest);
        if (nick.isEmpty()) {
            fail(tr("Usage: /whois nickname"));
            return true;
        }
        SignalCli &client = cliForChat(currentKey);
        if (!client.isRunning()) {
            fail(tr("IRC is not connected. Check the account in the Accounts menu."));
            return true;
        }
        client.call(QStringLiteral("whois"), {{QStringLiteral("nick"), nick}},
                    [this, nick](const QJsonValue &res, const QString &err) {
            if (!err.isEmpty()) {
                showIrcText(this, tr("WHOIS %1").arg(nick),
                            tr("Could not query %1: %2").arg(nick, err), true);
                return;
            }
            QStringList lines;
            for (const QJsonValue &value : res.toObject().value(QStringLiteral("lines")).toArray())
                lines << value.toString();
            if (lines.isEmpty()) lines << tr("No information available.");
            QString shown = res.toObject().value(QStringLiteral("nick")).toString();
            if (shown.isEmpty()) shown = nick;
            showIrcText(this, tr("WHOIS %1").arg(shown), lines.join(QLatin1Char('\n')), false);
        });
        return true;
    }
    if (command == QLatin1String("invite")) {
        QString first = takeIrcToken(rest);
        QString second = takeIrcToken(rest);
        QString nick = first;
        QString channel = second;
        if (nick.startsWith(QLatin1Char('#')) || nick.startsWith(QLatin1Char('&'))) {
            channel = first;
            nick = second;
        }
        if (channel.isEmpty()) channel = currentChannel();
        if (nick.isEmpty() || channel.isEmpty()) {
            fail(tr("Usage: /invite nickname [#channel]"));
            return true;
        }
        sendRaw(QStringLiteral("INVITE %1 %2").arg(nick, normalizeIrcChannelInput(channel)));
        return true;
    }
    if (command == QLatin1String("kick")) {
        const QString first = takeIrcToken(rest);
        QString channel;
        QString nick;
        if (first.startsWith(QLatin1Char('#')) || first.startsWith(QLatin1Char('&'))) {
            channel = first;
            nick = takeIrcToken(rest);
        } else {
            channel = currentChannel();
            nick = first;
        }
        const QString reason = rest.trimmed();
        if (nick.isEmpty() || channel.isEmpty()) {
            fail(tr("Usage: /kick [#channel] nickname [reason]"));
            return true;
        }
        QString line = QStringLiteral("KICK %1 %2").arg(normalizeIrcChannelInput(channel), nick);
        if (!reason.isEmpty()) line += QStringLiteral(" :") + reason;
        sendRaw(line);
        return true;
    }
    if (command == QLatin1String("op") || command == QLatin1String("deop") ||
        command == QLatin1String("voice") || command == QLatin1String("devoice")) {
        const QString nick = takeIrcToken(rest);
        const QString channel = currentChannel();
        if (nick.isEmpty() || channel.isEmpty()) {
            fail(tr("Usage: /%1 nickname").arg(command));
            return true;
        }
        const QString mode = command == QLatin1String("op") ? QStringLiteral("+o")
                           : command == QLatin1String("deop") ? QStringLiteral("-o")
                           : command == QLatin1String("voice") ? QStringLiteral("+v")
                                                                 : QStringLiteral("-v");
        sendRaw(QStringLiteral("MODE %1 %2 %3").arg(channel, mode, nick));
        return true;
    }
    if (command == QLatin1String("mode")) {
        if (rest.trimmed().isEmpty()) {
            fail(tr("Usage: /mode target modes…"));
            return true;
        }
        sendRaw(QStringLiteral("MODE ") + rest.trimmed());
        return true;
    }
    if (command == QLatin1String("away")) {
        sendRaw(rest.trimmed().isEmpty() ? QStringLiteral("AWAY")
                                         : QStringLiteral("AWAY :") + rest.trimmed());
        return true;
    }
    if (command == QLatin1String("notice")) {
        const QString target = takeIrcToken(rest);
        const QString body = rest.trimmed();
        if (target.isEmpty() || body.isEmpty()) {
            fail(tr("Usage: /notice target message"));
            return true;
        }
        sendRaw(QStringLiteral("NOTICE %1 :%2").arg(target, body));
        return true;
    }
    if (command == QLatin1String("quit")) {
        const QString reason = rest.trimmed();
        sendRaw(reason.isEmpty() ? QStringLiteral("QUIT") : QStringLiteral("QUIT :") + reason);
        return true;
    }
    if (command == QLatin1String("raw")) {
        QString line = rest.trimmed();
        if (line.startsWith(QLatin1Char('/'))) line = line.mid(1).trimmed();
        if (line.isEmpty()) {
            fail(tr("Usage: /raw IRC command"));
            return true;
        }
        sendRaw(line);
        return true;
    }
    if (command == QLatin1String("help")) {
        showIrcText(this, tr("IRC commands"),
                    tr("/join [#channel [key]]          join a channel\n"
                       "/part [#channel] [reason]       leave a channel\n"
                       "/topic [text]                   show or change the topic\n"
                       "/me action                      send an action\n"
                       "/msg target text                send a message\n"
                       "/query nickname [text]          open a private chat\n"
                       "/nick nickname                  change your nickname\n"
                       "/list                           show the channel list\n"
                       "/names [#channel]               list the users in a channel\n"
                       "/whois nickname                 show information about a user\n"
                       "/invite nickname [#channel]     invite a user\n"
                       "/kick [#channel] nickname [reason]\n"
                       "/mode target modes…             change modes\n"
                       "/op, /deop, /voice, /devoice nickname\n"
                       "/away [message]                 set or clear the away status\n"
                       "/notice target text             send a notice\n"
                       "/raw line                       send a raw IRC command\n"
                       "/quit [reason]                  disconnect"),
                    false);
        return true;
    }

    // Unknown slash commands are sent as raw IRC commands, like other IRC clients do.
    sendRaw(rest.trimmed().isEmpty() ? command : command + QStringLiteral(" ") + rest.trimmed());
    return true;
}

// Right click on a Matrix group → Invite …: check people from the contacts or
// type user ids and user names, then the backend invites them.
void MainWindow::inviteToGroup(const QString &key)
{
    if (!Accounts::chatLocalKey(key).startsWith(QLatin1String("g:!"))) return;
    if (!cliForChat(key).isRunning()) {
        QMessageBox::warning(this, tr("Matrix"),
                             tr("Matrix is not connected. Check the account in the Accounts menu."));
        return;
    }
    const QStringList members = m_groupMembers.value(key);
    const QString inviteAccount = Accounts::chatAccountKey(key);
    QList<InviteMembersDialog::Contact> contacts;
    for (const GroupDialog::Contact &contact : groupContacts(inviteAccount)) {
        if (Accounts::backendOfConversation(contact.id) != QLatin1String("matrix")) continue;
        if (members.contains(Accounts::chatKey(inviteAccount, contact.id))) continue;
        contacts.append({contact.id, contact.name});
    }

    InviteMembersDialog dialog(m_convs.value(key).title, contacts, this);
    if (dialog.exec() != QDialog::Accepted) return;
    const QStringList ids = dialog.invitees();
    if (ids.isEmpty()) return;

    cliForChat(key).call(QStringLiteral("invite"),
                     {{QStringLiteral("roomId"), backendGroupId(key)},
                      {QStringLiteral("userIds"), QJsonArray::fromStringList(ids)}},
                     [this, inviteAccount](const QJsonValue &res, const QString &err) {
        if (!err.isEmpty()) {
            QMessageBox::warning(this, tr("Invite"), tr("Could not invite: %1").arg(err.toHtmlEscaped()));
            return;
        }
        QStringList invited;
        for (const QJsonValue &who : res.toObject().value(QStringLiteral("invited")).toArray())
            invited << who.toString();
        QMessageBox::information(this, tr("Invite"),
                                 tr("Invited: %1").arg(invited.join(QStringLiteral(", ")).toHtmlEscaped()));
        refreshGroups({}, session(inviteAccount));
    });
}

// A new or joined Matrix room becomes a chat as soon as the backend lists it.
void MainWindow::openMatrixGroup(const QString &roomId, const QString &accountKey)
{
    if (roomId.isEmpty()) return;
    const QString account = accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Matrix) : accountKey;
    refreshGroups([this, roomId, account] {
        const QString key = Accounts::chatKey(account, QStringLiteral("g:") + roomId);
        if (!m_convs.contains(key)) return;
        m_showArchived = false;
        switchConversation(key);
        refreshList();
        showConversation();
    }, session(account));
}

// Accounts → Matrix → Verify this device …: pick the other device, then compare
// the seven emojis with it. The answers come back as verification updates.
void MainWindow::verifyMatrixDevice()
{
    if (!cliFor(Backends::Kind::Matrix).isRunning()) {
        QMessageBox::warning(this, tr("Matrix"),
                             tr("Matrix is not connected. Check the account in the Accounts menu."));
        return;
    }
    cliFor(Backends::Kind::Matrix).call(QStringLiteral("listDevices"), {}, [this](const QJsonValue &res, const QString &err) {
        if (!err.isEmpty()) {
            QMessageBox::warning(this, tr("Verify this device"),
                                 tr("Could not read the devices: %1").arg(err.toHtmlEscaped()));
            return;
        }
        QStringList labels;
        QStringList ids;
        for (const QJsonValue &value : res.toObject().value(QStringLiteral("devices")).toArray()) {
            const QJsonObject device = value.toObject();
            const QString id = device.value(QStringLiteral("deviceId")).toString();
            if (id.isEmpty()) continue;
            QString name = device.value(QStringLiteral("displayName")).toString();
            if (name.trimmed().isEmpty()) name = id;
            if (device.value(QStringLiteral("verified")).toBool()) name += tr(" — verified");
            labels << name;
            ids << id;
        }
        if (ids.isEmpty()) {
            QMessageBox::information(this, tr("Verify this device"),
                                     tr("There is no other device for this account. Sign in with a "
                                        "second device first, then verify from here."));
            return;
        }
        bool ok = false;
        const QString chosen = QInputDialog::getItem(this, tr("Verify this device"),
                                                    tr("Verify this device with:"), labels, 0, false, &ok);
        if (!ok || chosen.isEmpty()) return;
        const int row = labels.indexOf(chosen);
        if (row < 0) return;
        cliFor(Backends::Kind::Matrix).call(QStringLiteral("verifyDevice"), {{QStringLiteral("deviceId"), ids[row]}},
                         [this](const QJsonValue &, const QString &error) {
            if (!error.isEmpty())
                QMessageBox::warning(this, tr("Verify this device"),
                                     tr("Could not start the verification: %1").arg(error.toHtmlEscaped()));
        });
    });
}

void MainWindow::onBackendVerification(const QJsonObject &update)
{
    const QString state = update.value(QStringLiteral("state")).toString();
    const QString flowId = update.value(QStringLiteral("flowId")).toString();
    if (state == QLatin1String("compare")) {
        QList<QPair<QString, QString>> emojis;
        for (const QJsonValue &value : update.value(QStringLiteral("emoji")).toArray()) {
            const QJsonObject emoji = value.toObject();
            emojis.append({emoji.value(QStringLiteral("symbol")).toString(),
                           emoji.value(QStringLiteral("description")).toString()});
        }
        auto *dialog = new MatrixVerifyDialog(update.value(QStringLiteral("device")).toString(), emojis, this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(dialog, &QDialog::finished, this, [this, flowId, dialog](int result) {
            const bool match = result == QDialog::Accepted;
            // A closed window is not a mismatch; it only gives the flow up.
            const QString method = match || dialog->mismatched() ? QStringLiteral("confirmVerification")
                                                                : QStringLiteral("cancelVerification");
            cliFor(Backends::Kind::Matrix).call(method,
                             {{QStringLiteral("flowId"), flowId}, {QStringLiteral("match"), match}},
                             [](const QJsonValue &, const QString &) {});
        });
        dialog->show();
        return;
    }
    if (state == QLatin1String("done")) {
        QMessageBox::information(this, tr("Verify this device"), tr("This device is verified."));
        return;
    }
    if (state == QLatin1String("cancelled") || state == QLatin1String("failed")) {
        const QString reason = update.value(QStringLiteral("message")).toString();
        QMessageBox::warning(this, tr("Verify this device"),
                             reason.isEmpty() ? tr("The verification did not finish.") : reason.toHtmlEscaped());
    }
}

void MainWindow::closeLeftGroup(const QString &key)
{
    m_leftGroups.insert(key);
    if (m_current == key) {
        m_current.clear();
        m_input->clear();
        m_replyQuote = Quote();
        m_pendingFiles.clear();
        m_pendingGifAnalyticsUrl.clear();
        updateReplyBar();
        updateAttachBar();
        updateRecordingUi();
        updateTypingIndicator();
        updateSafetyBar();
        updateMatrixInviteBar();
    }
}

void MainWindow::openGroupSettings(const QString &key)
{
    const auto it = m_convs.constFind(key);
    if (it == m_convs.constEnd()) return;
    // Signal: groups only. Matrix: every chat, because a direct chat is a room.
    if (!it->isGroup && Backends::kindOfConversation(key) != Backends::Kind::Matrix) return;
    if (Backends::kindOfConversation(key) == Backends::Kind::Matrix) {
        openMatrixGroupSettings(key);
        return;
    }
    if (Backends::kindOfConversation(key) == Backends::Kind::Irc) {
        openIrcChannelSettings(key);
        return;
    }
    if (Backends::kindOfConversation(key) == Backends::Kind::Xmpp ||
        Backends::kindOfConversation(key) == Backends::Kind::Telegram)
        return;
    if (!cliForChat(key).isRunning()) return;
    const QString groupAccount = Accounts::chatAccountKey(key);
    auto *dialog = new GroupDialog(cliForChat(key), accountIdOfKey(groupAccount), backendGroupId(key),
                                   groupContacts(groupAccount),
                                   [this, groupAccount](const QString &id) {
                                       return memberName(Accounts::chatKey(groupAccount, id));
                                   }, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &GroupDialog::groupChanged, this, [this, groupAccount] { refreshGroups({}, session(groupAccount)); });
    connect(dialog, &GroupDialog::groupLeft, this, [this, key, groupAccount] {
        closeLeftGroup(key);
        refreshGroups({}, session(groupAccount));
        refreshList();
        showConversation();
    });
    dialog->show();
}

// Right click on a Matrix chat → Group settings …: name, topic, members and
// leaving the room. A direct chat is a room on Matrix as well, so it opens the
// same dialog. The homeserver decides what we may change; the dialog asks the
// backend for that before it enables a field.
void MainWindow::openMatrixGroupSettings(const QString &key)
{
    if (Backends::kindOfConversation(key) != Backends::Kind::Matrix) return;
    const QString localMatrixKey = Accounts::chatLocalKey(key);
    const bool isGroup = localMatrixKey.startsWith(QLatin1String("g:!"));
    if (!cliForChat(key).isRunning()) {
        QMessageBox::warning(this, tr("Matrix"),
                             tr("Matrix is not connected. Check the account in the Accounts menu."));
        return;
    }
    QList<MatrixGroupSettingsDialog::Contact> contacts;
    const QStringList members = m_groupMembers.value(key);
    const QString matrixAccountKey = Accounts::chatAccountKey(key);
    for (const GroupDialog::Contact &contact : groupContacts(matrixAccountKey)) {
        if (Accounts::backendOfConversation(contact.id) != QLatin1String("matrix")) continue;
        if (members.contains(Accounts::chatKey(matrixAccountKey, contact.id))) continue;
        contacts.append({contact.id, contact.name});
    }
    auto *dialog = new MatrixGroupSettingsDialog(cliForChat(key), Accounts::chatLocalKey(key), isGroup, contacts, this);
    connect(dialog, &MatrixGroupSettingsDialog::roomChanged, this,
            [this] { refreshGroups({}, session(primaryAccountKey(Backends::Kind::Matrix))); });
    connect(dialog, &MatrixGroupSettingsDialog::roomLeft, this, [this] {
        // The room is gone from the group list; the chat keeps its history, like a
        // Signal group that was left.
        refreshGroups({}, session(primaryAccountKey(Backends::Kind::Matrix)));
    });
    dialog->show();
}

// ----------------------------------------------- Member menu (avatar in a group chat)

// A contact has to exist as a chat before it can get a nickname, be blocked or be verified.
void MainWindow::ensureContactConversation(const QString &key)
{
    if (m_convs.contains(key)) return;
    const QString name = displayName(key);
    conv(key, name == key ? QString() : name, false);
    refreshList();
}

void MainWindow::editNickname(const QString &key)
{
    ensureContactConversation(key);
    const QString current = m_convs.value(key).localNickname;
    bool ok = false;
    const QString nickname = QInputDialog::getText(this, tr("Contact nickname"), tr("Nickname:"),
                                                   QLineEdit::Normal, current, &ok);
    if (ok) setNickname(key, nickname.trimmed());
}

void MainWindow::updateGroupMember(const QString &groupKey, const QString &param, const QString &id,
                                   const QString &failure)
{
    if (!cliForChat(groupKey).isRunning() || !backendLocalId(groupKey).startsWith(QLatin1String("g:")) || id.isEmpty()) return;
    QJsonObject params = GroupInfo::memberParams(param, {backendLocalId(id)});
    params[QStringLiteral("groupId")] = backendGroupId(groupKey);
    cliForChat(groupKey).call(QStringLiteral("updateGroup"), params, [this, failure](const QJsonValue &, const QString &err) {
        if (!err.isEmpty()) {
            QMessageBox::warning(this, tr("Group"), failure.arg(err));
            return;
        }
        refreshGroups();
    });
}

// "Add to another group …": pick one of the groups we may add people to and the person is not in yet.
void MainWindow::addMemberToOtherGroup(const QString &groupKey, const QString &key, const QString &id)
{
    QStringList titles;
    QStringList keys;
    for (auto it = m_groupInfos.cbegin(); it != m_groupInfos.cend(); ++it) {
        const GroupInfo::Info &info = it.value();
        if (Accounts::chatAccountKey(it.key()) != Accounts::chatAccountKey(groupKey)) continue;
        if (it.key() == groupKey || !info.isMember || info.isTerminated ||
            !info.canAddMembers(accountIdOfKey(Accounts::chatAccountKey(groupKey)))) continue;
        const QString localKey = backendLocalId(key);
        const QString localId = backendLocalId(id);
        if (info.member(localKey) || info.member(localId)) continue;
        bool pending = false;
        for (const GroupInfo::Member &p : info.pending)
            if (p.is(localKey) || p.is(localId)) pending = true;
        if (pending) continue;
        const auto convIt = m_convs.constFind(it.key());
        titles.append(convIt != m_convs.constEnd() ? convIt->title : info.name);
        keys.append(it.key());
    }
    if (keys.isEmpty()) return;
    // sort by title, keep keys in step
    QList<int> order(keys.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&titles](int a, int b) { return titles[a].localeAwareCompare(titles[b]) < 0; });
    QStringList sortedTitles, sortedKeys;
    for (int index : order) {
        sortedTitles.append(titles[index]);
        sortedKeys.append(keys[index]);
    }
    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, tr("Add to another group"),
                                                 tr("Add %1 to:").arg(displayName(key)), sortedTitles, 0, false, &ok);
    if (!ok || chosen.isEmpty()) return;
    const int row = sortedTitles.indexOf(chosen);
    if (row < 0) return;
    updateGroupMember(sortedKeys[row], QStringLiteral("member"), id, tr("Could not add the member: %1"));
}

// The address shown in the profile card: the local chat id without the internal prefixes.
static QString contactProfileAddress(const QString &key)
{
    const QString local = backendLocalId(key);
    if (local.startsWith(QLatin1String("tg:"))) return local.mid(3);
    if (local.startsWith(QLatin1String("xmpp:"))) return local.mid(5);
    return local;
}

// The backend answer goes through the Rust core, which fills in aliases and trims the
// fields. The dialog only reads the four neutral keys.
static QJsonObject normalizeContactProfile(const QJsonValue &result)
{
    static auto *core = new corvus::core::ProfileCore;
    const QByteArray raw = QJsonDocument(result.toObject()).toJson(QJsonDocument::Compact);
    return QJsonDocument::fromJson(core->normalize_contact_profile(raw)).object();
}

// Right click → "View profile …" in the chat list and in the member list. The card opens
// at once with what Corvus already knows; the backend then supplies the fresh fields.
void MainWindow::showContactProfile(const QString &rawKey)
{
    const QString key = resolveKey(rawKey);
    if (key.isEmpty() || isNoteToSelf(key) || Accounts::isGroupKey(key)) return;
    const Backends::Kind kind = Backends::kindOfConversation(key);
    if (!supportsContactProfile(kind)) return;

    GroupMemberDialog::Options options;
    options.name = displayName(key);
    options.detail = contactProfileAddress(key);
    options.avatar = memberAvatar(key, options.name);
    options.showActions = false;
    auto *dialog = new GroupMemberDialog(options, this);
    dialog->setObjectName(QStringLiteral("contactProfileDialog"));
    QPointer<GroupMemberDialog> guard(dialog);
    dialog->show();

    SignalCli &client = cliForChat(key);
    if (!client.isRunning()) return;
    const int gen = connectGenOf(kind);
    client.call(QStringLiteral("getContactProfile"),
                {{QStringLiteral("recipient"), backendLocalId(key)}},
                [this, key, guard, gen](const QJsonValue &res, const QString &err) {
        if (!guard || !err.isEmpty()) return; // keep what is already shown
        if (gen != connectGenOf(Backends::kindOfConversation(key))) return;
        const QJsonObject profile = normalizeContactProfile(res);
        const QString name = profile.value(QStringLiteral("name")).toString();
        const QString username = profile.value(QStringLiteral("username")).toString();
        const QString address = profile.value(QStringLiteral("address")).toString();
        const QString about = profile.value(QStringLiteral("about")).toString();
        guard->setProfileDetails(name.isEmpty() ? displayName(key) : name, username,
                                 address.isEmpty() ? contactProfileAddress(key) : address, about);
    });
}

// Click on the avatar of a member in a group chat: the card of Signal Desktop with the picture,
// the name and the actions for that person (nickname, block, safety number, other groups and,
// for admins, admin rights and removal).
void MainWindow::showMemberMenu(const QString &authorKey)
{
    const QString groupKey = m_current;
    const auto groupIt = m_convs.constFind(groupKey);
    if (authorKey.isEmpty() || groupIt == m_convs.constEnd() || !groupIt->isGroup) return;
    const QString key = resolveKey(authorKey);
    if (isNoteToSelf(key) || Accounts::isGroupKey(key)) return;

    const GroupInfo::Info info = m_groupInfos.value(groupKey);
    const QString localAuthor = backendLocalId(resolveKey(authorKey));
    const QString localKey = backendLocalId(key);
    const GroupInfo::Member *member = info.member(localAuthor);
    if (!member) member = info.member(localKey);
    // What signal-cli wants in "updateGroup": the number, or the UUID if there is no number.
    const QString memberId = member ? member->id() : localKey;
    const bool memberAdmin = member && member->admin;
    const QString groupAccount = Accounts::chatAccountKey(groupKey);
    const QString groupOwnId = accountIdOfKey(groupAccount);
    const bool selfAdmin = !info.id.isEmpty() && info.isAdmin(groupOwnId);

    const auto convIt = m_convs.constFind(key);
    GroupMemberDialog::Options options;
    options.name = displayName(key);
    options.detail = localKey.startsWith(QLatin1Char('+')) ? localKey : (member ? member->number : QString());
    options.avatar = memberAvatar(key, options.name);
    options.hasNickname = convIt != m_convs.constEnd() && !convIt->localNickname.isEmpty();
    options.blocked = convIt != m_convs.constEnd() && convIt->blocked;
    options.canSafetyNumber = cliForChat(groupKey).isRunning() && Backends::kindOfConversation(key) == Backends::Kind::Signal;
    options.showAdmin = selfAdmin && member;
    options.isAdmin = memberAdmin;
    options.canRemove = selfAdmin && member;
    for (auto it = m_groupInfos.cbegin(); it != m_groupInfos.cend() && !options.canAddToGroup; ++it) {
        const GroupInfo::Info &other = it.value();
        if (Accounts::chatAccountKey(it.key()) != groupAccount) continue;
        if (it.key() == groupKey || !other.isMember || other.isTerminated || !other.canAddMembers(groupOwnId)) continue;
        if (!other.member(localKey) && !other.member(memberId)) options.canAddToGroup = cliForChat(groupKey).isRunning();
    }

    auto *dialog = new GroupMemberDialog(options, this);
    connect(dialog, &GroupMemberDialog::messageRequested, this, [this, key] { openMentionChat(key); });
    connect(dialog, &GroupMemberDialog::nicknameRequested, this, [this, key] { editNickname(key); });
    connect(dialog, &GroupMemberDialog::blockToggled, this, [this, key] {
        ensureContactConversation(key);
        if (m_convs.value(key).blocked) setBlocked(key, false);
        else blockContact(key);
    });
    connect(dialog, &GroupMemberDialog::safetyNumberRequested, this, [this, key] {
        ensureContactConversation(key);
        showSafetyNumber(key);
    });
    connect(dialog, &GroupMemberDialog::addToGroupRequested, this,
            [this, groupKey, key, memberId] { addMemberToOtherGroup(groupKey, key, memberId); });
    connect(dialog, &GroupMemberDialog::adminToggled, this, [this, groupKey, memberId, memberAdmin] {
        updateGroupMember(groupKey, memberAdmin ? QStringLiteral("removeAdmin") : QStringLiteral("admin"), memberId,
                          memberAdmin ? tr("Could not remove the admin rights: %1") : tr("Could not make an admin: %1"));
    });
    connect(dialog, &GroupMemberDialog::removeRequested, this, [this, groupKey, key, memberId] {
        const QString title = m_convs.contains(groupKey) ? m_convs.value(groupKey).title : tr("the group");
        if (QMessageBox::question(this, tr("Remove from group"),
                                  tr("Remove %1 from \"%2\"?").arg(displayName(key), title))
            != QMessageBox::Yes)
            return;
        updateGroupMember(groupKey, QStringLiteral("removeMember"), memberId, tr("Could not remove the member: %1"));
    });
    dialog->show();
}

void MainWindow::joinGroupByLink(const QString &accountKey)
{
    AccountSession *sig = session(accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Signal) : accountKey);
    if (!sig || !sig->enabled || !sig->cli || !sig->cli->isRunning()) return;
    bool ok = false;
    const QString uri = QInputDialog::getText(this, tr("Join group"),
                                              tr("Group invite link (https://signal.group/#…):"),
                                              QLineEdit::Normal, QString(), &ok)
                            .trimmed();
    if (!ok || uri.isEmpty()) return;
    const QString owner = sig->key;
    sig->cli->call(QStringLiteral("joinGroup"), {{QStringLiteral("uri"), uri}},
               [this, owner](const QJsonValue &res, const QString &err) {
        if (!err.isEmpty()) {
            QMessageBox::warning(this, tr("Join group"), tr("Could not join the group: %1").arg(err));
            return;
        }
        const QJsonObject o = res.toObject();
        const QString id = o.value(QStringLiteral("groupId")).toString();
        if (id.isEmpty()) return;
        const QString key = Accounts::chatKey(owner, QStringLiteral("g:") + id);
        refreshGroups([this, key] {
            if (!m_convs.contains(key)) return;
            m_showArchived = false;
            switchConversation(key);
            refreshList();
            showConversation();
        }, session(owner));
    });
}

// ------------------------------------------------- Encrypted history

int MainWindow::ensureSessionHistory(AccountSession *s, const QString &secret)
{
    if (!s || !s->store) return SC_ERR_ARG;
    m_convs.setAccount(s->accountId);
    if (s->store->isOpen()) return SC_OK;
    const QString path = Accounts::historyPathFor(s->key);
    if (HistoryStore::exists(path)) {
        QJsonArray records;
        const int rc = s->store->open(path, secret, &records);
        if (rc != SC_OK) return rc;
        loadHistory(s->key, records);
        return SC_OK;
    }
    return s->store->create(path, secret);
}

// Rust resolves ownership and verifies the complete conversion before retiring the legacy file.
bool MainWindow::migrateLegacyHistory(const QString &secret, const QByteArray &chats)
{
    const int rc = HistoryStore::migrate(Accounts::legacyHistoryPath(), secret, Accounts::legacyRoutes(chats));
    if (rc != SC_OK) {
        QMessageBox::critical(this, tr("Chat history"),
                              tr("Corvus could not verify the migration of every conversation. "
                                 "The original history was kept. Check the registered accounts and existing "
                                 "history files before trying again."));
        return false;
    }
    Accounts::clearLegacySettings();
    return true;
}

bool MainWindow::unlockHistory()
{
    const QString legacyPath = Accounts::legacyHistoryPath();
    const QStringList existingPaths = Accounts::historyPaths();
    const bool legacyExists = existingPaths.contains(legacyPath);
    const bool exists = !existingPaths.isEmpty();
    const QString firstPath = legacyExists ? legacyPath : (existingPaths.isEmpty() ? legacyPath : existingPaths.first());
    QSettings settings;
    m_historyProtectionMode = settings.value(QStringLiteral("historyProtectionMode")).toString();
    if (exists && m_historyProtectionMode.isEmpty())
        m_historyProtectionMode = QStringLiteral("passphrase");
    if (!exists && m_historyProtectionMode.isEmpty()) {
        m_historyProtectionMode = QStringLiteral("keychain");
        QMessageBox choice(this);
        choice.setWindowTitle(tr("Protect chat history"));
        QPushButton *keychain = nullptr;
        if (HistoryKeychain::isAvailable()) {
            choice.setText(tr("Choose how to protect your new chat history."));
            keychain = choice.addButton(tr("System keychain (recommended)"), QMessageBox::AcceptRole);
        } else {
            choice.setText(tr("No system keychain is available. Choose a passphrase to protect your chat history."));
        }
        QPushButton *passphrase = choice.addButton(tr("Use a passphrase"), QMessageBox::ActionRole);
        choice.addButton(QMessageBox::Cancel);
        choice.setDefaultButton(keychain ? keychain : passphrase);
        choice.exec();
        if (choice.clickedButton() == passphrase)
            m_historyProtectionMode = QStringLiteral("passphrase");
        else if (!keychain || choice.clickedButton() != keychain)
            return false;
    }

    QByteArray legacyChats;
    auto probeSecret = [&](const QString &secret) {
        if (legacyExists) return HistoryStore::legacyChats(legacyPath, secret, legacyChats);
        HistoryStore probe;
        return probe.open(firstPath, secret, nullptr);
    };
    auto openAll = [this, legacyExists, &legacyChats](const QString &secret) -> bool {
        m_historySecret = secret;
        if (legacyExists && !migrateLegacyHistory(secret, legacyChats)) return false;
        for (AccountSession *s : sessions()) {
            const int rc = ensureSessionHistory(s);
            if (rc != SC_OK) {
                QMessageBox::critical(this, tr("Chat history"),
                                      tr("%1\n\nFile: %2\n\nKeep the original file and its credentials safe until the problem is resolved.")
                                          .arg(HistoryStore::errorText(rc), Accounts::historyPathFor(s->key)));
                return false;
            }
        }
        return true;
    };

    if (exists && settings.value(QStringLiteral("historyProtectionMode")).toString().isEmpty()) {
        if (HistoryKeychain::isAvailable()) {
            const HistoryKeychain::LoadResult loaded = HistoryKeychain::load([&](const QString &secret) {
                QApplication::setOverrideCursor(Qt::WaitCursor);
                const int rc = probeSecret(secret);
                QApplication::restoreOverrideCursor();
                return rc == SC_OK;
            });
            if (loaded.found) {
                m_historyProtectionMode = QStringLiteral("keychain");
                settings.setValue(QStringLiteral("historyProtectionMode"), m_historyProtectionMode);
                settings.sync();
                return openAll(loaded.secret);
            }
        }
        m_historyProtectionMode = QStringLiteral("passphrase");
    }

    QString unlockError;
    if (m_historyProtectionMode == QLatin1String("keychain")) {
        if (!HistoryKeychain::isAvailable()) {
            QMessageBox::warning(this, tr("Chat history"),
                                 tr("A system keychain is required to protect this history."));
            return false;
        }
        if (exists) {
            int probeRc = SC_OK;
            int fatalRc = SC_OK;
            const HistoryKeychain::LoadResult loaded = HistoryKeychain::load([&](const QString &secret) {
                QApplication::setOverrideCursor(Qt::WaitCursor);
                probeRc = probeSecret(secret);
                QApplication::restoreOverrideCursor();
                if (probeRc != SC_OK && probeRc != SC_ERR_WRONG_PASSPHRASE && fatalRc == SC_OK)
                    fatalRc = probeRc;
                return probeRc == SC_OK;
            });
            if (loaded.found) return openAll(loaded.secret);
            if (!loaded.gotSecret) {
                QMessageBox::critical(this, tr("Chat history"),
                                      tr("Could not read the history key from the system keychain:\n%1").arg(loaded.error));
                return false;
            }
            if (fatalRc != SC_OK) {
                QMessageBox::critical(this, tr("Chat history"), HistoryStore::errorText(fatalRc));
                return false;
            }
            unlockError = tr("The keychain key did not unlock this history. Try its previous passphrase if protection was just changed.");
            m_historyProtectionMode = QStringLiteral("passphrase");
        } else {
            QString secret;
            QString error;
            // The backend data (accounts, sessions, contacts) shares this secret even
            // before the first account creates a history file. Reuse an existing
            // keychain entry so a restart does not generate a new secret.
            const HistoryKeychain::LoadResult existing = HistoryKeychain::load();
            if (existing.found || existing.gotSecret) {
                secret = existing.secret;
            } else {
                if (!existing.entryMissing) {
                    QMessageBox::critical(this, tr("Chat history"),
                                          tr("Could not read the history key from the system keychain:\n%1")
                                              .arg(existing.error));
                    return false;
                }
                secret = HistoryKeychain::generateSecret();
                if (!HistoryKeychain::save(secret, error)) {
                    QMessageBox::critical(this, tr("Chat history"),
                                          tr("Could not save the history key in the system keychain:\n%1").arg(error));
                    return false;
                }
            }
            // A partial setup can already have created a file or a backend keyring.
            // Keep its key available on failure and use it for every registered account.
            if (!openAll(secret)) return false;
            settings.setValue(QStringLiteral("historyProtectionMode"), m_historyProtectionMode);
            settings.sync();
            if (settings.status() != QSettings::NoError) {
                QMessageBox::warning(this, tr("Chat history"),
                                     tr("Could not save the history protection setting."));
            }
            return true;
        }
    }

    QString error = unlockError;
    for (;;) {
        PassphraseDialog dlg(exists ? PassphraseDialog::Unlock : PassphraseDialog::Create, this);
        if (!error.isEmpty()) dlg.setError(error);
        if (dlg.exec() != QDialog::Accepted) return false;

        QApplication::setOverrideCursor(Qt::WaitCursor);
        int rc = SC_OK;
        if (exists) {
            rc = probeSecret(dlg.passphrase());
        } else if (!sessions().isEmpty()) {
            rc = ensureSessionHistory(sessions().first(), dlg.passphrase());
        }
        QApplication::restoreOverrideCursor();

        if (rc == SC_OK) {
            m_historyProtectionMode = QStringLiteral("passphrase");
            settings.setValue(QStringLiteral("historyProtectionMode"), m_historyProtectionMode);
            settings.sync();
            if (settings.status() != QSettings::NoError) {
                QMessageBox::warning(this, tr("Chat history"),
                                     tr("Could not save the history protection setting."));
            }
            return openAll(dlg.passphrase());
        }
        if (rc == SC_ERR_WRONG_PASSPHRASE) {
            error = HistoryStore::errorText(rc);
            continue;
        }
        QMessageBox::critical(this, tr("Chat history"),
                              tr("%1\n\nFile: %2\n\nKeep the original file and its credentials safe until the problem is resolved.")
                                  .arg(HistoryStore::errorText(rc), firstPath));
        return false;
    }
}

void MainWindow::loadHistory(const QString &accountKey, const QJsonArray &records)
{
    if (accountKey.isEmpty()) return;
    if (AccountSession *s = session(accountKey)) m_convs.setAccount(s->accountId);
    for (const QJsonValue &v : records) {
        QJsonObject o = v.toObject();
        if (o.isEmpty()) continue;
        o = Accounts::qualifyRecord(o, accountKey);
        const QString key = o.value(QStringLiteral("c")).toString();
        if (key.isEmpty()) continue;
        if (o.value(QStringLiteral("t")).toString() == QLatin1String("j")) {
            m_declined.insert(key); // declined message request (no conversation is created)
            continue;
        }
        const Conversations::LearntName learnt =
            m_convs.loadRecord(o, tr("Group"), m_contactNames.value(key), tr("Note to Self"));
        if (!learnt.key.isEmpty() && !learnt.name.isEmpty()) m_profileNames.insert(learnt.key, learnt.name);
    }
    // Own Matrix messages used to be stored with the Signal account id as the
    // author. The echo of the Matrix backend carries the Matrix id, so the
    // duplicate check missed it and the message showed up twice. Repair the
    // author of the stored messages on load.
    const QStringList keys = m_convs.keys();
    for (const QString &key : keys) {
        if (Accounts::chatAccountKey(key) != accountKey) continue;
        const bool matrix = Backends::kindOfConversation(key) == Backends::Kind::Matrix;
        const QString selfKey = selfKeyForChat(key);
        if (selfKey.isEmpty()) continue;
        const Conversation conversation = m_convs.value(key);
        for (const Message &m : conversation.msgs) {
            if (!m.outgoing) continue;
            if (!matrix && !m.authorKey.isEmpty()) continue;
            if (m.authorKey == selfKey) continue;
            Message repaired = m;
            repaired.authorKey = selfKey;
            const QStringList oldAuthor = m.authorKey.isEmpty() ? QStringList() : QStringList{m.authorKey};
            m_convs.replaceMessage(key, m.ts(), oldAuthor, repaired);
        }
    }
    pruneExpiredPins();
    refreshList();
    QTimer::singleShot(0, this, [] { HistoryStore::releaseFreeMemory(); });
}

QJsonArray MainWindow::allRecords(const QString &accountKey) const
{
    QJsonArray out;
    QStringList keys = m_convs.keys();
    keys.sort();
    const QString onlyAccount = accountKey.isEmpty() ? activeAccountKey() : accountKey;
    for (const QString &k : keys) {
        const QString owner = Accounts::chatAccountKey(k);
        if (!onlyAccount.isEmpty() && !owner.isEmpty() && owner != onlyAccount) continue;
        const Conversation &c = m_convs.value(k);
        auto localized = [&](const QJsonObject &record) {
            return owner.isEmpty() ? record : Accounts::localizeRecord(record, owner);
        };
        if (!c.storedName.isEmpty()) out.append(localized(Records::name(c.key, c.storedName)));
        if (!c.localNickname.isEmpty()) out.append(localized(Records::nickname(c.key, c.localNickname)));
        if (c.archived || c.sigArchived) out.append(localized(Records::archive(c.key, c.archived, c.sigArchived)));
        if (c.blocked) out.append(localized(Records::blocked(c.key, true)));
        if (c.muted) out.append(localized(Records::mute(c.key, true)));
        out.append(localized(Records::expiration(c.key, c.expirationSeconds)));
        for (const Message &m : c.msgs) {
            bool pending = false;
            for (auto it = m_pendingSends.cbegin(); it != m_pendingSends.cend(); ++it) {
                if (it->conversationKey == c.key && it->temporaryTimestamp == m.ts()) {
                    pending = true;
                    break;
                }
            }
            if (pending) continue;
            out.append(localized(Records::message(c.key, m)));
            for (auto it = m.reactions.cbegin(); it != m.reactions.cend(); ++it)
                out.append(localized(Records::reaction(c.key, m.ts(), effectiveAuthor(c, m), it.key(), it.value())));
            for (auto it = m.poll.votes.cbegin(); it != m.poll.votes.cend(); ++it)
                out.append(localized(Records::pollVote(c.key, m.ts(), effectiveAuthor(c, m), it.key(),
                                                        it.value().optionIndexes, it.value().voteCount, it.value().voteTs)));
        }
        for (const PinInfo &pin : c.pins)
            out.append(localized(Records::pin(c.key, pin.ts, pin.authorKey, pin.by, pin.pinnedAtMs, pin.durationSeconds, false)));
    }
    QStringList declined = m_declined.values();
    std::sort(declined.begin(), declined.end());
    for (const QString &k : declined) {
        const QString owner = Accounts::chatAccountKey(k);
        if (!onlyAccount.isEmpty() && !owner.isEmpty() && owner != onlyAccount) continue;
        out.append(owner.isEmpty() ? Records::requestDeclined(k) : Accounts::localizeRecord(Records::requestDeclined(k), owner));
    }
    return out;
}

void MainWindow::persist(const QJsonObject &record)
{
    const QString key = record.value(QStringLiteral("c")).toString();
    const QString account = Accounts::chatAccountKey(key);
    if (!account.isEmpty()) {
        QJsonObject local = Accounts::localizeRecord(record, account);
        if (HistoryStore *store = storeFor(account)) store->append(local);
        return;
    }
    if (AccountSession *s = session(activeAccountKey())) {
        const QJsonObject local = Accounts::qualifyRecord(record, s->key);
        if (s->store) s->store->append(local);
        return;
    }
    m_store.append(record);
}

int MainWindow::rewriteHistory(const QString &accountKey)
{
    int firstError = SC_OK;
    bool any = false;
    for (AccountSession *s : sessions()) {
        if (!accountKey.isEmpty() && s->key != accountKey) continue;
        if (!s->store || !s->store->isOpen()) continue;
        any = true;
        const int rc = s->store->rewrite(allRecords(s->key));
        if (rc != SC_OK && firstError == SC_OK) firstError = rc;
    }
    if (!any && m_store.isOpen()) {
        const int rc = m_store.rewrite(allRecords());
        if (rc != SC_OK) firstError = rc;
    }
    return firstError;
}

void MainWindow::rewriteHistoryAsync(const QString &accountKey, std::function<void(int)> done)
{
    QList<AccountSession *> targets;
    for (AccountSession *s : sessions()) {
        if (!accountKey.isEmpty() && s->key != accountKey) continue;
        if (s->store && s->store->isOpen()) targets.append(s);
    }
    if (targets.isEmpty()) {
        const int rc = rewriteHistory(accountKey);
        if (done) done(rc);
        return;
    }
    struct Pending { int left = 0; int firstError = SC_OK; };
    auto pending = std::make_shared<Pending>();
    pending->left = targets.size();
    for (AccountSession *s : targets) {
        s->store->rewriteAsync(allRecords(s->key), this, [this, pending, done](int rc) {
            if (rc != SC_OK && pending->firstError == SC_OK) pending->firstError = rc;
            if (--pending->left == 0 && done) done(pending->firstError);
        });
    }
}

void MainWindow::handleHistoryWriteError(int rc)
{
    const QString detail = HistoryStore::errorText(rc);
    qWarning() << "History write failed:" << detail;
    QMessageBox::warning(this, tr("Chat history"),
                         tr("Writing the encrypted chat history failed (%1). Deleted or expired messages may reappear after a restart, and recent changes may not be saved.")
                             .arg(detail));
}

void MainWindow::learnName(const QString &key, const QString &name)
{
    if (isNoteToSelf(key)) return; // the chat with ourselves keeps its fixed title
    const Conversation c = conv(key);
    if (!c.storedName.isEmpty() || c.isGroup) return;
    if (c.title != c.key && c.title != name && c.localNickname.isEmpty()) return; // a saved contact name wins
    m_convs.setField(key, QStringLiteral("storedName"), name);
    if (c.localNickname.isEmpty()) m_convs.setField(key, QStringLiteral("title"), name);
    persist(Records::name(key, name));
    refreshList();
}

void MainWindow::setNickname(const QString &key, const QString &nickname)
{
    if (isNoteToSelf(key)) return; // nicknames are for contacts, not for ourselves
    if (!m_convs.contains(key) || m_convs.value(key).isGroup) return;
    const Conversation conversation = m_convs.value(key);
    m_convs.setField(key, QStringLiteral("localNickname"), nickname);
    m_convs.setField(key, QStringLiteral("title"),
                     nickname.isEmpty()
                         ? m_contactNames.value(key, conversation.storedName.isEmpty() ? key : conversation.storedName)
                         : nickname);
    persist(Records::nickname(key, nickname));
    refreshList();
    // The name is also shown above the messages of that person in group chats.
    if (m_current == key || m_convs.value(m_current).isGroup) showConversation(true);
}

bool MainWindow::finishHistoryRotation()
{
    QSettings settings;
    const QString state = settings.value(QStringLiteral("historyRotation")).toString();
    if (state.isEmpty()) return true;
    if ((state == QLatin1String("commit") || state == QLatin1String("rollback")) &&
        HistoryStore::finishRotation(Accounts::historyDir(), state == QLatin1String("commit")) == SC_OK) {
        settings.remove(QStringLiteral("historyRotation"));
        settings.sync();
        if (settings.status() == QSettings::NoError) return true;
    }
    QMessageBox::critical(this, tr("Chat history"),
                          tr("The protection change is incomplete. Keep the history files and keychain entries. "
                             "Check storage permissions and restart Corvus to retry."));
    return false;
}

void MainWindow::resumeBackendRotation()
{
    QSettings settings;
    m_pendingRekey = settings.value(QStringLiteral("pendingRekey")).toStringList();
    if (m_pendingRekey.isEmpty()) {
        if (settings.value(QStringLiteral("retireKeychain")).toBool()) backendRotationComplete(QString());
        return;
    }
    if (settings.value(QStringLiteral("retireKeychain")).toBool()) {
        const auto previous = HistoryKeychain::load();
        if (previous.found) m_prevCliSecret = previous.secret;
    } else {
        // Never persist a user's passphrase to resume an interrupted transition.
        m_prevCliSecret = QInputDialog::getText(this, tr("Complete protection change"),
            tr("Some accounts still need to update their local credentials. Enter the previous history "
               "passphrase, or cancel to try the current credential alone."), QLineEdit::Password);
    }
}

void MainWindow::backendRotationComplete(const QString &accountKey)
{
    if (!accountKey.isEmpty() && !m_pendingRekey.removeAll(accountKey)) return;
    if (AccountSession *s = session(accountKey)) s->cli->setPreviousSecret(QString());
    QSettings settings;
    settings.setValue(QStringLiteral("pendingRekey"), m_pendingRekey);
    settings.sync();
    if (!m_pendingRekey.isEmpty() || settings.status() != QSettings::NoError) return;
    m_prevCliSecret.clear();
    if (settings.value(QStringLiteral("retireKeychain")).toBool() &&
        m_historyProtectionMode == QLatin1String("passphrase")) {
        QString error;
        if (HistoryKeychain::clear(error))
            settings.remove(QStringLiteral("retireKeychain"));
        else
            QMessageBox::warning(this, tr("Chat history"), tr("The previous system key could not be removed. "
                                                              "Corvus will retry at the next start."));
    }
}

void MainWindow::changeHistoryProtection()
{
    QSettings settings;
    if (!m_pendingRekey.isEmpty() || settings.contains(QStringLiteral("historyRotation")) ||
        settings.value(QStringLiteral("retireKeychain")).toBool()) {
        QMessageBox::warning(this, tr("Chat history"), tr("Finish the previous change first. Reconnect all "
                                                         "accounts, including disabled ones, and restart Corvus."));
        return;
    }
    QMessageBox choice(this);
    choice.setWindowTitle(tr("Chat history protection"));
    choice.setText(tr("Choose how to protect the encrypted chat history. Keep your previous credential "
                      "until all accounts have reconnected."));
    QPushButton *keychain = choice.addButton(tr("System keychain"), QMessageBox::AcceptRole);
    QPushButton *passphrase = choice.addButton(tr("Passphrase"), QMessageBox::ActionRole);
    choice.addButton(QMessageBox::Cancel);
    const bool wasKeychain = m_historyProtectionMode == QLatin1String("keychain");
    choice.setDefaultButton(wasKeychain ? keychain : passphrase);
    choice.exec();
    const bool useKeychain = choice.clickedButton() == keychain;
    if ((!useKeychain && choice.clickedButton() != passphrase) || (useKeychain && wasKeychain)) return;
    if (useKeychain && !HistoryKeychain::isAvailable()) {
        QMessageBox::warning(this, tr("Chat history"), tr("No system keychain is available."));
        return;
    }

    const QString oldSecret = m_historySecret;
    QString newSecret;
    PassphraseDialog dialog(wasKeychain ? PassphraseDialog::Create :
                            (useKeychain ? PassphraseDialog::Unlock : PassphraseDialog::Change), this);
    for (;;) {
        if (dialog.exec() != QDialog::Accepted || m_wiping || m_locked) return;
        if (wasKeychain || (useKeychain ? dialog.passphrase() : dialog.oldPassphrase()) == oldSecret) break;
        dialog.setError(tr("The current passphrase is wrong."));
    }
    newSecret = useKeychain ? HistoryKeychain::generateSecret() : dialog.passphrase();
    if (newSecret.isEmpty() || newSecret == oldSecret) return;
    const QString dir = Accounts::historyDir();
    if (!QDir(dir).entryList({QStringLiteral("history*.corvus.rollback")}, QDir::AllEntries | QDir::Hidden |
                             QDir::System).isEmpty()) {
        QMessageBox::critical(this, tr("Chat history"), tr("A previous rollback file still exists. "
                                                         "Keep it safe and resolve the previous change first."));
        return;
    }
    QString error;
    if (wasKeychain && !HistoryKeychain::load([&](const QString &key) { return key == oldSecret; }).found) {
        QMessageBox::warning(this, tr("Chat history"), tr("The current system key could not be verified."));
        return;
    }
    if (useKeychain && (!HistoryKeychain::save(newSecret, error) ||
        !HistoryKeychain::load([&](const QString &key) { return key == newSecret; }).found)) {
        QMessageBox::critical(this, tr("Chat history"), tr("The new system key could not be saved and verified."));
        return;
    }
    if (m_wiping || m_locked) return;
    flushStaged();
    settings.setValue(QStringLiteral("historyRotation"), QStringLiteral("rollback"));
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        QMessageBox::critical(this, tr("Chat history"), tr("Could not save the history protection setting."));
        return;
    }

    // No nested event loop while writers are closed. QSettings commits mode
    // and decision together. A restart before that point restores every original.
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QList<QPair<HistoryStore *, QString>> writers;
    QStringList pending;
    for (AccountSession *s : sessions()) {
        pending.append(s->key);
        if (s->store && s->store->isOpen()) writers.append({s->store, Accounts::historyPathFor(s->key)});
    }
    if (m_store.isOpen()) writers.append({&m_store, historyPath()});
    for (const auto &writer : writers) writer.first->close();
    const int rc = HistoryStore::rotate(dir, oldSecret, newSecret);
    const QString mode = useKeychain ? QStringLiteral("keychain") : QStringLiteral("passphrase");
    if (rc == SC_OK) {
        settings.setValue(QStringLiteral("historyProtectionMode"), mode);
        settings.setValue(QStringLiteral("pendingRekey"), pending);
        settings.setValue(QStringLiteral("retireKeychain"), wasKeychain);
        settings.setValue(QStringLiteral("historyRotation"), QStringLiteral("commit"));
        settings.sync();
    }
    const bool committed = rc == SC_OK && settings.status() == QSettings::NoError;
    if (!committed) {
        settings.setValue(QStringLiteral("historyRotation"), QStringLiteral("rollback"));
        settings.setValue(QStringLiteral("historyProtectionMode"), m_historyProtectionMode);
        settings.remove(QStringLiteral("pendingRekey"));
        settings.remove(QStringLiteral("retireKeychain"));
        settings.sync();
    }
    bool ready = finishHistoryRotation();
    for (const auto &writer : writers) {
        if (ready && writer.first->open(writer.second, committed ? newSecret : oldSecret, nullptr) != SC_OK)
            ready = false;
    }
    QApplication::restoreOverrideCursor();
    if (!ready) {
        QMessageBox::critical(this, tr("Chat history"), tr("The history could not be reopened. "
                                                         "Keep both credentials and restart Corvus."));
        quitApplication();
        return;
    }
    if (!committed) {
        if (useKeychain) HistoryKeychain::clear(error);
        QMessageBox::critical(this, tr("Chat history"), tr("The protection change failed. "
                                                        "The original histories were restored."));
        return;
    }

    m_historyProtectionMode = mode;
    m_historySecret = newSecret;
    m_pendingRekey = pending;
    m_prevCliSecret = oldSecret;
    for (SignalCli *client : {&m_cli, &m_matrixCli, &m_ircCli, &m_xmppCli, &m_telegramCli}) {
        client->setSecret(newSecret);
        client->setPreviousSecret(QString());
    }
    for (AccountSession *s : sessions()) {
        s->cli->setSecret(newSecret);
        s->cli->setPreviousSecret(QString());
        if (s->enabled) connectSession(s);
    }
    if (pending.isEmpty()) backendRotationComplete(QString());
    QMessageBox::information(this, tr("Chat history"),
                             tr("History protection changed. Keep your previous credential until all accounts "
                                "have reconnected with the new one."));
}

void MainWindow::deleteConversation(const QString &key)
{
    if (!m_convs.contains(key)) return;
    if (isNoteToSelf(key)) return; // Note to Self cannot be deleted (like the official client)
    if (QMessageBox::question(this, tr("Delete conversation"),
                              tr("Delete “%1” and its stored messages from this computer?").arg(m_convs.value(key).title))
        != QMessageBox::Yes)
        return;
    removeConversation(key);
}

// Removes the conversation and its history without asking (used by "Delete conversation").
void MainWindow::removeConversation(const QString &key)
{
    if (!m_convs.contains(key)) return;
    if (key == m_editKey) cancelEdit();
    // The chat is gone: the backend's stored copies of its attachments go too (F1).
    for (const Message &m : m_convs.value(key).msgs) deleteAttachmentFiles(m.attachments, key);
    m_convs.remove(key);
    m_drafts.remove(key);
    if (key == m_current) {
        m_current.clear();
        m_input->clear();
        m_replyQuote = Quote();
        m_pendingFiles.clear();
        m_pendingGifAnalyticsUrl.clear();
        updateReplyBar();
        updateAttachBar();
    }
    // Compacts the file (old ciphertext is gone); runs on the history writer thread.
    const QString owner = Accounts::chatAccountKey(key);
    rewriteHistoryAsync(owner, [this](int rc) {
        if (rc != SC_OK) handleHistoryWriteError(rc);
    });
    refreshList();
    showConversation();
}

void MainWindow::deleteMessage(int idx)
{
    if (!m_convs.contains(m_current) || idx < 0 || idx >= m_convs.value(m_current).msgs.size()) return;
    const Conversation &conversation = m_convs.value(m_current);
    const Message message = conversation.msgs[idx];
    for (auto it = m_pendingSends.cbegin(); it != m_pendingSends.cend(); ++it) {
        if (it->conversationKey == conversation.key && it->temporaryTimestamp == message.ts()) {
            return;
        }
    }

    const Backends::Kind kind = Backends::kindOfConversation(conversation.key);
    const qint64 age = QDateTime::currentMSecsSinceEpoch() - message.ts();
    // Telegram timestamps carry the low digits of the chat message id, so a
    // fresh message can be up to one second ahead of the local clock.
    const qint64 minAge = kind == Backends::Kind::Telegram ? -1000 : 0;
    const bool canDeleteForEveryone = message.outgoing && !message.deleted && age >= minAge &&
                                      age <= 24LL * 60 * 60 * 1000 && supportsRemoteDelete();
    QMessageBox box(QMessageBox::Question, tr("Delete message"),
                    canDeleteForEveryone ? tr("Delete this message from this device or for everyone?")
                                         : tr("Delete this message from this device?"),
                    QMessageBox::NoButton, this);
    QPushButton *local = box.addButton(tr("Delete for me"), QMessageBox::DestructiveRole);
    QPushButton *remote = canDeleteForEveryone
                              ? box.addButton(tr("Delete for everyone"), QMessageBox::DestructiveRole)
                              : nullptr;
    box.addButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() == local) {
        // Deleted only for me: the backend's stored copy of the attachments goes too (F1).
        deleteAttachmentFiles(message.attachments, conversation.key);
        removeMessage(conversation.key, message.ts());
        return;
    }
    if (box.clickedButton() != remote || !remote) return;

    QJsonObject params{{QStringLiteral("targetTimestamp"), QJsonValue(static_cast<qint64>(message.ts()))}};
    if (conversation.isGroup)
        params[QStringLiteral("groupIds")] = QJsonArray{backendGroupId(conversation.key)};
    else
        params[QStringLiteral("recipients")] = QJsonArray{backendLocalId(resolveKey(conversation.key))};

    const QString key = conversation.key;
    const qint64 timestamp = message.ts();
    cliForChat(key).call(QStringLiteral("remoteDelete"), params, [this, key, timestamp](const QJsonValue &, const QString &err) {
        if (!err.isEmpty()) {
            return;
        }
        // Like the official clients: a placeholder stays where the message was.
        if (!applyDelete(key, timestamp, {})) return;
    });
}

bool MainWindow::removeMessage(const QString &key, qint64 timestamp)
{
    if (!m_convs.contains(key)) return false;
    const Conversation conversation = m_convs.value(key);
    const int index = findMessage(conversation, timestamp, {});
    if (index < 0) return false;
    const Message removed = conversation.msgs.at(index);
    if (m_editKey == key && m_editTs == removed.ts()) cancelEdit();

    m_convs.removeMessage(key, timestamp, {});
    const int rc = rewriteHistory(Accounts::chatAccountKey(key));
    if (rc != SC_OK) {
        // The file could not be compacted: put the message back where it was.
        m_convs.insertMessage(key, removed, removed.sortTs());
        handleHistoryWriteError(rc);
        return false;
    }
    if (key == m_current) showConversation(true);
    refreshList();
    return true;
}

// --------------------------------------------------------------- Model

QString MainWindow::resolveKey(const QString &id) const
{
    const auto it = m_alias.constFind(id);
    if (it != m_alias.constEnd()) return it.value();
    return id;
}

// True for our own account: the "Note to Self" chat (key may be the number or our UUID).
// Matrix has no Note to Self feature, so only Signal accounts have one.
bool MainWindow::isNoteToSelf(const QString &key) const
{
    const QString owner = Accounts::chatAccountKey(key);
    if (!owner.isEmpty()) {
        if (Accounts::backendOfAccount(owner) != QLatin1String("signal")) return false;
        const QString selfKey = Accounts::chatKey(owner, accountIdOfKey(owner));
        if (selfKey.isEmpty() || selfKey == owner + QLatin1Char('|')) return false;
        return key == selfKey || resolveKey(key) == selfKey;
    }
    if (Backends::kindOfConversation(key) != Backends::Kind::Signal) return false;
    return !m_account.isEmpty() && (key == m_account || resolveKey(key) == m_account);
}

Conversation MainWindow::conv(const QString &key, const QString &title, bool group)
{
    // The core keeps the chat; the title rules (the saved contact name, "Note to
    // Self" instead of our own number) live there too. What only the widget side
    // knows — the address book and the translation — arrives as arguments.
    const bool existed = m_convs.contains(key);
    Conversation c = m_convs.ensure(key, title, group, m_contactNames.value(key), !group && isNoteToSelf(key),
                                    tr("Note to Self"));
    // A new chat starts out of the archive (activity brings chats back). Remember the
    // phone's archive flag as the synced state, so the next contact sync does not move
    // the chat into the archive folder just because the phone still has it archived.
    if (!existed && !group) {
        if (m_phoneArchived.contains(key)) {
            if (!c.sigArchived && m_phoneArchived.value(key)) {
                m_convs.setField(key, QStringLiteral("sigArchived"), true);
                c.sigArchived = true;
            }
        } else {
            // The contact list has not arrived yet: let the first sync adopt the phone's
            // flag without archiving the chat that was just created here.
            m_newChats.insert(key);
        }
    }
    return c;
}

QString MainWindow::effectiveAuthor(const Conversation &c, const Message &m) const
{
    if (!m.authorKey.isEmpty()) return m.authorKey;
    if (m.outgoing) return selfKeyForChat(c.key);
    return c.isGroup ? QString() : c.key;
}

bool MainWindow::authorMatches(const Conversation &c, const Message &m, const QStringList &authors) const
{
    const QString mk = effectiveAuthor(c, m);
    for (const QString &a : authors)
        if (!a.isEmpty() && (mk == a || mk == resolveKey(a))) return true;
    return false;
}

QStringList MainWindow::resolvedAuthors(const QStringList &authors) const
{
    QStringList out;
    for (const QString &author : authors) {
        if (author.isEmpty()) continue;
        if (!out.contains(author)) out << author;
        const QString resolved = resolveKey(author);
        if (!resolved.isEmpty() && !out.contains(resolved)) out << resolved;
    }
    return out;
}

// Authors empty => match by timestamp only.
int MainWindow::findMessage(const Conversation &c, qint64 ts, const QStringList &authors) const
{
    QStringList nonEmpty;
    for (const QString &a : authors)
        if (!a.isEmpty()) nonEmpty << a;
    for (int i = c.msgs.size() - 1; i >= 0; --i) {
        if (c.msgs[i].ts() != ts && !(c.msgs[i].editTs > 0 && c.msgs[i].editTs == ts)) continue;
        if (nonEmpty.isEmpty() || authorMatches(c, c.msgs[i], nonEmpty)) return i;
    }
    return -1;
}

// --- chat history transferred from the phone while linking -----------------------------

// Corvus-cli imported the archive the phone uploaded when this device was linked (the
// "Transfer message history" choice, Signal's synchronized start). The transferred history
// is served as envelope JSONs exactly like live receive notifications; it is replayed into
// the local store once and cleared in the backend afterwards. Unlike a live message, the
// replay is silent: no unread counters, notifications, receipts or typing state, and
// messages are ordered by their original timestamps. Like the official client, the replay
// runs behind a modal progress screen — no chat is usable until it finished.
void MainWindow::startHistoryImportReplay(AccountSession *accountSession)
{
    SignalCli *client = accountSession && accountSession->cli ? accountSession->cli
                         : (accountSession ? nullptr : &m_cli);
    if (!client || !client->isRunning()) return;
    const QString accountKey = accountSession ? accountSession->key : QString();
    client->call(QStringLiteral("listHistoryImport"), {}, [this, accountKey](const QJsonValue &result, const QString &error) {
        if (!error.isEmpty()) return;
        const QJsonObject object = result.toObject();
        if (!object.value(QStringLiteral("available")).toBool()) return;
        m_importActive = true;
        m_importDone = 0;
        m_importTotal = object.value(QStringLiteral("count")).toDouble();
        m_importSeen.clear();
        showImportScreen();
        fetchHistoryBatch(0, accountKey);
    });
}

// The modal screen the import runs behind: the window stays covered and the chats appear
// only when the import finished, like the official client's loading step after linking.
void MainWindow::showImportScreen()
{
    closeImportScreen();
    m_importScreen = new QDialog(this);
    m_importScreen->setModal(true);
    m_importScreen->setWindowTitle(tr("Chat history"));
    auto *lay = new QVBoxLayout(m_importScreen);
    const qint64 total = m_importTelegram ? m_importChatsTotal : m_importTotal;
    if (m_importTelegram) {
        m_importText = new QLabel(tr("Importing the Telegram chat history … (%1 of %2 chats, %3 messages)")
                                      .arg(m_importChatsDone)
                                      .arg(m_importChatsTotal)
                                      .arg(m_importMessagesDone));
    } else {
        m_importText = new QLabel(m_importTotal > 0
                                      ? tr("Importing the transferred chat history … (%1 of %2 messages)")
                                            .arg(m_importDone).arg(m_importTotal)
                                      : tr("Importing the transferred chat history …"));
    }
    m_importText->setWordWrap(true);
    lay->addWidget(m_importText);
    m_importBar = new QProgressBar(m_importScreen);
    m_importBar->setRange(0, total > 0 ? int(std::min<qint64>(total, std::numeric_limits<int>::max())) : 0);
    m_importBar->setTextVisible(false);
    lay->addWidget(m_importBar);
    m_importScreen->show();
}

void MainWindow::closeImportScreen()
{
    if (!m_importScreen) return;
    m_importScreen->close();
    m_importScreen->deleteLater();
    m_importScreen = nullptr;
    m_importText = nullptr;
    m_importBar = nullptr;
}

void MainWindow::finishHistoryImport(const QString &accountKey)
{
    m_importActive = false;
    m_importTelegram = false;
    m_importSeen.clear();
    closeImportScreen();
    SignalCli *client = nullptr;
    if (!accountKey.isEmpty()) {
        if (AccountSession *s = session(accountKey)) client = s->cli;
    } else {
        client = &m_cli;
    }
    if (client) client->call(QStringLiteral("clearHistoryImport"), {}, {});
    // The chats were hidden behind the import screen until now; this is the moment they
    // appear, complete with the transferred history.
    refreshList();
    if (!m_current.isEmpty()) showConversation(true);
}

void MainWindow::fetchHistoryBatch(qint64 cursor, const QString &accountKey)
{
    SignalCli *client = nullptr;
    if (!accountKey.isEmpty()) {
        if (AccountSession *s = session(accountKey)) client = s->cli;
    } else {
        client = &m_cli;
    }
    if (!client || !client->isRunning()) {
        closeImportScreen();
        m_importActive = false;
        return;
    }
    const QJsonObject params{{QStringLiteral("cursor"), static_cast<double>(cursor)},
                             {QStringLiteral("limit"), 2000}};
    client->call(QStringLiteral("fetchHistoryImport"), params,
                 [this, accountKey](const QJsonValue &result, const QString &error) {
        if (!error.isEmpty()) {
            // The source stays in place: the next start replays whatever is still pending.
            m_importActive = false;
            m_importSeen.clear();
            closeImportScreen();
            return;
        }
        const QJsonObject page = result.toObject();
        const QJsonArray messages = page.value(QStringLiteral("messages")).toArray();
        for (const QJsonValue &v : messages)
            onHistoryEnvelope(v.toObject(), accountKey);
        m_importDone += messages.size();
        if (m_importBar && m_importTotal > 0)
            m_importBar->setValue(int(std::min<qint64>(m_importDone, m_importTotal)));
        if (m_importText && m_importTotal > 0)
            m_importText->setText(tr("Importing the transferred chat history … (%1 of %2 messages)")
                                      .arg(m_importDone).arg(m_importTotal));
        const QJsonValue next = page.value(QStringLiteral("nextCursor"));
        if (next.isDouble())
            fetchHistoryBatch(static_cast<qint64>(next.toDouble()), accountKey);
        else
            finishHistoryImport(accountKey);
    });
}

void MainWindow::startTelegramHistoryImport(AccountSession *accountSession)
{
    if (!accountSession || !accountSession->cli || !accountSession->cli->isRunning()) return;
    const QString accountKey = accountSession->key;
    accountSession->cli->call(QStringLiteral("historyImportStatus"), {},
                              [this, accountKey](const QJsonValue &result, const QString &error) {
        if (!error.isEmpty()) {
            qWarning() << "[corvus] cannot read the Telegram history import state:" << error;
            return;
        }
        const QJsonObject object = result.toObject();
        if (object.value(QStringLiteral("completed")).toBool()) {
            m_telegramFullyImported.insert(accountKey);
            return;
        }
        if (!object.value(QStringLiteral("available")).toBool()) return;
        m_importActive = true;
        m_importTelegram = true;
        m_importTotal = 0;
        m_importDone = 0;
        m_importChatsTotal = static_cast<qint64>(object.value(QStringLiteral("totalChats")).toDouble());
        m_importChatsDone = static_cast<qint64>(object.value(QStringLiteral("doneChats")).toDouble());
        m_importMessagesDone = 0;
        m_importSeen.clear();
        showImportScreen();
        fetchTelegramHistoryBatch(accountKey);
    });
}

void MainWindow::fetchTelegramHistoryBatch(const QString &accountKey)
{
    AccountSession *s = session(accountKey);
    SignalCli *client = s ? s->cli : nullptr;
    if (!client || !client->isRunning()) {
        m_importActive = false;
        m_importTelegram = false;
        m_importSeen.clear();
        closeImportScreen();
        return;
    }
    const QJsonObject params{{QStringLiteral("limit"), 500}};
    client->call(QStringLiteral("fetchHistoryImport"), params,
                 [this, accountKey](const QJsonValue &result, const QString &error) {
        if (!error.isEmpty()) {
            qWarning() << "[corvus] cannot import the Telegram chat history:" << error;
            m_importActive = false;
            m_importTelegram = false;
            m_importSeen.clear();
            closeImportScreen();
            refreshList();
            if (!m_current.isEmpty()) showConversation(true);
            return;
        }
        const QJsonObject page = result.toObject();
        const QJsonArray messages = page.value(QStringLiteral("messages")).toArray();
        for (const QJsonValue &v : messages) {
            if (v.isObject()) onHistoryEnvelope(v.toObject(), accountKey);
        }
        m_importMessagesDone += messages.size();
        m_importChatsTotal = static_cast<qint64>(page.value(QStringLiteral("totalChats")).toDouble());
        m_importChatsDone = static_cast<qint64>(page.value(QStringLiteral("doneChats")).toDouble());
        if (m_importBar)
            m_importBar->setRange(0, m_importChatsTotal > 0
                                          ? int(std::min<qint64>(m_importChatsTotal, std::numeric_limits<int>::max()))
                                          : 0);
        if (m_importBar && m_importChatsTotal > 0)
            m_importBar->setValue(int(std::min<qint64>(m_importChatsDone, m_importChatsTotal)));
        if (m_importText)
            m_importText->setText(tr("Importing the Telegram chat history … (%1 of %2 chats, %3 messages)")
                                      .arg(m_importChatsDone)
                                      .arg(m_importChatsTotal)
                                      .arg(m_importMessagesDone));
        if (page.value(QStringLiteral("done")).toBool())
            finishTelegramHistoryImport(accountKey);
        else
            fetchTelegramHistoryBatch(accountKey);
    });
}

void MainWindow::finishTelegramHistoryImport(const QString &accountKey)
{
    AccountSession *s = session(accountKey);
    if (s && s->cli) s->cli->call(QStringLiteral("completeHistoryImport"), {}, {});
    m_importActive = false;
    m_importTelegram = false;
    m_importSeen.clear();
    closeImportScreen();
    m_telegramFullyImported.insert(accountKey);
    m_importChatsTotal = 0;
    m_importChatsDone = 0;
    m_importMessagesDone = 0;
    refreshList();
    if (!m_current.isEmpty()) showConversation(true);
}

void MainWindow::onHistoryEnvelope(const QJsonObject &env, const QString &accountKey)
{
    ParsedEnvelope pe = parseEnvelope(env);
    if (pe.kind == ParsedEnvelope::None) return;

    const QString account = accountKey.isEmpty()
                                ? primaryAccountKey(Backends::Kind::Signal)
                                : accountKey;
    if (account.isEmpty()) return;
    const QString ownId = accountIdOfKey(account);
    const QString own = Accounts::chatKey(account, ownId);
    auto qualify = [&](QString id) {
        if (id.isEmpty() || Accounts::isChatKey(id) || ownId.isEmpty() || id == ownId) {
            if (id == ownId) return own;
            return id;
        }
        return Accounts::chatKey(account, id);
    };
    pe.src = qualify(pe.src);
    pe.srcUuid = qualify(pe.srcUuid);
    pe.destination = qualify(pe.destination);
    pe.targetNumber = qualify(pe.targetNumber);
    pe.targetUuid = qualify(pe.targetUuid);
    pe.msg.authorKey = qualify(pe.msg.authorKey);
    if (pe.msg.quote.valid) pe.msg.quote.authorKey = qualify(pe.msg.quote.authorKey);
    if (pe.msg.contactNumber == ownId) pe.msg.contactNumber = ownId;
    for (MentionRange &mention : pe.msg.mentions) mention.uuid = qualify(mention.uuid);

    const bool group = !pe.groupId.isEmpty();
    const QString srcKey = resolveKey(pe.src);
    if (!pe.outgoing && !pe.srcName.isEmpty()) {
        m_profileNames.insert(resolveKey(pe.src), pe.srcName);
        if (!pe.srcUuid.isEmpty()) m_profileNames.insert(pe.srcUuid, pe.srcName);
    }
    const QString groupKey = group ? Accounts::chatKey(account, QStringLiteral("g:") + pe.groupId) : QString();
    const QString key = group ? groupKey : (pe.outgoing ? resolveKey(pe.destination) : srcKey);
    if (key.isEmpty()) return;

    // A dataMessage from our own number is the "Note to Self" chat: our own send.
    if (!pe.outgoing && !group && isNoteToSelf(srcKey)) pe.outgoing = true;

    switch (pe.kind) {
    case ParsedEnvelope::Message_: {
        Message m = pe.msg;
        m.outgoing = pe.outgoing;
        m.authorKey = pe.outgoing ? own : srcKey;
        if (m.viewOnce) {
            // Like the official clients: only the photo, no caption, quote or own media.
            m.text.clear();
            m.textStyles.clear();
            m.mentions.clear();
            m.quote = Quote();
            m.linkPreview = LinkPreview();
            if (m.outgoing) m.attachments.clear();
        }
        if (m.quote.valid) m.quote.authorKey = resolveKey(m.quote.authorKey);
        // Disappearing messages start their timer when they were sent or received; the
        // phone already left the long-expired ones out of the transfer.
        if (m.expiresInSeconds > 0) m.expirationStartMs = m.ts();
        const QString title = group ? groupTitleFor(key, pe.groupName) : (pe.outgoing ? key : srcKey);
        addHistoryMessage(key, m, title, group);
        return;
    }
    case ParsedEnvelope::Reaction: {
        const QString gid = env.value(QStringLiteral("dataMessage")).toObject().value(QStringLiteral("groupInfo")).toObject()
                                .value(QStringLiteral("groupId")).toString();
        const QString rkey = !gid.isEmpty() ? Accounts::chatKey(account, QStringLiteral("g:") + gid) : key;
        const QString reactor = pe.outgoing ? own : srcKey;
        applyReaction(rkey, pe.targetTs, {pe.targetNumber, pe.targetUuid}, reactor, pe.remove ? QString() : pe.emoji);
        return;
    }
    case ParsedEnvelope::Edit: {
        const QString author = pe.outgoing ? own : srcKey;
        applyEdit(key, pe.targetTs, {author}, pe.msg.text, pe.msg.ts(), pe.msg.textStyles, pe.msg.mentions);
        return;
    }
    case ParsedEnvelope::Delete: {
        const QString author = pe.outgoing ? own : srcKey;
        applyDelete(key, pe.targetTs, {author});
        return;
    }
    case ParsedEnvelope::ExpirationUpdate: {
        if (m_convs.contains(key) && m_convs.value(key).expirationSeconds != pe.expirationSeconds) {
            m_convs.setField(key, QStringLiteral("expirationSeconds"), pe.expirationSeconds);
            persist(Records::expiration(key, pe.expirationSeconds));
        }
        return;
    }
    default:
        return; // receipts, typing, pins and polls are not part of the transfer
    }
}

void MainWindow::addHistoryMessage(const QString &key, Message m, const QString &title, bool group)
{
    if (key != m_current) m_view->invalidateConversation(key);
    const Conversation c = conv(key, title, group);
    const QString author = effectiveAuthor(c, m);
    if (m_importActive) {
        // Constant-time duplicate check: the backward findMessage scan per message made the
        // replay O(n²), noticeably slower than the official client on large histories.
        auto seenIt = m_importSeen.find(key);
        if (seenIt == m_importSeen.end()) {
            // A Telegram account may already have local messages before the full import.
            // Seed the set so existing messages are not inserted a second time.
            QHash<qint64, QStringList> existing;
            for (const Message &old : c.msgs) {
                const QString a = effectiveAuthor(c, old);
                auto at = existing.find(old.ts());
                if (at != existing.end())
                    at->append(a);
                else
                    existing.insert(old.ts(), QStringList{a});
            }
            seenIt = m_importSeen.insert(key, existing);
        }
        auto &seen = *seenIt;
        auto at = seen.find(m.ts());
        if (at != seen.end()) {
            if (at->contains(author)) return; // duplicate
            at->append(author);
        } else {
            seen.insert(m.ts(), QStringList{author});
        }
    } else if (findMessage(c, m.ts(), QStringList{author}) >= 0) {
        return; // duplicate
    }
    // The replay orders by the original timestamps, not by "now". Telegram delivers the
    // imported history oldest first, also into chats that already have newer messages.
    if (m_importTelegram) {
        m.orderTs = m.ts();
    } else {
        const qint64 previousOrder = c.msgs.isEmpty() ? 0 : c.msgs.last().sortTs();
        m.orderTs = std::max(m.ts(), previousOrder + 1);
    }
    const int at = m_convs.insertMessage(key, m, m.orderTs);
    m = m_convs.value(key).msgs.at(at); // the message as stored
    persist(Records::message(key, m));

    // Like the official client: activity brings an archived chat back.
    if (c.archived) {
        m_convs.setField(key, QStringLiteral("archived"), false);
        persist(Records::archive(key, false, c.sigArchived));
    }
    // While the import runs, the window is covered by the progress screen and the list is
    // refreshed once when it finished — no per-message view updates.
    if (!m_importActive && key == m_current) {
        if (at == m_convs.value(key).msgs.size() - 1)
            m_view->appendMessage(m);
        else
            showConversation(true);
    }
}

bool MainWindow::addMessage(const QString &key, Message m, const QString &title, bool group)
{
    if (key != m_current) m_view->invalidateConversation(key);
    const Conversation c = conv(key, title, group);
    if (findMessage(c, m.ts(), QStringList{effectiveAuthor(c, m)}) >= 0) return false; // duplicate
    if (!m.outgoing && m.expiresInSeconds > 0 && key == m_current && isVisible() && !isMinimized())
        m.expirationStartMs = QDateTime::currentMSecsSinceEpoch();

    // A message in the selected chat is only read while the window is visible.
    const bool looking = key == m_current && userIsLooking();
    const Conversations::Added added =
        m_convs.addMessage(key, m, m_envArrivalMs, QDateTime::currentMSecsSinceEpoch(), looking, title, group,
                           m_contactNames.value(key), !group && isNoteToSelf(key), tr("Note to Self"));
    if (!added.inserted) return false;
    m = m_convs.value(key).msgs.at(added.index); // the message as stored (it got its local order)
    persist(Records::message(key, m));

    // Like the official client: activity brings an archived chat back.
    if (added.unarchived) persist(Records::archive(key, false, c.sigArchived));

    if (key == m_current) {
        if (added.index == m_convs.value(key).msgs.size() - 1)
            m_view->appendMessage(m);
        else if (m_catchingUp)
            scheduleConversationRefresh(key); // older messages land above: one re-render, not one per message
        else
            showConversation(true);
    }
    refreshList();
    if (!m.outgoing && !isActiveWindow() && m_notify.flashTaskbar) QApplication::alert(this);
    return true;
}

void MainWindow::finalizePendingSend(const QString &id, qint64 timestamp, const Message *echo)
{
    auto pendingIt = m_pendingSends.find(id);
    if (pendingIt == m_pendingSends.end()) return;

    const PendingSend pending = pendingIt.value();
    if (pending.conversationKey != m_current)
        m_view->invalidateConversation(pending.conversationKey);
    if (timestamp <= 0) timestamp = QDateTime::currentMSecsSinceEpoch();

    Message confirmed = pending.message;
    confirmed.time = QDateTime::fromMSecsSinceEpoch(timestamp);
    if (echo && echo->expiresInSeconds > 0) confirmed.expiresInSeconds = echo->expiresInSeconds;
    if (echo && echo->viewOnce) confirmed.viewOnce = true;
    if (confirmed.viewOnce) {
        confirmed.text.clear();
        confirmed.textStyles.clear();
        confirmed.mentions.clear();
        confirmed.quote = Quote();
        confirmed.attachments.clear();
    }
    if (confirmed.expiresInSeconds > 0) confirmed.expirationStartMs = timestamp;
    if (echo) {
        // Keep the local file paths and thumbnails, but copy the remote attachment IDs
        // when signal-cli's own-message envelope reaches us before the RPC reply.
        for (int i = 0; i < confirmed.attachments.size() && i < echo->attachments.size(); ++i) {
            if (!echo->attachments[i].id.isEmpty())
                confirmed.attachments[i].id = echo->attachments[i].id;
        }
    }

    if (!m_convs.contains(pending.conversationKey)) {
        if (echo) pendingIt->echoReceived = true;
        else m_pendingSends.erase(pendingIt);
        addMessage(pending.conversationKey, confirmed);
        return;
    }

    // Our own messages belong to the account of the chat's backend: Signal and
    // Matrix run side by side, and the Matrix echo carries the Matrix account id.
    const QString selfKey = accountOfChat(pending.conversationKey);
    const Conversation conversation = m_convs.value(pending.conversationKey);
    int previewIndex = -1;
    for (int i = 0; i < conversation.msgs.size(); ++i) {
        if (conversation.msgs[i].ts() == pending.temporaryTimestamp &&
            conversation.msgs[i].outgoing &&
            conversation.msgs[i].authorKey == selfKey) {
            previewIndex = i;
            break;
        }
    }

    if (previewIndex < 0) {
        if (echo) pendingIt->echoReceived = true;
        else m_pendingSends.erase(pendingIt);
        addMessage(pending.conversationKey, confirmed);
        return;
    }

    // If an envelope already inserted the confirmed timestamp by another path, remove
    // only our temporary preview rather than creating a duplicate chat bubble.
    int duplicateIndex = -1;
    for (int i = 0; i < conversation.msgs.size(); ++i) {
        if (i == previewIndex) continue;
        const Message &existing = conversation.msgs[i];
        if (existing.ts() == timestamp && existing.outgoing && existing.authorKey == selfKey) {
            duplicateIndex = i;
            break;
        }
    }

    if (duplicateIndex >= 0) {
        m_convs.removeMessage(pending.conversationKey, pending.temporaryTimestamp, QStringList{selfKey});
    } else {
        m_convs.replaceMessage(pending.conversationKey, pending.temporaryTimestamp, QStringList{selfKey}, confirmed);
        persist(Records::message(pending.conversationKey, confirmed));
    }

    // Sending a message brings an archived conversation back, just like receiving one.
    if (conversation.archived) {
        m_convs.setField(pending.conversationKey, QStringLiteral("archived"), false);
        persist(Records::archive(pending.conversationKey, false, conversation.sigArchived));
    }

    if (echo)
        pendingIt->echoReceived = true; // keep the entry until the corresponding RPC callback
    else
        m_pendingSends.erase(pendingIt);

    if (pending.conversationKey == m_current) {
        if (duplicateIndex < 0 && previewIndex == conversation.msgs.size() - 1)
            m_view->replaceLastMessage(confirmed);
        else
            showConversation(true);
    }
    refreshList();
}

void MainWindow::removePendingPreview(const PendingSend &pending)
{
    if (!m_convs.contains(pending.conversationKey)) return;

    const QString selfKey = accountOfChat(pending.conversationKey);
    const Conversation conversation = m_convs.value(pending.conversationKey);
    for (int i = 0; i < conversation.msgs.size(); ++i) {
        const Message &message = conversation.msgs[i];
        if (message.ts() == pending.temporaryTimestamp && message.outgoing &&
            message.authorKey == selfKey) {
            m_convs.removeMessage(pending.conversationKey, pending.temporaryTimestamp, QStringList{selfKey});
            break;
        }
    }

    if (pending.conversationKey == m_current) showConversation(true);
    refreshList();
}

bool MainWindow::applyReaction(const QString &key, qint64 ts, const QStringList &authors, const QString &reactor,
                               const QString &emoji)
{
    if (!m_convs.contains(key)) return false;
    const Conversation c = m_convs.value(key);
    const int i = findMessage(c, ts, authors);
    if (i < 0) return false;
    const Message m = c.msgs.at(i);
    if (m.deleted) return false; // nothing to react to any more
    if (key != m_current) m_view->invalidateConversation(key);
    if (!m_convs.applyReaction(key, ts, resolvedAuthors(authors), reactor, emoji)) return false;
    persist(Records::reaction(key, m.ts(), effectiveAuthor(c, m), reactor, emoji)); // original ts = stable identity
    if (key == m_current) showConversation(true);
    return true;
}

bool MainWindow::applyPin(const QString &key, qint64 targetTs, const QStringList &authors, const QString &by,
                          qint64 durationSeconds, qint64 pinnedAtMs)
{
    if (!m_convs.contains(key)) return false;
    const Conversation c = m_convs.value(key);
    const int i = findMessage(c, targetTs, authors);
    if (i < 0) return false; // unknown message: the banner needs the message content
    const Message m = c.msgs.at(i);
    if (m.deleted) return false;
    if (key != m_current) m_view->invalidateConversation(key);
    const QString author = effectiveAuthor(c, m);
    // Re-pinning the same message replaces the old pin instead of showing it twice;
    // at most three pins per chat, a fourth replaces the oldest (the core's rule).
    if (!m_convs.pin(key, targetTs, author, by, pinnedAtMs, durationSeconds)) return false;
    persist(Records::pin(key, targetTs, author, by, pinnedAtMs, durationSeconds, false));
    if (key == m_current) showConversation(true);
    return true;
}

void MainWindow::applyUnpin(const QString &key, qint64 targetTs, const QStringList &authors)
{
    if (!m_convs.contains(key)) return;
    const Conversation c = m_convs.value(key);
    // The author keys of a remote pin/unpin message are raw numbers/UUIDs; resolve them
    // through the referenced message the same way reactions do (authorMatches).
    const int mi = findMessage(c, targetTs, authors);
    const QString expected = mi >= 0 ? effectiveAuthor(c, c.msgs[mi]) : QString();
    const bool anyAuthor =
        std::any_of(authors.cbegin(), authors.cend(), [](const QString &a) { return !a.isEmpty(); });
    const auto match = [&expected, &authors, anyAuthor, targetTs](const PinInfo &p) {
        if (p.ts != targetTs) return false;
        if (!expected.isEmpty()) return p.authorKey.isEmpty() || p.authorKey == expected;
        if (anyAuthor) return p.authorKey.isEmpty() || authors.contains(p.authorKey);
        return true;
    };
    if (std::none_of(c.pins.cbegin(), c.pins.cend(), match)) return;
    if (key != m_current) m_view->invalidateConversation(key);
    m_convs.unpin(key, targetTs);
    persist(Records::pin(key, targetTs, QString(), QString(), 0, -1, true));
    if (key == m_current) showConversation(true);
}

// Delete for everyone (ours or the author's): the message turns into a placeholder.
// Authors empty => match by timestamp only.
bool MainWindow::applyDelete(const QString &key, qint64 targetTs, const QStringList &authors)
{
    if (!m_convs.contains(key)) return false;
    const Conversation c = m_convs.value(key);
    const int i = findMessage(c, targetTs, authors);
    if (i < 0) return false;
    const Message original = c.msgs.at(i);
    if (original.deleted) return false; // redelivery
    if (key != m_current) m_view->invalidateConversation(key);
    if (m_editKey == key && m_editTs == original.ts()) cancelEdit();
    // The core turns the message into a placeholder, drops the pins that named it and
    // clears the edit state — the deletion rules live there, not in a local copy.
    if (!m_convs.applyDelete(key, targetTs, resolvedAuthors(authors))) return false;
    const Conversation updated = m_convs.value(key);
    const int deletedAt = findMessage(updated, original.ts(), {});
    const Message placeholder = deletedAt >= 0 ? updated.msgs.at(deletedAt) : original;

    // Rewrite instead of append: the old ciphertext of the message must not stay in the file.
    const int rc = rewriteHistory(Accounts::chatAccountKey(key));
    if (rc != SC_OK) {
        persist(Records::deletion(key, placeholder)); // at least keep the placeholder after a restart
        handleHistoryWriteError(rc);
    }
    if (key == m_current) showConversation(true);
    refreshList();
    return true;
}

bool MainWindow::applyEdit(const QString &key, qint64 targetTs, const QStringList &authors, const QString &text,
                           qint64 newTs, const QList<TextStyleRange> &textStyles,
                           const QList<MentionRange> &mentions)
{
    if (!m_convs.contains(key)) return false;
    const Conversation c = m_convs.value(key);
    const int i = findMessage(c, targetTs, authors);
    if (i < 0) return false;
    const Message m = c.msgs.at(i);
    if (newTs <= m.latestTs()) return false; // already applied / outdated revision
    if (key != m_current) m_view->invalidateConversation(key);
    // The core applies the edit (text, revision count, and it clears the preview that
    // belonged to the old body).
    if (!m_convs.applyEdit(key, targetTs, resolvedAuthors(authors), text, newTs, textStyles, mentions)) return false;
    const Conversation updated = m_convs.value(key);
    const int editedAt = findMessage(updated, m.ts(), {});
    persist(Records::edit(key, editedAt >= 0 ? updated.msgs.at(editedAt) : m));
    if (key == m_current) showConversation(true);
    refreshList();
    return true;
}

void MainWindow::setArchived(const QString &key, bool archived)
{
    if (!m_convs.contains(key) || m_convs.value(key).archived == archived) return;
    m_convs.setField(key, QStringLiteral("archived"), archived);
    persist(Records::archive(key, archived, m_convs.value(key).sigArchived));
    refreshList();
}

void MainWindow::editExpiration(const QString &key)
{
    const auto it = m_convs.constFind(key);
    if (it == m_convs.constEnd()) return;

    const QStringList labels = {tr("Off"), tr("30 seconds"), tr("1 minute"), tr("5 minutes"),
                                tr("1 hour"), tr("6 hours"), tr("12 hours"), tr("1 day"),
                                tr("1 week"), tr("4 weeks")};
    const QList<int> values = {0, 30, 60, 5 * 60, 60 * 60, 6 * 60 * 60, 12 * 60 * 60,
                               24 * 60 * 60, 7 * 24 * 60 * 60, 28 * 24 * 60 * 60};
    const int current = values.indexOf(it->expirationSeconds);
    bool ok = false;
    const QString selected = QInputDialog::getItem(this, tr("Disappearing messages"),
                                                   tr("Timer for %1:").arg(it->title), labels,
                                                   current < 0 ? 0 : current, false, &ok);
    if (ok) setExpiration(key, values.at(labels.indexOf(selected)));
}

void MainWindow::showSafetyNumber(const QString &key)
{
    const auto it = m_convs.constFind(key);
    if (it == m_convs.constEnd() || it->isGroup) return;
    if (!cliForChat(key).isRunning() || Backends::kindOfConversation(key) != Backends::Kind::Signal) return;
    auto *dialog = new SafetyNumberDialog(cliForChat(key), backendLocalId(resolveKey(key)), displayName(key), this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &SafetyNumberDialog::verified, this,
            [this, key](const QString &recipient, const QString &digits) { onSafetyVerified(key, recipient, digits); });
    dialog->show();
}

// ------------------------------------------- Safety number changes

static QString identityRecipient(const SafetyNumber::Identity &id)
{
    return id.number.isEmpty() ? id.uuid : id.number;
}

void MainWindow::loadKnownSafetyNumbers(const QString &accountKey)
{
    const QString account = accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Signal) : accountKey;
    if (account.isEmpty() || m_knownSafetyAccount == account) return;
    m_knownSafetyAccount = account;
    m_knownSafety.clear();
    QSettings settings;
    settings.beginGroup(QStringLiteral("knownSafetyNumbers/") + Accounts::chatLocalKey(account));
    for (const QString &k : settings.childKeys()) m_knownSafety.insert(k, settings.value(k).toString());
    settings.endGroup();
    if (m_knownSafety.isEmpty()) {
        const QString id = accountIdOfKey(account);
        if (!id.isEmpty()) {
            settings.beginGroup(QStringLiteral("knownSafetyNumbers/") + id);
            for (const QString &k : settings.childKeys()) m_knownSafety.insert(k, settings.value(k).toString());
            settings.endGroup();
        }
    }
}

void MainWindow::setKnownSafetyNumber(const QString &convKey, const QString &recipient, const QString &digits)
{
    const QString account = Accounts::chatAccountKey(convKey).isEmpty()
                                ? primaryAccountKey(Backends::Kind::Signal)
                                : Accounts::chatAccountKey(convKey);
    if (recipient.isEmpty() || digits.isEmpty() || account.isEmpty()) return;
    loadKnownSafetyNumbers(account);
    m_knownSafety.insert(recipient, digits);
    QSettings().setValue(QStringLiteral("knownSafetyNumbers/") + Accounts::chatLocalKey(account) +
                             QLatin1Char('/') + recipient, digits);
}

QString MainWindow::conversationForIdentity(const SafetyNumber::Identity &id, const QString &accountKey) const
{
    for (const QString &local : {id.number, id.uuid}) {
        if (local.isEmpty()) continue;
        const QString full = Accounts::chatKey(accountKey, local);
        if (m_convs.contains(full) && !m_convs.value(full).isGroup) return full;
        if (m_convs.contains(local) && !m_convs.value(local).isGroup &&
            (Accounts::chatAccountKey(local).isEmpty() || Accounts::chatAccountKey(local) == accountKey))
            return local;
    }
    return {};
}

void MainWindow::checkIdentities(const QString &convKey, bool force)
{
    const QString accountKey = Accounts::chatAccountKey(convKey).isEmpty()
                                   ? primaryAccountKey(Backends::Kind::Signal)
                                   : Accounts::chatAccountKey(convKey);
    if (accountKey.isEmpty() || !cliForChat(convKey).isRunning()) return;
    loadKnownSafetyNumbers(accountKey);
    const QString ownId = accountIdOfKey(accountKey);
    QJsonObject params;
    if (!convKey.isEmpty()) {
        const auto it = m_convs.constFind(convKey);
        if (it == m_convs.constEnd() || it->isGroup) return;
        const QString recipient = backendLocalId(resolveKey(convKey));
        if (recipient.isEmpty() || recipient == ownId) return;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (!force && now - m_identityCheckedMs.value(convKey) < 20000) return;
        m_identityCheckedMs.insert(convKey, now);
        params[QStringLiteral("number")] = recipient;
    }
    cliForChat(convKey).call(QStringLiteral("listIdentities"), params,
                             [this, force, accountKey](const QJsonValue &res, const QString &err) {
        if (!err.isEmpty()) return;
        handleIdentities(SafetyNumber::parse(res), force, accountKey);
    });
}

void MainWindow::handleIdentities(const QList<SafetyNumber::Identity> &all, bool force, const QString &accountKey)
{
    loadKnownSafetyNumbers(accountKey);
    const QString ownId = accountIdOfKey(accountKey);
    QHash<QString, QList<SafetyNumber::Identity>> byRecipient;
    for (const SafetyNumber::Identity &id : all) {
        const QString recipient = identityRecipient(id);
        if (!recipient.isEmpty() && recipient != ownId && id.uuid != ownId)
            byRecipient[recipient] << id;
    }
    for (auto it = byRecipient.cbegin(); it != byRecipient.cend(); ++it) {
        const int index = SafetyNumber::pick(it.value(), it.key());
        if (index < 0) continue;
        const SafetyNumber::Identity &id = it.value().at(index);
        const QString stored = m_knownSafety.value(it.key());
        const bool changed = SafetyNumber::evaluate(stored, id) == SafetyNumber::Change::Changed;
        if (changed || (force && id.isUntrusted())) {
            const QString convKey = conversationForIdentity(id, accountKey);
            if (!convKey.isEmpty()) flagSafetyChange(convKey, {it.key(), id.digits(), id.isUntrusted()});
        } else if (stored.isEmpty()) {
            setKnownSafetyNumber(Accounts::chatKey(accountKey, it.key()), it.key(), id.digits());
        }
    }
}

void MainWindow::checkSendResults(const QJsonValue &sendResult)
{
    // Messages to several recipients (groups) report failures per recipient, not as an error.
    for (const QJsonValue &rv : sendResult.toObject().value(QStringLiteral("results")).toArray()) {
        const QJsonObject r = rv.toObject();
        if (r.value(QStringLiteral("type")).toString() != QLatin1String("IDENTITY_FAILURE")) continue;
        const QJsonObject address = r.value(QStringLiteral("recipientAddress")).toObject();
        QString who = address.value(QStringLiteral("number")).toString();
        if (who.isEmpty()) who = address.value(QStringLiteral("uuid")).toString();
        who = resolveKey(who);
        checkIdentities(who, true);
    }
}

void MainWindow::flagSafetyChange(const QString &convKey, const SafetyChange &change)
{
    const auto old = m_safetyChanged.constFind(convKey);
    if (old != m_safetyChanged.constEnd() && old->digits == change.digits && old->blocked == change.blocked) return;
    m_safetyChanged.insert(convKey, change);
    if (convKey == m_current)
        updateSafetyBar();
    updateConversationRow(convKey);
}

void MainWindow::dismissSafetyChange(const QString &convKey)
{
    const auto it = m_safetyChanged.constFind(convKey);
    if (it == m_safetyChanged.constEnd()) return;
    setKnownSafetyNumber(convKey, it->recipient, it->digits); // accepted: only a further change warns again
    m_safetyChanged.remove(convKey);
    updateSafetyBar();
    updateConversationRow(convKey);
}

void MainWindow::onSafetyVerified(const QString &convKey, const QString &recipient, const QString &digits)
{
    setKnownSafetyNumber(convKey, recipient, digits);
    if (m_safetyChanged.remove(convKey)) {
        updateSafetyBar();
        updateConversationRow(convKey);
    }
}

void MainWindow::updateSafetyBar()
{
    if (!m_safetyBar) return;
    const auto it = m_safetyChanged.constFind(m_current);
    if (it == m_safetyChanged.constEnd() || !m_convs.contains(m_current) || m_convs.value(m_current).isGroup) {
        m_safetyBar->hide();
        return;
    }
    QString text = tr("Your safety number with %1 has changed. They may have reinstalled Signal or "
                      "switched phones, but it can also mean that someone is intercepting your chat. "
                      "Compare the number with them before you rely on this chat.")
                       .arg(displayName(m_current));
    if (it->blocked) text += QLatin1Char(' ') + tr("Messages cannot be sent until you verify it.");
    m_safetyLabel->setText(text);
    m_safetyBar->show();
}

void MainWindow::setExpiration(const QString &key, int seconds)
{
    const auto it = m_convs.constFind(key);
    if (it == m_convs.constEnd() || seconds < 0) return;
    if (it->isGroup) {
        cliForChat(key).call(QStringLiteral("updateGroup"),
                   {{QStringLiteral("groupId"), backendGroupId(key)}, {QStringLiteral("expiration"), seconds}},
                   [this, key, seconds](const QJsonValue &, const QString &err) {
            if (!err.isEmpty()) {
                return;
            }
            if (!m_convs.contains(key)) return;
            m_convs.setField(key, QStringLiteral("expirationSeconds"), seconds);
            persist(Records::expiration(key, seconds));
        });
    } else {
        cliForChat(key).call(QStringLiteral("updateContact"),
                   {{QStringLiteral("recipient"), backendLocalId(resolveKey(key))}, {QStringLiteral("expiration"), seconds}},
                   [this, key, seconds](const QJsonValue &, const QString &err) {
            if (!err.isEmpty()) {
                return;
            }
            if (!m_convs.contains(key)) return;
            m_convs.setField(key, QStringLiteral("expirationSeconds"), seconds);
            persist(Records::expiration(key, seconds));
        });
    }
}

// ------------------------------------------------------------ List / view

void MainWindow::startIncomingExpirationTimers(const QString &key)
{
    if (!m_convs.contains(key)) return;
    // The core starts the timer of every incoming message that got one while the
    // chat was not being looked at; the records for them are written here.
    for (const Message &message : m_convs.startIncomingExpiration(key, QDateTime::currentMSecsSinceEpoch()))
        persist(Records::expirationUpdate(key, message));
}

void MainWindow::expireMessages()
{
    // The sweep itself is the core's rule (View Once age, disappearing-message
    // timers); the files and the rewrite of the history are this side's.
    const QList<Conversations::Expired> expired = m_convs.expire(QDateTime::currentMSecsSinceEpoch());
    if (expired.isEmpty()) return;
    for (const Conversations::Expired &entry : expired) {
        if (entry.key != m_current) m_view->invalidateConversation(entry.key);
        deleteAttachmentFiles(entry.message.attachments, entry.key); // the backend's stored copies go too (F1)
    }

    // Serialising and encrypting the whole history happens on the history writer thread.
    rewriteHistoryAsync(QString(), [this](int rc) {
        if (rc != SC_OK) handleHistoryWriteError(rc);
    });
    if (m_convs.contains(m_current)) showConversation(true);
    refreshList();
}

// The Note to Self glyph: Signal-blue circle with a white notepad (spiral
// binding on top, ruled lines), like the official Signal Desktop client shows
// for the chat with yourself.
static QPixmap noteToSelfAvatar(int size = 64)
{
    QPixmap out(size, size);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor blue(0x3a, 0x76, 0xf0); // Signal blue

    p.setPen(Qt::NoPen);
    p.setBrush(blue);
    p.drawEllipse(QRectF(0, 0, size, size));

    // The paper: a white rounded sheet in the centre of the circle.
    QRectF paper(size * 0.29, size * 0.26, size * 0.42, size * 0.54);
    p.setBrush(Qt::white);
    p.drawRoundedRect(paper, size * 0.05, size * 0.05);

    // Spiral binding: three rings piercing the top edge of the sheet.
    p.setBrush(Qt::white);
    for (int i = 0; i < 3; ++i) {
        const qreal x = paper.left() + paper.width() * (0.22 + 0.28 * i);
        p.drawEllipse(QPointF(x, paper.top()), size * 0.05, size * 0.05);
    }
    p.setBrush(blue); // the hole of each ring
    for (int i = 0; i < 3; ++i) {
        const qreal x = paper.left() + paper.width() * (0.22 + 0.28 * i);
        p.drawEllipse(QPointF(x, paper.top()), size * 0.018, size * 0.018);
    }

    // Ruled lines, drawn in the same blue as the background.
    p.setPen(QPen(blue, size * 0.035, Qt::SolidLine, Qt::RoundCap));
    for (int i = 0; i < 3; ++i) {
        const qreal y = paper.top() + paper.height() * (0.38 + 0.22 * i);
        p.drawLine(QPointF(paper.left() + paper.width() * 0.16, y),
                   QPointF(paper.right() - paper.width() * 0.16, y));
    }
    return out;
}

void MainWindow::updateConversationRow(const QString &key)
{
    const auto conversation = m_convs.constFind(key);
    if (conversation == m_convs.cend()) return;

    bool found = false;
    for (int i = 0; i < m_list->count(); ++i) {
        QListWidgetItem *item = m_list->item(i);
        if (item->data(Qt::UserRole).toString() != key) continue;

        found = true;
        const Conversation &c = conversation.value();
        QString text;
        if (isNoteToSelf(key) && !m_showArchived) {
            text = (c.muted ? QStringLiteral("🔕 ") : QString()) + c.title;
        } else {
            text = (m_safetyChanged.contains(key) ? QStringLiteral("⚠ ") : QString()) +
                   (c.blocked ? QStringLiteral("🚫 ") : QString()) +
                   (c.muted ? QStringLiteral("🔕 ") : QString()) +
                   (c.isGroup ? QStringLiteral("👥 ") + c.title : c.title);
        }
        if (c.unread > 0) text += QStringLiteral(" (%1)").arg(c.unread);

        item->setText(text);
        QFont font = item->font();
        font.setBold(c.unread > 0);
        item->setFont(font);
        item->setToolTip(c.blocked ? tr("Blocked contact") : QString());
        break;
    }

    // A contact-book hit may become a real chat on first open. It is still stored
    // under "contact:<key>" in the list, so a targeted row update cannot find it.
    if (!found) {
        refreshList();
        return;
    }
    updateTray();
}

// A turned off backend owns no visible chat: its history stays on disk and comes
// back when the backend is turned on again.
static bool backendOfChatIsOn(const QString &key)
{
    const QString account = Accounts::chatAccountKey(key);
    if (!account.isEmpty()) {
        const Accounts::Entry found = [&] {
            for (const Accounts::Entry &e : Accounts::load()) if (e.key == account) return e;
            return Accounts::Entry{};
        }();
        if (!found.key.isEmpty() && !found.enabled) return false;
        const auto backend = backendKind(Accounts::backendOfAccount(account));
        return Backends::enabled(backend) && !Backends::resolve(backend).isEmpty();
    }
    const auto kind = Backends::kindOfConversation(key);
    return Backends::enabled(kind) && !Backends::resolve(kind).isEmpty();
}

void MainWindow::refreshList()
{
    // During the catch-up hundreds of messages arrive within seconds, and every one of them
    // used to rebuild the whole chat list (sort, clear, one item and icon per chat). Rebuild at
    // most a few times per second instead; the end state is the same, endCatchUp() flushes it.
    if (m_catchingUp) {
        if (!m_refreshListTimer.isActive()) m_refreshListTimer.start(250);
        return;
    }
    m_refreshListTimer.stop();
    rebuildList();
}

void MainWindow::scheduleConversationRefresh(const QString &key)
{
    // Every finished thumbnail of the open chat used to re-render the whole chat view.
    m_convRefreshKey = key;
    if (m_convRefreshQueued) return;
    m_convRefreshQueued = true;
    QTimer::singleShot(150, this, [this] {
        m_convRefreshQueued = false;
        if (!m_convRefreshKey.isEmpty() && m_convRefreshKey == m_current) showConversation(true);
    });
}

void MainWindow::rebuildList()
{
    // Note to Self: one per configured Signal account, pinned at the top of the list.
    // Matrix does not offer Note to Self, so it must not create such a chat.
    for (AccountSession *accountSession : sessions()) {
        if (accountSession->backend != QLatin1String("signal")) continue;
        if (!accountSession->enabled) continue;
        if (!backendOfChatIsOn(Accounts::chatKey(accountSession->key, accountSession->accountId))) continue;
        const QString selfKey = Accounts::chatKey(accountSession->key, accountSession->accountId);
        const Conversation self = conv(selfKey, tr("Note to Self"));
        if (self.title != tr("Note to Self")) m_convs.setField(selfKey, QStringLiteral("title"), tr("Note to Self"));
    }

    const QString accountFilter = m_accountFilter ? m_accountFilter->currentData().toString() : QString();
    const auto accountAllowed = [&accountFilter](const QString &key) {
        if (accountFilter.isEmpty()) return true;
        return Accounts::chatAccountKey(key) == accountFilter;
    };

    // Contact search: non-empty filters the chats and shows address book hits at the end.
    const QString needle = m_contactSearch && !m_contactSearch->text().trimmed().isEmpty()
                               ? m_contactSearch->text().trimmed()
                               : QString();
    const auto matchesNeedle = [&needle](const QString &key, const QString &title) {
        const QString local = Accounts::chatLocalKey(key);
        return needle.isEmpty() || title.contains(needle, Qt::CaseInsensitive)
               || (!local.startsWith(QLatin1String("g:")) && local.contains(needle, Qt::CaseInsensitive));
    };

    // The rows below keep pointers to these snapshots, so the list must outlive the
    // loop: `m_convs.all()` copies, and a pointer into a temporary dies with it.
    const QList<Conversation> snapshot = m_convs.all();

    int archivedCount = 0, archivedUnread = 0;
    for (const Conversation &c : snapshot) {
        if (!backendOfChatIsOn(c.key) || !accountAllowed(c.key)) continue;
        if (isHiddenChat(c)) continue;
        if (c.archived) {
            ++archivedCount;
            archivedUnread += c.unread;
        }
    }
    if (m_showArchived && archivedCount == 0) m_showArchived = false; // folder became empty

    // Open message requests: hidden contacts we have received messages from and have not
    // declined or blocked yet.
    int requestCount = 0;
    if (needle.isEmpty()) {
        for (auto it = m_hiddenContacts.constBegin(); it != m_hiddenContacts.constEnd(); ++it) {
            if (!accountAllowed(it.key())) continue;
            const auto convIt = m_convs.constFind(it.key());
            if (convIt != m_convs.constEnd() && convIt->blocked) continue;
            // Signal requests show once a message arrived; an XMPP contact request
            // has no message yet and must still be visible.
            const bool xmppRequest = Backends::kindOfConversation(it.key()) == Backends::Kind::Xmpp;
            if (!m_declined.contains(it.key()) && (convIt != m_convs.constEnd() || xmppRequest))
                ++requestCount;
        }
    }

    QList<const Conversation *> items;
    for (const Conversation &c : snapshot) {
        if (!backendOfChatIsOn(c.key) || !accountAllowed(c.key)) continue;
        if (m_matrixInvites.contains(c.key)) continue; // shown with the invitation rows below
        if (!c.archived && isNoteToSelf(c.key)) continue; // pinned separately below (an archived one lives in the folder)
        if (isHiddenChat(c)) continue;
        if (c.archived == m_showArchived && matchesNeedle(c.key, c.title)) items.append(&c);
    }

    const bool alphabetical = m_appearance.sortAlphabetically;
    std::sort(items.begin(), items.end(), [alphabetical](const Conversation *a, const Conversation *b) {
        const QDateTime ta = a->msgs.isEmpty() ? QDateTime() : QDateTime::fromMSecsSinceEpoch(a->msgs.last().sortTs());
        const QDateTime tb = b->msgs.isEmpty() ? QDateTime() : QDateTime::fromMSecsSinceEpoch(b->msgs.last().sortTs());
        return ConversationOrder::before(a->title, ta, a->key, b->title, tb, b->key, alphabetical);
    });

    // Chat list markers: protocol logos and, only when more than one account of the same
    // messenger is enabled, a color per enabled account for the outline around its rows.
    const QList<Accounts::Entry> accountEntries = Accounts::load();
    QHash<QString, int> backendCounts;
    QHash<QString, int> backendIndexes;
    QHash<QString, QColor> accountColors;
    static const QList<QColor> kAccountPalette = {
        QColor(0xe0, 0x7b, 0x00), QColor(0x16, 0xa0, 0x5d), QColor(0x8e, 0x5b, 0xd8),
        QColor(0xd6, 0x3f, 0x4a), QColor(0x0c, 0x99, 0xa8), QColor(0xc9, 0x3a, 0x8f),
    };
    for (const Accounts::Entry &e : accountEntries)
        if (e.enabled) ++backendCounts[e.backend];
    for (const Accounts::Entry &e : accountEntries) {
        if (!e.enabled) continue;
        const int index = backendIndexes[e.backend]++;
        accountColors.insert(e.key, kAccountPalette.at(index % kAccountPalette.size()));
    }
    QSet<QString> multiAccountBackends;
    for (auto it = backendCounts.constBegin(); it != backendCounts.constEnd(); ++it)
        if (it.value() > 1) multiAccountBackends.insert(it.key());
    if (auto *delegate = dynamic_cast<ChatListDelegate *>(m_list->itemDelegate())) {
        delegate->setPresentation(m_appearance.showProtocolIcons, m_appearance.showAccountColors, accountColors,
                                  multiAccountBackends);
    }
    const auto chatTooltip = [this](const QString &key) {
        const Backends::Kind kind = Backends::kindOfConversation(key);
        QString tip = Backends::name(kind);
        const QString accountKey = Accounts::chatAccountKey(key);
        const QString accountId = accountKey.isEmpty() ? QString() : accountIdOfKey(accountKey);
        if (!accountId.isEmpty()) tip += QStringLiteral(" · ") + accountId;
        return tip;
    };

    QSignalBlocker blocker(m_list);
    m_list->clear();

    auto addSpecial = [this](const QString &text, const QString &key, bool bold) {
        auto *it = new QListWidgetItem(text);
        it->setData(Qt::UserRole, key);
        QFont f = it->font();
        f.setBold(bold);
        f.setItalic(true);
        it->setFont(f);
        m_list->addItem(it);
    };
    if (needle.isEmpty()) { // searching shows the chats and contacts only
        if (!m_showArchived && !m_invitations.isEmpty())
            addSpecial(tr("✉ Group invitations (%1)").arg(m_invitations.size()), kInvitesKey, true);
        if (!m_showArchived && requestCount > 0)
            addSpecial(tr("Message requests (%1)").arg(requestCount), kRequestsKey, true);
        if (m_showArchived)
            addSpecial(tr("← Back to chats"), kBackKey, false);
        else if (archivedCount > 0)
            addSpecial(tr("🗄 Archived chats (%1)").arg(archivedCount) + (archivedUnread > 0 ? QStringLiteral(" ●") : QString()),
                       kFolderKey, archivedUnread > 0);
    }

    QListWidgetItem *toSelect = nullptr;

    // The pinned "Note to Self" rows, directly under the folder rows.
    if (!m_showArchived && needle.isEmpty()) {
        for (const Conversation &snapshotConv : snapshot) {
            if (!isNoteToSelf(snapshotConv.key) || snapshotConv.archived) continue;
            if (!backendOfChatIsOn(snapshotConv.key) || !accountAllowed(snapshotConv.key)) continue;
            const Conversation &self = snapshotConv;
            auto *it = new QListWidgetItem;
            QString text = (self.muted ? QStringLiteral("🔕 ") : QString()) + self.title;
            if (self.unread > 0) {
                text += QStringLiteral(" (%1)").arg(self.unread);
                QFont f = it->font();
                f.setBold(true);
                it->setFont(f);
            }
            it->setText(text);
            it->setData(Qt::UserRole, self.key);
            it->setToolTip(chatTooltip(self.key));
            if (m_appearance.showAvatars) it->setIcon(QIcon(noteToSelfAvatar()));
            m_list->addItem(it);
            if (self.key == m_current) toSelect = it;
        }
    }

    // Open Matrix invitations are chats of their own, directly under Note to Self.
    if (!m_showArchived) {
        QStringList inviteKeys = m_matrixInvites.keys();
        std::sort(inviteKeys.begin(), inviteKeys.end(), [this](const QString &a, const QString &b) {
            const QString ta = m_convs.contains(a) ? m_convs.value(a).title : a;
            const QString tb = m_convs.contains(b) ? m_convs.value(b).title : b;
            const int c = ta.compare(tb, Qt::CaseInsensitive);
            return c != 0 ? c < 0 : a < b;
        });
        for (const QString &key : std::as_const(inviteKeys)) {
            const auto itConv = m_convs.constFind(key);
            if (itConv == m_convs.constEnd()) continue;
            if (!accountAllowed(key)) continue;
            if (!matchesNeedle(key, itConv->title)) continue;
            auto *it = new QListWidgetItem(QStringLiteral("✉ 👥 ") + itConv->title);
            QFont f = it->font();
            f.setBold(true);
            it->setFont(f);
            it->setData(Qt::UserRole, key);
            it->setToolTip(tr("Invitation to a group") + QLatin1Char('\n') + chatTooltip(key));
            if (m_appearance.showAvatars) it->setIcon(avatarIcon(*itConv));
            m_list->addItem(it);
            if (key == m_current) toSelect = it;
        }
    }

    for (const Conversation *c : items) {
        QString text = (m_safetyChanged.contains(c->key) ? QStringLiteral("⚠ ") : QString()) +
                       (c->blocked ? QStringLiteral("🚫 ") : QString()) +
                       (c->muted ? QStringLiteral("🔕 ") : QString()) + (c->isGroup ? QStringLiteral("👥 ") + c->title : c->title);
        auto *it = new QListWidgetItem;
        if (c->unread > 0) {
            text += QStringLiteral(" (%1)").arg(c->unread);
            QFont f = it->font();
            f.setBold(true);
            it->setFont(f);
        }
        it->setText(text);
        it->setData(Qt::UserRole, c->key);
        if (m_appearance.showAvatars) it->setIcon(avatarIcon(*c));
        it->setToolTip(c->blocked ? chatTooltip(c->key) + QLatin1Char('\n') + tr("Blocked contact") : chatTooltip(c->key));
        m_list->addItem(it);
        if (c->key == m_current) toSelect = it;
    }

    // Address book hits without a chat: click to start a conversation with them.
    if (!needle.isEmpty()) {
        QList<QString> hits;
        for (auto it = m_contacts.constBegin(); it != m_contacts.constEnd(); ++it) {
            if (!accountAllowed(it.key())) continue;
            if (m_convs.contains(it.key())) continue; // already shown as a chat row
            if (m_hiddenContacts.contains(it.key())) continue; // only reachable via the requests dialog
            if (matchesNeedle(it.key(), it.value())) hits.append(it.key());
        }
        std::sort(hits.begin(), hits.end(), [this](const QString &a, const QString &b) {
            const int c = m_contacts.value(a).compare(m_contacts.value(b), Qt::CaseInsensitive);
            return c != 0 ? c : a < b;
        });
        for (int i = 0; i < hits.size() && i < 10; ++i) {
            auto *it = new QListWidgetItem(QStringLiteral("👤 ") + m_contacts.value(hits.at(i)));
            it->setData(Qt::UserRole, kContactPrefix + hits.at(i));
            it->setToolTip(hits.at(i));
            m_list->addItem(it);
        }
    }

    if (toSelect) m_list->setCurrentItem(toSelect);
    updateTray();
    fetchMissingAvatars();
}

// ------------------------------------------------------------- Avatars

// Round avatar, cut from the centre of the picture.
static QPixmap roundAvatar(const QImage &img, int size = 64)
{
    QPixmap out(size, size);
    out.fill(Qt::transparent);
    const QImage scaled = img.scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addEllipse(QRectF(0, 0, size, size));
    p.setClipPath(clip);
    p.drawImage((size - scaled.width()) / 2, (size - scaled.height()) / 2, scaled);
    return out;
}

// Coloured circle with the first letter, like the official client shows without a picture.
static QPixmap placeholderAvatar(const QString &key, const QString &title, int size = 64)
{
    QPixmap out(size, size);
    out.fill(Qt::transparent);
    QString letter = QStringLiteral("?");
    for (const QChar ch : title) {
        if (ch.isLetterOrNumber()) {
            letter = QString(ch).toUpper();
            break;
        }
    }
    const int hue = int(qHash(key) % 360);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor::fromHsl(hue, 120, 110));
    p.drawEllipse(QRectF(0, 0, size, size));
    QFont f = p.font();
    f.setPixelSize(size * 11 / 20);
    f.setBold(true);
    p.setFont(f);
    p.setPen(Qt::white);
    p.drawText(QRectF(0, 0, size, size), Qt::AlignCenter, letter);
    return out;
}

QPixmap MainWindow::avatarPixmap(const Conversation &c) const
{
    if (isNoteToSelf(c.key)) return noteToSelfAvatar(); // fixed glyph, never a profile photo
    const auto it = m_avatars.constFind(c.key);
    return it != m_avatars.constEnd() ? *it : placeholderAvatar(c.key, c.title);
}

QIcon MainWindow::avatarIcon(const Conversation &c) const
{
    return QIcon(avatarPixmap(c));
}

// Picture of a member next to a message in a group chat. Called while painting, so it must be
// cheap: a hash lookup, or a cached letter avatar while the picture is still being fetched.
QPixmap MainWindow::memberAvatar(const QString &authorKey, const QString &name)
{
    Q_UNUSED(name) // the stored sender name can be outdated; displayName() knows nicknames
    const QString key = resolveKey(authorKey);
    const auto it = m_avatars.constFind(key);
    if (it != m_avatars.constEnd()) return *it;
    if (!m_memberAvatarKeys.contains(key)) {
        // first sight of this person: ask for the picture, but not from inside a paint event
        m_memberAvatarKeys.insert(key);
        QTimer::singleShot(0, this, [this] { fetchMissingAvatars(); });
    }
    const QString title = displayName(key);
    const QString cacheKey = key + QLatin1Char('\n') + title;
    QPixmap pm = m_placeholderAvatars.value(cacheKey);
    if (pm.isNull()) {
        if (m_placeholderAvatars.size() > 512) m_placeholderAvatars.clear();
        pm = placeholderAvatar(key, title);
        m_placeholderAvatars.insert(cacheKey, pm);
    }
    return pm;
}

void MainWindow::requestMemberAvatar(const QString &authorKey)
{
    const QString key = resolveKey(authorKey);
    if (key.isEmpty() || isNoteToSelf(key) || Accounts::isGroupKey(key)) return;
    m_memberAvatarKeys.insert(key);
    fetchMissingAvatars();
}

// Avatars are needed for the contact list and for notifications (unless those hide the sender).
bool MainWindow::avatarsWanted() const
{
    return m_appearance.showAvatars || (m_notify.notifications && m_notify.content != NotificationSettings::Hidden);
}

void MainWindow::applyAvatarToList(const QString &key)
{
    if (!m_appearance.showAvatars) return;
    const auto cit = m_convs.constFind(key);
    if (cit == m_convs.constEnd()) return;
    for (int row = 0; row < m_list->count(); ++row) {
        QListWidgetItem *item = m_list->item(row);
        if (item->data(Qt::UserRole).toString() == key) {
            item->setIcon(avatarIcon(*cit));
            break;
        }
    }
}

void MainWindow::fetchMissingAvatars()
{
    // Only while connected (otherwise the request would just fail and never be retried).
    // Group members' pictures are needed for the chat view even if the chat list shows no avatars.
    bool anyRunning = m_cli.isRunning() || m_matrixCli.isRunning() || m_ircCli.isRunning() ||
                      m_xmppCli.isRunning() || m_telegramCli.isRunning();
    for (AccountSession *s : sessions()) if (s && s->cli && s->cli->isRunning()) anyRunning = true;
    if (!anyRunning) return;
    const bool listWanted = avatarsWanted();
    if (!listWanted && m_memberAvatarKeys.isEmpty()) return;
    constexpr int kMaxParallel = 4;
    QStringList keys = listWanted ? m_convs.keys() : QStringList();
    for (const QString &memberKey : std::as_const(m_memberAvatarKeys)) // people shown in group chats
        if (!keys.contains(memberKey)) keys.append(memberKey);
    for (const QString &key : std::as_const(keys)) {
        if (m_avatarInFlight >= kMaxParallel) return; // continues when a request finishes
        if (isNoteToSelf(key)) continue; // Note to Self keeps its drawn glyph, nothing to fetch
        if (isPlainTextBackend(Backends::kindOfConversation(key))) continue; // IRC and XMPP have no avatars
        if (m_avatarTried.contains(key) || m_avatarBusy.contains(key)) continue;
        if (!cliForChat(key).isRunning()) continue;
        fetchAvatar(key);
    }
}

void MainWindow::refreshAvatar(const QString &key)
{
    if (isPlainTextBackend(Backends::kindOfConversation(key))) return;
    if (!avatarsWanted() || !cliForChat(key).isRunning()) return;
    if (m_avatarBusy.contains(key)) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - m_avatarFetchedMs.value(key, 0) < 60 * 1000) return; // a burst of messages is one request
    fetchAvatar(key);
}

void MainWindow::fetchAvatar(const QString &key)
{
    const auto cit = m_convs.constFind(key);
    const bool memberOnly = cit == m_convs.constEnd();
    if (memberOnly && !m_memberAvatarKeys.contains(key)) return;
    const bool isGroup = !memberOnly && cit->isGroup;
    m_avatarTried.insert(key);
    m_avatarBusy.insert(key);
    m_avatarFetchedMs.insert(key, QDateTime::currentMSecsSinceEpoch());
    ++m_avatarInFlight;

    const int gen = connectGenOf(Backends::kindOfConversation(key));
    // Apply the result (or give up) and go on with the next conversation.
    auto done = [this, key, gen](const QByteArray &data) {
        if (gen != connectGenOf(Backends::kindOfConversation(key))) return; // reconnect in between
        m_avatarInFlight = qMax(0, m_avatarInFlight - 1);
        m_avatarBusy.remove(key);
        const QImage img = data.isEmpty() ? QImage() : AttachmentUtil::imageFromData(data);
        if (!img.isNull()) {
            const QByteArray digest = QCryptographicHash::hash(data, QCryptographicHash::Md5);
            // Same picture as before: nothing to redraw.
            if (m_avatarDigest.value(key) != digest || !m_avatars.contains(key)) {
                m_avatarDigest.insert(key, digest);
                m_avatars.insert(key, roundAvatar(img));
                applyAvatarToList(key);
                m_view->viewport()->update(); // member avatars in the open group chat
            }
        } else if (m_avatars.contains(key)) {
            // The contact removed the picture: back to the letter placeholder.
            m_avatars.remove(key);
            m_avatarDigest.remove(key);
            applyAvatarToList(key);
            m_view->viewport()->update();
        }
        fetchMissingAvatars();
    };
    auto dataOf = [](const QJsonValue &res) {
        return QByteArray::fromBase64(res.toObject().value(QStringLiteral("data")).toString().toLatin1());
    };

    if (isGroup) {
        cliForChat(key).call(QStringLiteral("getAvatar"), {{QStringLiteral("groupId"), backendGroupId(key)}},
                   [done, dataOf](const QJsonValue &res, const QString &err) { done(err.isEmpty() ? dataOf(res) : QByteArray()); });
        return;
    }
    // Contact avatar first (set in the address book), then the person's own profile picture.
    cliForChat(key).call(QStringLiteral("getAvatar"), {{QStringLiteral("contact"), backendLocalId(key)}},
               [this, key, done, dataOf](const QJsonValue &res, const QString &err) {
                   const QByteArray data = err.isEmpty() ? dataOf(res) : QByteArray();
                   if (!data.isEmpty()) {
                       done(data);
                       return;
                   }
                   cliForChat(key).call(QStringLiteral("getAvatar"), {{QStringLiteral("profile"), backendLocalId(key)}},
                              [done, dataOf](const QJsonValue &res2, const QString &err2) {
                                  done(err2.isEmpty() ? dataOf(res2) : QByteArray());
                              });
               });
}

// Ctrl+Up / Ctrl+Down. The "Archived chats" and "Back" entries are skipped, and
// the list does not wrap around.
void MainWindow::stepConversation(int delta)
{
    QList<QListWidgetItem *> rows;
    int current = -1;
    for (int row = 0; row < m_list->count(); ++row) {
        QListWidgetItem *item = m_list->item(row);
        const QString key = item->data(Qt::UserRole).toString();
        if (isSpecialKey(key)) continue;
        if (item == m_list->currentItem()) current = int(rows.size());
        rows.append(item);
    }
    const int target = ConversationOrder::step(current, int(rows.size()), delta);
    if (target >= 0) m_list->setCurrentItem(rows[target]);
}

void MainWindow::onSelectionChanged(QListWidgetItem *item)
{
    if (!item) return;
    const QString key = item->data(Qt::UserRole).toString();
    if (isSpecialKey(key)) return; // handled on click
    openConversation(key);
}

void MainWindow::saveDraft(const QString &key)
{
    if (key.isEmpty()) return;
    Draft d;
    d.text = m_input->text();
    d.richText = m_input->richText();
    d.mentions = m_input->mentionRanges();
    d.cursor = m_input->textCursor().position();
    d.reply = m_replyQuote;
    d.files = m_pendingFiles;
    d.gifAnalyticsUrl = m_pendingGifAnalyticsUrl;
    d.viewOnce = m_viewOnceBtn && m_viewOnceBtn->isChecked();
    if (d.text.isEmpty() && !d.reply.valid && d.files.isEmpty() && !d.viewOnce)
        m_drafts.remove(key);
    else
        m_drafts.insert(key, d);
}

void MainWindow::loadDraft(const QString &key)
{
    const Draft d = m_drafts.take(key); // the composer owns it while the chat is open
    m_loadingDraft = true;
    if (!d.richText.isEmpty()) m_input->setRichText(d.richText);
    else m_input->setText(d.text);
    m_loadingDraft = false;
    for (const MentionRange &mention : d.mentions)
        m_input->applyMentionFormat(mention.start, mention.length, mention.uuid);
    m_input->setCursorPosition(d.cursor);
    m_replyQuote = d.reply;
    m_pendingFiles = d.files;
    m_pendingGifAnalyticsUrl = d.gifAnalyticsUrl;
    if (m_viewOnceBtn) m_viewOnceBtn->setChecked(d.viewOnce);
    updateReplyBar();
    updateAttachBar();
}

void MainWindow::switchConversation(const QString &key)
{
    if (key == m_current) return;
    // A running recording stays with the chat it was made in (it ends up in that chat's draft).
    if (m_recorder && m_recorder->isRecording()) stopVoiceRecording(false);
    stopLocalTyping();
    cancelEdit(); // an edit in progress is dropped and the text typed before it comes back
    saveDraft(m_current);
    m_current = key;
    loadDraft(key);
    updateRecordingUi();
}

void MainWindow::openConversation(const QString &key)
{
    if (!m_convs.contains(key)) return;
    // Both backends and several accounts can run at once, so the window follows the chat:
    // its account decides who "we" are, the version, the connection state and feature checks.
    const Backends::Kind kind = Backends::kindOfConversation(key);
    AccountSession *chatSession = sessionForConversation(key);
    const bool backendChanged = kind != m_backend;
    if (backendChanged) {
        m_backend = kind;
        Backends::setActive(kind);
        refreshAccountsMenu();
        syncSettingsDialog();
    }
    if (chatSession) {
        const bool running = chatSession->connected && chatSession->cli && chatSession->cli->isRunning();
        m_version = chatSession->version;
        m_backendVersion = chatSession->backendVersion;
        m_backendBuild = chatSession->backendBuild;
        if (!chatSession->accountId.isEmpty()) {
            m_convs.setAccount(chatSession->accountId);
            m_view->setSelfKey(Accounts::chatKey(chatSession->key, chatSession->accountId));
        }
        setConnected(running);
    } else if (backendChanged) {
        setConnected(cliFor(kind).isRunning());
    }
    switchConversation(key); // stashes the old chat's draft, restores this chat's draft
    m_convs.setField(m_current, QStringLiteral("unread"), 0);
    showConversation();
    updateConversationRow(key);
    m_notifier->close(key); // the notification for this chat is obsolete now

    // These operations may walk large histories or issue backend requests. Let the new
    // conversation paint first; none of them is needed to display the selected chat.
    QTimer::singleShot(0, this, [this, key] {
        flushPendingReadReceipts(key);
        startIncomingExpirationTimers(key);
        checkIdentities(key);
        loadTelegramHistory(key);
    });
    focusComposer();
}

// Telegram keeps the message history on the server. Fetch the newest messages once
// per connection and add them silently to the local history, like a synchronized start.
void MainWindow::loadTelegramHistory(const QString &key)
{
    if (Backends::kindOfConversation(key) != Backends::Kind::Telegram) return;
    if (m_telegramHistoryLoaded.contains(key)) return;
    AccountSession *s = sessionForConversation(key);
    if (!s || !s->cli || !s->cli->isRunning()) return;
    const QString accountKey = Accounts::chatAccountKey(key);
    if (m_telegramFullyImported.contains(accountKey)) return;
    m_telegramHistoryLoaded.insert(key);
    QJsonObject params;
    if (Accounts::isGroupKey(key)) params[QStringLiteral("groupId")] = backendGroupId(key);
    else params[QStringLiteral("recipient")] = backendLocalId(key);
    params[QStringLiteral("limit")] = 50;
    s->cli->call(QStringLiteral("getHistory"), params,
                 [this, key, accountKey](const QJsonValue &res, const QString &err) {
        if (!err.isEmpty()) {
            m_telegramHistoryLoaded.remove(key);
            qWarning() << "[corvus] cannot load Telegram chat history:" << err;
            return;
        }
        const QJsonArray messages = res.toObject().value(QStringLiteral("messages")).toArray();
        for (const QJsonValue &v : messages) {
            if (v.isObject()) onHistoryEnvelope(v.toObject(), accountKey);
        }
        if (!messages.isEmpty()) {
            refreshList();
            if (m_current == key) showConversation(true);
        }
    });
}

void MainWindow::focusComposer()
{
    // openConversation() normally runs from inside the chat list's mouse-press
    // handler (currentItemChanged), right after the list took the focus and while
    // refreshList() is rebuilding it. Focus set at that point can leave the text
    // field half focused: the caret blinks but key presses go nowhere until the
    // next click. So set it once the click has been handled, and if the field
    // already counts as focused, force a clean FocusOut/FocusIn so the caret and
    // the input method are in sync again.
    QTimer::singleShot(0, this, [this] {
        if (!m_input || !m_input->isEnabled() || !m_input->isVisible()) return;
        if (isActiveWindow() && QApplication::focusWidget() == m_input) m_input->clearFocus();
        m_input->setFocus(Qt::OtherFocusReason);
    });
}

void MainWindow::showConversation(bool keepScroll)
{
    if (!m_convs.contains(m_current)) {
        m_title->setText(tr("No conversation selected"));
        m_view->setContextActions(false, false, false);
        m_view->clearView();
        updateTypingIndicator();
        updateSafetyBar();
        updateMatrixInviteBar();
        updateMemberList();
        updateMessageSearch();
        return;
    }
    const Conversation &c = m_convs.value(m_current);
    m_title->setText(c.title);
    const Backends::Kind chatKind = Backends::kindOfConversation(m_current);
    m_view->setPlainTextChat(isPlainTextBackend(chatKind));
    m_view->setContextActions(supportsReactions(), !isPlainTextBackend(chatKind), supportsEdits());
    m_view->setReadReceiptsEnabled(m_notify.readReceipts);
    m_view->setDeliveryStatusVisible(m_notify.showDeliveryStatus);
    updateTypingIndicator();
    updateSafetyBar();
    updateMatrixInviteBar();
    updateMemberList();
    m_view->showMessages(c.msgs, keepScroll, m_current, c.isGroup, activePins(m_current));
    updateMessageSearch();
    updateAudioPlaybackView();
}

void MainWindow::toggleMemberList()
{
    m_memberListVisible = !m_memberListVisible;
    updateMemberList();
}

void MainWindow::updateMemberList()
{
    if (!m_memberToggle || !m_memberPanel || !m_memberList) return;
    const bool isGroup = m_convs.contains(m_current) && m_convs.value(m_current).isGroup;
    m_memberToggle->setVisible(isGroup);
    m_memberToggle->setChecked(isGroup && m_memberListVisible);
    if (!isGroup || !m_memberListVisible) {
        m_memberPanel->hide();
        return;
    }
    m_memberList->clear();
    const QString selfKey = selfKeyForChat(m_current);
    QString selfName;
    if (!selfKey.isEmpty()) {
        selfName = m_profileNames.value(selfKey).trimmed();
        if (selfName.isEmpty() && isPlainTextBackend(Backends::kindOfConversation(m_current))
            && Backends::kindOfConversation(m_current) != Backends::Kind::Telegram) {
            const QString account = Accounts::chatAccountKey(m_current);
            selfName = accountIdOfKey(account).section(QLatin1Char('@'), 0, 0).trimmed();
        }
        if (selfName.isEmpty()) selfName = displayName(selfKey).trimmed();
    }
    if (!selfName.isEmpty()) {
        auto *selfItem = new QListWidgetItem(selfName, m_memberList);
        selfItem->setData(Qt::UserRole, selfKey);
    }
    QList<QPair<QString, QString>> others; // display name, chat key
    for (const QString &memberKey : m_groupMembers.value(m_current)) {
        if (!selfKey.isEmpty() && resolveKey(memberKey) == selfKey) continue;
        const QString name = displayName(memberKey).trimmed();
        if (!name.isEmpty()) others.append({name, memberKey});
    }
    std::sort(others.begin(), others.end(), [](const auto &a, const auto &b) {
        return a.first.compare(b.first, Qt::CaseInsensitive) < 0;
    });
    for (const auto &entry : others) {
        auto *item = new QListWidgetItem(entry.first, m_memberList);
        item->setData(Qt::UserRole, entry.second);
    }
    m_memberPanel->show();
}

void MainWindow::showMemberListMenu(const QPoint &pos)
{
    if (!m_memberList) return;
    QListWidgetItem *item = m_memberList->itemAt(pos);
    if (!item) return;
    const QString memberKey = item->data(Qt::UserRole).toString();
    if (memberKey.isEmpty()) return;
    const QString selfKey = selfKeyForChat(m_current);
    const bool isSelf = !selfKey.isEmpty()
                        && (memberKey == selfKey || resolveKey(memberKey) == selfKey);
    const bool isIrc = Backends::kindOfConversation(memberKey) == Backends::Kind::Irc
                       || Backends::kindOfConversation(m_current) == Backends::Kind::Irc;
    QMenu menu(this);
    if (!isSelf) {
        QAction *openChat = menu.addAction(tr("Open chat"));
        connect(openChat, &QAction::triggered, this, [this, memberKey] { openMentionChat(memberKey); });
        if (!Accounts::isGroupKey(memberKey) &&
            supportsContactProfile(Backends::kindOfConversation(memberKey))) {
            QAction *profile = menu.addAction(tr("View profile …"));
            connect(profile, &QAction::triggered, this, [this, memberKey] { showContactProfile(memberKey); });
        }
    }
    if (isIrc) {
        QString nick = item->text().trimmed();
        if (nick.isEmpty()) {
            const QString local = backendLocalId(memberKey);
            nick = local.startsWith(QLatin1String("irc:")) ? local.mid(4) : local;
        }
        if (!nick.isEmpty()) {
            QAction *whois = menu.addAction(tr("WHOIS"));
            connect(whois, &QAction::triggered, this, [this, nick] {
                SignalCli &client = cliForChat(m_current);
                if (!client.isRunning()) {
                    showIrcText(this, tr("WHOIS %1").arg(nick),
                                tr("IRC is not connected. Check the account in the Accounts menu."), true);
                    return;
                }
                client.call(QStringLiteral("whois"), {{QStringLiteral("nick"), nick}},
                            [this, nick](const QJsonValue &res, const QString &err) {
                    if (!err.isEmpty()) {
                        showIrcText(this, tr("WHOIS %1").arg(nick),
                                    tr("Could not query %1: %2").arg(nick, err), true);
                        return;
                    }
                    QStringList lines;
                    for (const QJsonValue &value : res.toObject().value(QStringLiteral("lines")).toArray())
                        lines << value.toString();
                    if (lines.isEmpty()) lines << tr("No information available.");
                    QString shown = res.toObject().value(QStringLiteral("nick")).toString();
                    if (shown.isEmpty()) shown = nick;
                    showIrcText(this, tr("WHOIS %1").arg(shown), lines.join(QLatin1Char('\n')), false);
                });
            });
        }
    }
    if (!menu.isEmpty()) menu.exec(m_memberList->viewport()->mapToGlobal(pos));
}

void MainWindow::openMessageSearch()
{
    m_searchBar->show();
    m_searchEdit->setFocus();
    m_searchEdit->selectAll();
    updateMessageSearch(true);
}

void MainWindow::closeMessageSearch()
{
    m_searchBar->hide();
    m_searchEdit->clear();
    m_input->setFocus();
}

// The chat search field is hidden by default. The File menu entry ("Search chats …",
// Ctrl+K) is a switch: the first press reveals the field and focuses it, the next
// hides and resets it — the same as Esc. The menu text follows the state.
void MainWindow::showContactSearch()
{
    m_contactSearch->setVisible(true);
    m_contactSearch->setFocus(Qt::OtherFocusReason);
    m_contactSearch->selectAll();
    if (m_contactSearchAction)
        m_contactSearchAction->setText(tr("Hide chat search")); // the next Ctrl+K hides it again
}

// Esc or the menu entry again: reset the filter and hide the field, so the list goes
// back to showing every chat and the special rows (requests, pinned).
void MainWindow::hideContactSearch()
{
    if (!m_contactSearch->text().isEmpty())
        m_contactSearch->clear(); // textChanged -> refreshList(): nothing filtered anymore
    m_contactSearch->setVisible(false);
    m_list->setFocus();
    if (m_contactSearchAction)
        m_contactSearchAction->setText(tr("Search chats …"));
}

// The File menu entry and its Ctrl+K shortcut toggle the field instead of only
// revealing it, so repeating the hotkey is enough to put the list back as it was.
void MainWindow::toggleContactSearch()
{
    if (m_contactSearch->isVisible())
        hideContactSearch();
    else
        showContactSearch();
}

void MainWindow::updateMessageSearch(bool selectFirst)
{
    const int oldPosition = m_searchPosition;
    m_searchResults.clear();
    const QString needle = m_searchEdit->text().trimmed();
    const auto conversation = m_convs.constFind(m_current);
    if (!needle.isEmpty() && conversation != m_convs.cend()) {
        const QList<Message> &messages = conversation->msgs;
        for (int i = 0; i < messages.size(); ++i) {
            const Message &message = messages.at(i);
            QString searchable = message.sender + QLatin1Char('\n') + message.text +
                                 QLatin1Char('\n') + message.quote.text;
            for (const Attachment &attachment : message.attachments)
                searchable += QLatin1Char('\n') + attachment.filename;
            if (searchable.contains(needle, Qt::CaseInsensitive)) m_searchResults.append(i);
        }
    }

    if (m_searchResults.isEmpty()) {
        m_searchPosition = -1;
        m_searchCount->setText(needle.isEmpty() ? QString() : QStringLiteral("0 / 0"));
        return;
    }
    m_searchPosition = selectFirst || oldPosition < 0
                           ? 0
                           : qMin(oldPosition, m_searchResults.size() - 1);
    m_searchCount->setText(tr("%1 / %2").arg(m_searchPosition + 1).arg(m_searchResults.size()));
    if (selectFirst) m_view->scrollToMessage(m_searchResults.at(m_searchPosition));
}

void MainWindow::navigateMessageSearch(bool backwards)
{
    if (m_searchResults.isEmpty()) return;
    const int count = m_searchResults.size();
    m_searchPosition = (m_searchPosition + (backwards ? count - 1 : 1)) % count;
    m_searchCount->setText(tr("%1 / %2").arg(m_searchPosition + 1).arg(count));
    m_view->scrollToMessage(m_searchResults.at(m_searchPosition));
}

void MainWindow::updateReplyBar()
{
    if (!m_replyQuote.valid) {
        m_replyBar->hide();
        return;
    }
    QString text = m_replyQuote.text.isEmpty() ? tr("[attachment]") : m_replyQuote.text;
    text.replace(QLatin1Char('\n'), QLatin1Char(' '));
    if (text.size() > 120) text = text.left(120) + QStringLiteral("…");
    m_replyLabel->setText(tr("↩ Replying to %1: %2").arg(displayName(m_replyQuote.authorKey), text));
    m_replyBar->show();
}

void MainWindow::hideMentionSuggestions()
{
    if (m_mentionPopup) m_mentionPopup->hide();
    if (m_mentionList) m_mentionList->clear();
    m_mentionStart = -1;
    m_mentionEnd = -1;
}

void MainWindow::updateMentionSuggestions()
{
    if (!m_input || !m_mentionPopup || !m_mentionList || m_current.isEmpty() ||
        !m_convs.contains(m_current) || !m_convs.value(m_current).isGroup ||
        !m_editKey.isEmpty() || !m_input->isEnabled()) {
        hideMentionSuggestions();
        return;
    }

    const QString text = m_input->text();
    const int cursor = m_input->textCursor().position();
    if (cursor <= 0 || cursor > text.size()) {
        hideMentionSuggestions();
        return;
    }
    const int at = text.lastIndexOf(QLatin1Char('@'), cursor - 1);
    if (at < 0 || (at > 0 && (text.at(at - 1).isLetterOrNumber() || text.at(at - 1) == QLatin1Char('_')))) {
        hideMentionSuggestions();
        return;
    }
    const QString query = text.mid(at + 1, cursor - at - 1);
    if (query.contains(QRegularExpression(QStringLiteral("\\s"))) || query.contains(QLatin1Char('@')) ||
        query.contains(QLatin1Char('\n')) || query.size() > 48) {
        hideMentionSuggestions();
        return;
    }

    struct Candidate { QString id; QString name; };
    QList<Candidate> candidates;
    const QString selfKey = selfKeyForChat(m_current);
    for (const QString &id : m_groupMembers.value(m_current)) {
        if (id.isEmpty() || isNoteToSelf(id) || id == selfKey || resolveKey(id) == selfKey) continue;
        QString name = memberName(id).trimmed();
        if (name.isEmpty()) name = id;
        if (!query.isEmpty() && !name.contains(query, Qt::CaseInsensitive) &&
            !id.contains(query, Qt::CaseInsensitive)) continue;
        candidates.append({id, name});
    }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate &a, const Candidate &b) {
        return a.name.localeAwareCompare(b.name) < 0;
    });
    if (candidates.isEmpty()) {
        hideMentionSuggestions();
        return;
    }

    m_mentionStart = at;
    m_mentionEnd = cursor;
    m_mentionList->clear();
    const int limit = qMin(8, candidates.size());
    for (int i = 0; i < limit; ++i) {
        auto *item = new QListWidgetItem(candidates.at(i).name, m_mentionList);
        item->setSizeHint(QSize(0, 40));
        const QString avatarKey = resolveKey(candidates.at(i).id);
        const auto avatarConversation = m_convs.constFind(avatarKey);
        const QPixmap avatar = avatarConversation != m_convs.constEnd()
                                   ? avatarPixmap(*avatarConversation)
                                   : placeholderAvatar(candidates.at(i).id, candidates.at(i).name);
        item->setIcon(QIcon(avatar));
        item->setData(Qt::UserRole, candidates.at(i).id);
        item->setData(Qt::UserRole + 1, candidates.at(i).name);
        item->setToolTip(candidates.at(i).id);
    }
    m_mentionList->setCurrentRow(0);
    // Size the popup to the number of suggestions instead of QListWidget's
    // default sizeHint, which reserves space for several empty rows. Keep at
    // most five rows visible; larger result sets scroll inside the list.
    const int visibleRows = qMin(limit, 5);
    m_mentionList->setFixedHeight(visibleRows * 40);
    m_mentionPopup->adjustSize();
    // Anchor the suggestions to the whole composer field, not the current caret.
    // This keeps the list directly above the input as in Signal Desktop, even when
    // the user is typing on a later line in the multi-line editor.
    const int popupHeight = qMin(240, m_mentionPopup->sizeHint().height());
    m_mentionPopup->resize(m_input->width(), popupHeight);
    // Keep the popup as a child of the conversation panel and position it in
    // that panel's coordinate system. Top-level Qt::Tool windows can be placed
    // by the window manager (notably under Wayland), which may ignore move() and
    // leave the popup in the middle of the screen.
    QWidget *panel = m_mentionPopup->parentWidget();
    const QPoint inputTopLeft = m_input->mapTo(panel, QPoint(0, 0));
    const int availableHeight = qMax(0, inputTopLeft.y() - 4);
    const int finalHeight = qMin(popupHeight, availableHeight);
    m_mentionPopup->resize(m_input->width(), finalHeight);
    m_mentionPopup->move(inputTopLeft.x(), inputTopLeft.y() - finalHeight - 4);
    m_mentionPopup->show();
    m_mentionPopup->raise();
}

void MainWindow::acceptMention(QListWidgetItem *item)
{
    if (!item || !m_input || m_mentionStart < 0 || m_mentionEnd < m_mentionStart) {
        hideMentionSuggestions();
        return;
    }
    const QString id = item->data(Qt::UserRole).toString();
    const QString name = item->data(Qt::UserRole + 1).toString();
    const int start = m_mentionStart;
    const int end = m_mentionEnd;
    m_input->insertMention(start, end, id, name);
    hideMentionSuggestions();
    m_input->setFocus(Qt::OtherFocusReason);
    updateAttachBar();
    updateDraftLinkPreview();
    updateLocalTypingState();
}

void MainWindow::updateAttachBar()
{
    const bool plainText = isPlainTextBackend(Backends::kindOfConversation(m_current));
    const bool canAttach = supportsAttachments(Backends::kindOfConversation(m_current));
    bool imageEligible = !plainText && m_pendingFiles.size() == 1 && m_editKey.isEmpty() && m_voiceFiles.isEmpty();
    if (imageEligible) {
        const QString path = m_pendingFiles.first();
        const QString mime = AttachmentUtil::mimeTypeForFile(path);
        imageEligible = mime.startsWith(QLatin1String("image/"), Qt::CaseInsensitive) &&
                        QFileInfo(path).suffix().compare(QLatin1String("gif"), Qt::CaseInsensitive) != 0 &&
                        !m_voiceFiles.contains(QFileInfo(path).absoluteFilePath());
    }
    const QVersionNumber viewOnceVersion(0, 13, 18);
    const QVersionNumber cliVersion = QVersionNumber::fromString(m_version);
    const bool cliSupportsViewOnce = !cliVersion.isNull() && cliVersion >= viewOnceVersion;
    if (m_viewOnceBtn) {
        // View Once is a contextual composer action: keep it out of the toolbar unless
        // exactly one eligible static image is staged for sending.
        m_viewOnceBtn->setVisible(imageEligible);
        const bool composerEligible = imageEligible && cliSupportsViewOnce && m_composerConnected &&
                                      !m_replyQuote.valid && m_input->text().trimmed().isEmpty();
        // Do not leave the mode checked-but-disabled when the user adds a caption, starts
        // replying, changes the attachment, or disconnects. Otherwise the next send would be
        // rejected while the only way to clear the mode is to undo that unrelated edit.
        if (m_viewOnceBtn->isChecked() && !composerEligible)
            m_viewOnceBtn->setChecked(false);
        m_viewOnceBtn->setEnabled(composerEligible);
        m_viewOnceBtn->setToolTip(cliSupportsViewOnce
            ? tr("Send one photo that can be viewed once (one image, no caption)")
            : tr("View Once requires a newer corvus-cli"));
    }
    if (!canAttach || m_pendingFiles.isEmpty()) {
        m_attachBar->hide();
        return;
    }
    QStringList names;
    for (const QString &f : std::as_const(m_pendingFiles)) {
        const auto voice = m_voiceFiles.constFind(QFileInfo(f).absoluteFilePath());
        names << (voice == m_voiceFiles.constEnd()
                      ? QFileInfo(f).fileName()
                      : tr("Voice message (%1)").arg(VoiceRecording::durationText(voice.value())));
    }
    m_attachLabel->setText(QStringLiteral("📎 ") + names.join(QStringLiteral(", ")));

    // small preview of the first image, so it is obvious that the paste worked
    m_attachThumb->hide();
    for (const QString &f : std::as_const(m_pendingFiles)) {
        if (!AttachmentUtil::mimeTypeForFile(f).startsWith(QLatin1String("image/"))) continue;
        const QImage img = AttachmentUtil::loadImage(f);
        if (img.isNull()) continue;
        m_attachThumb->setPixmap(QPixmap::fromImage(img.scaled(44, 44, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        m_attachThumb->show();
        break;
    }
    m_attachBar->show();
}


void MainWindow::refreshLinkPreviewBar()
{
    if (!m_linkPreviewBar) return;
    if (isPlainTextBackend(Backends::kindOfConversation(m_current)) ||
        !m_appearance.generateLinkPreviews || !m_draftLinkPreview.isValid() ||
        m_draftLinkPreview.url == m_dismissedPreviewUrl) {
        m_linkPreviewBar->hide();
        return;
    }
    m_linkPreviewTitleLabel->setText(m_draftLinkPreview.title);
    m_linkPreviewDescriptionLabel->setText(m_draftLinkPreview.description);
    m_linkPreviewDescriptionLabel->setVisible(!m_draftLinkPreview.description.isEmpty());
    m_linkPreviewUrlLabel->setText(QUrl(m_draftLinkPreview.url).host());
    if (!m_draftLinkPreview.imageThumb.isEmpty()) {
        const QImage img = QImage::fromData(m_draftLinkPreview.imageThumb);
        m_linkPreviewImageLabel->setPixmap(img.isNull() ? QPixmap() : QPixmap::fromImage(
            img.scaled(m_linkPreviewImageLabel->size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation)));
        m_linkPreviewImageLabel->setText(QString());
    } else {
        m_linkPreviewImageLabel->setPixmap(QPixmap());
        m_linkPreviewImageLabel->setText(QStringLiteral("↗"));
    }
    m_linkPreviewBar->show();
}

void MainWindow::updateDraftLinkPreview()
{
    if (!m_input) return;
    const QString rawText = m_input->text();
    const QString url = firstHttpsLink(rawText);

    if (m_sendAfterLinkPreview && rawText != m_pendingPreviewSendText) {
        m_sendAfterLinkPreview = false;
        m_pendingPreviewSendText.clear();
    }

    if (isPlainTextBackend(Backends::kindOfConversation(m_current)) ||
        !m_appearance.generateLinkPreviews || !m_editKey.isEmpty() || url.isEmpty()) {
        ++m_linkPreviewGeneration;
        if (m_linkPreviewReply) { m_linkPreviewReply->abort(); m_linkPreviewReply = nullptr; }
        if (m_linkPreviewImageReply) { m_linkPreviewImageReply->abort(); m_linkPreviewImageReply = nullptr; }
        m_linkPreviewLoading = false;
        m_previewRequestedUrl.clear();
        m_previewRequestedText.clear();
        m_draftLinkPreview = LinkPreview();
        if (url.isEmpty()) m_dismissedPreviewUrl.clear();
        refreshLinkPreviewBar();
        if (m_sendAfterLinkPreview) finishPendingLinkPreviewSend();
        return;
    }

    if (url != m_dismissedPreviewUrl && m_draftLinkPreview.isValid() && m_draftLinkPreview.url == url) {
        refreshLinkPreviewBar();
        return;
    }
    if (url == m_dismissedPreviewUrl) {
        refreshLinkPreviewBar();
        return;
    }
    if (url == m_previewRequestedUrl &&
        (m_linkPreviewLoading || m_draftLinkPreview.isValid() || !m_previewRequestedText.isEmpty())) return;

    ++m_linkPreviewGeneration;
    if (m_linkPreviewReply) { m_linkPreviewReply->abort(); m_linkPreviewReply = nullptr; }
    if (m_linkPreviewImageReply) { m_linkPreviewImageReply->abort(); m_linkPreviewImageReply = nullptr; }
    m_draftLinkPreview = LinkPreview();
    m_previewRequestedUrl = url;
    m_previewRequestedText = rawText;
    m_linkPreviewLoading = true;
    refreshLinkPreviewBar();

    const QUrl parsed(url, QUrl::StrictMode);
    if (!safeHttpsPreviewUrl(parsed)) {
        m_linkPreviewLoading = false;
        finishPendingLinkPreviewSend();
        return;
    }
    // The name check passed; now make sure the name does not resolve into the
    // local network before anything is fetched (see requestPreviewUrlResolved).
    requestPreviewUrlResolved(url, 0, m_linkPreviewGeneration, false, {});
}

// Resolves the host of a preview URL and only starts the fetch when every address
// is public (see isPublicPreviewAddress). The lookup runs asynchronously so slow
// DNS never blocks the GUI; a result for a superseded preview (generation changed)
// is dropped. Everything else about the fetch keeps the established behaviour.
void MainWindow::requestPreviewUrlResolved(const QString &url, int redirects, quint64 generation,
                                           bool image, const QString &previewUrl)
{
    const QUrl parsed(url, QUrl::StrictMode);
    if (generation != m_linkPreviewGeneration || !safeHttpsPreviewUrl(parsed)) {
        if (generation == m_linkPreviewGeneration) {
            if (!image) m_draftLinkPreview = LinkPreview();
            m_linkPreviewLoading = false;
            refreshLinkPreviewBar();
            finishPendingLinkPreviewSend();
        }
        return;
    }
    QHostInfo::lookupHost(parsed.host(), this,
                          [this, url, redirects, generation, image, previewUrl](const QHostInfo &info) {
        if (generation != m_linkPreviewGeneration) return;
        const bool safe = info.error() == QHostInfo::NoError && !info.addresses().isEmpty() &&
                          std::all_of(info.addresses().cbegin(), info.addresses().cend(), isPublicPreviewAddress);
        if (!safe) {
            if (!image) m_draftLinkPreview = LinkPreview();
            m_linkPreviewLoading = false;
            refreshLinkPreviewBar();
            finishPendingLinkPreviewSend();
            return;
        }
        if (image)
            requestLinkPreviewImage(url, previewUrl, redirects, generation);
        else
            requestLinkPreviewPage(url, redirects, generation);
    });
}

void MainWindow::requestLinkPreviewPage(const QString &url, int redirects, quint64 generation)
{
    const QUrl parsed(url, QUrl::StrictMode);
    if (generation != m_linkPreviewGeneration || !safeHttpsPreviewUrl(parsed)) {
        if (generation == m_linkPreviewGeneration) {
            m_linkPreviewLoading = false;
            finishPendingLinkPreviewSend();
        }
        return;
    }

    QNetworkRequest request(parsed);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(10000);
    request.setRawHeader(QByteArrayLiteral("User-Agent"), QByteArrayLiteral("Corvus/0.2.0 (link preview)"));
    request.setRawHeader(QByteArrayLiteral("Accept"), QByteArrayLiteral("text/html,application/xhtml+xml"));
    QNetworkReply *reply = m_nam.get(request);
    m_linkPreviewReply = reply;
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64 total) {
        constexpr qint64 maxPageBytes = 1024 * 1024;
        if (received > maxPageBytes || total > maxPageBytes) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, url, redirects, generation] {
        const QUrl redirect = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
        const QNetworkReply::NetworkError networkError = reply->error();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString()
                                        .section(QLatin1Char(';'), 0, 0).trimmed().toLower();
        const QByteArray html = reply->readAll();
        if (m_linkPreviewReply == reply) m_linkPreviewReply = nullptr;
        reply->deleteLater();
        if (generation != m_linkPreviewGeneration) return;

        if (redirect.isValid()) {
            const QUrl next = QUrl(url).resolved(redirect);
            if (redirects < 5 && safeHttpsPreviewUrl(next)) {
                requestPreviewUrlResolved(next.toString(QUrl::FullyEncoded), redirects + 1, generation, false, {});
                return;
            }
            m_linkPreviewLoading = false;
            m_draftLinkPreview = LinkPreview();
            refreshLinkPreviewBar();
            finishPendingLinkPreviewSend();
            return;
        }

        if (networkError != QNetworkReply::NoError || (status != 0 && (status < 200 || status >= 300)) ||
            (contentType != QLatin1String("text/html") && contentType != QLatin1String("application/xhtml+xml")) ||
            html.isEmpty() || html.size() > 1024 * 1024) {
            m_linkPreviewLoading = false;
            m_draftLinkPreview = LinkPreview();
            refreshLinkPreviewBar();
            finishPendingLinkPreviewSend();
            return;
        }

        LinkPreview preview;
        preview.url = m_previewRequestedUrl;
        preview.title = htmlMetaValue(html, {QStringLiteral("og:title"), QStringLiteral("twitter:title")});
        if (preview.title.isEmpty()) preview.title = htmlTitleValue(html);
        preview.description = htmlMetaValue(html, {QStringLiteral("og:description"), QStringLiteral("description"),
                                                   QStringLiteral("twitter:description")});
        preview.description = preview.description.left(280);
        const QString imageValue = htmlMetaValue(html, {QStringLiteral("og:image"), QStringLiteral("og:image:url"),
                                                        QStringLiteral("twitter:image")});
        preview.title = preview.title.left(240).trimmed();
        if (!preview.title.isEmpty()) m_draftLinkPreview = preview;
        else m_draftLinkPreview = LinkPreview();
        refreshLinkPreviewBar();

        if (m_draftLinkPreview.isValid() && !imageValue.isEmpty()) {
            const QUrl imageUrl = QUrl(url).resolved(QUrl(imageValue, QUrl::StrictMode));
            if (safeHttpsPreviewUrl(imageUrl)) {
                // If the user presses Send while metadata is loading, wait for the image too
                // so it can be included in the signal-cli preview payload.
                m_linkPreviewLoading = true;
                requestPreviewUrlResolved(imageUrl.toString(QUrl::FullyEncoded), 0, generation, true,
                                          m_draftLinkPreview.url);
                return;
            }
        }
        m_linkPreviewLoading = false;
        finishPendingLinkPreviewSend();
    });
}

void MainWindow::requestLinkPreviewImage(const QString &url, const QString &previewUrl, int redirects, quint64 generation)
{
    const QUrl parsed(url, QUrl::StrictMode);
    if (generation != m_linkPreviewGeneration || !safeHttpsPreviewUrl(parsed) ||
        m_draftLinkPreview.url != previewUrl) return;

    QNetworkRequest request(parsed);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(10000);
    request.setRawHeader(QByteArrayLiteral("User-Agent"), QByteArrayLiteral("Corvus/0.2.0 (link preview)"));
    request.setRawHeader(QByteArrayLiteral("Accept"), QByteArrayLiteral("image/png,image/jpeg,image/webp,image/gif"));
    QNetworkReply *reply = m_nam.get(request);
    m_linkPreviewImageReply = reply;
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64 total) {
        constexpr qint64 maxImageBytes = 5 * 1024 * 1024;
        if (received > maxImageBytes || total > maxImageBytes) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, url, previewUrl, redirects, generation] {
        const QUrl redirect = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
        const QNetworkReply::NetworkError networkError = reply->error();
        const QString contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString()
                                        .section(QLatin1Char(';'), 0, 0).trimmed().toLower();
        const QByteArray data = reply->readAll();
        if (m_linkPreviewImageReply == reply) m_linkPreviewImageReply = nullptr;
        reply->deleteLater();
        if (generation != m_linkPreviewGeneration) return;

        if (redirect.isValid()) {
            const QUrl next = QUrl(url).resolved(redirect);
            if (redirects < 5 && safeHttpsPreviewUrl(next)) {
                requestPreviewUrlResolved(next.toString(QUrl::FullyEncoded), redirects + 1, generation, true, previewUrl);
                return;
            }
            m_linkPreviewLoading = false;
            refreshLinkPreviewBar();
            finishPendingLinkPreviewSend();
            return;
        }
        const QString suffix = previewImageSuffix(contentType);
        if (networkError != QNetworkReply::NoError || suffix.isEmpty() || data.isEmpty() || data.size() > 5 * 1024 * 1024 ||
            m_draftLinkPreview.url != previewUrl) {
            m_linkPreviewLoading = false;
            refreshLinkPreviewBar();
            finishPendingLinkPreviewSend();
            return;
        }
        const QImage image = AttachmentUtil::imageFromData(data);
        if (image.isNull()) {
            m_linkPreviewLoading = false;
            refreshLinkPreviewBar();
            finishPendingLinkPreviewSend();
            return;
        }

        const QString path = m_tmp.path() + QStringLiteral("/link-preview-") +
                             QUuid::createUuid().toString(QUuid::WithoutBraces) + QLatin1Char('.') + suffix;
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) {
            file.close();
            QFile::remove(path);
            m_linkPreviewLoading = false;
            refreshLinkPreviewBar();
            finishPendingLinkPreviewSend();
            return;
        }
        file.close();
        m_draftLinkPreview.imagePath = path;
        m_draftLinkPreview.imageThumb = AttachmentUtil::makeThumbnail(image);
        if (m_draftLinkPreview.imageThumb.isEmpty()) m_draftLinkPreview.imageThumb = data;
        m_linkPreviewLoading = false;
        refreshLinkPreviewBar();
        finishPendingLinkPreviewSend();
    });
}

void MainWindow::fetchLinkPreviewThumbnail(const QString &key, qint64 ts, const QString &author, int attempt)
{
    auto conversationIt = m_convs.find(key);
    if (conversationIt == m_convs.end()) return;
    const int mi = findMessage(conversationIt.value(), ts, QStringList{author});
    if (mi < 0) return;
    const Message &message = conversationIt.value().msgs[mi];
    const LinkPreview lp = message.linkPreview;
    if (!lp.isValid() || lp.imageId.isEmpty() || !lp.imageThumb.isEmpty() || lp.imageSize > kMaxThumbSource) return;
    const QString token = QStringLiteral("lp|%1|%2|%3").arg(key).arg(ts).arg(author);
    if (m_thumbPending.contains(token)) return;
    m_thumbPending.insert(token);
    QJsonObject params{{QStringLiteral("id"), lp.imageId}};
    addRecipient(params, conversationIt.value());
    enqueueThumbCall(key, QStringLiteral("getAttachment"), params,
               [this, key, ts, author, attempt, token, previewUrl = lp.url](const QJsonValue &res, const QString &err) {
        m_thumbPending.remove(token);
        if (!err.isEmpty()) {
            if (attempt < 3)
                QTimer::singleShot(2000 * (attempt + 1), this,
                                   [this, key, ts, author, attempt] { fetchLinkPreviewThumbnail(key, ts, author, attempt + 1); });
            return;
        }
        const QJsonObject object = res.toObject();
        QString encoded = object.value(QStringLiteral("data")).toString();
        if (encoded.isEmpty()) encoded = object.value(QStringLiteral("base64")).toString();
        if (encoded.isEmpty() && res.isString()) encoded = res.toString();
        decodeThumbnailAsync(encoded, [this, key, ts, author, previewUrl](const DecodedThumb &d) {
        if (!d.ok) return;
        if (!m_convs.contains(key)) return;
        const Conversation conversation = m_convs.value(key);
        const int i = findMessage(conversation, ts, QStringList{author});
        if (i < 0 || conversation.msgs[i].linkPreview.url != previewUrl) return;
        Message m = conversation.msgs[i];
        if (key != m_current) m_view->invalidateConversation(key);
        m.linkPreview.imageThumb = d.thumb;
        if (m.linkPreview.imageThumb.isEmpty()) m.linkPreview.imageThumb = d.raw;
        if (!m_convs.replaceMessage(key, ts, QStringList{author}, m)) return;
        persist(Records::linkPreviewUpdate(key, m));
        if (key == m_current) scheduleConversationRefresh(key);
        });
    });
}

// Contact cards: load the small avatar image behind the card (like the attachment
// thumbnails) whenever its attachment id is known and the bytes are not cached yet.
void MainWindow::fetchContactAvatar(const QString &key, qint64 ts, const QString &author, int attempt)
{
    auto conversationIt = m_convs.find(key);
    if (conversationIt == m_convs.end()) return;
    const int mi = findMessage(conversationIt.value(), ts, QStringList{author});
    if (mi < 0) return;
    const Message &m = conversationIt.value().msgs[mi];
    if (!m.hasContact || m.contactAvatarId.isEmpty() || !m.contactAvatar.isEmpty()) return;
    const QString token = QStringLiteral("cc|%1|%2|%3").arg(key).arg(ts).arg(author);
    if (m_thumbPending.contains(token)) return;
    m_thumbPending.insert(token);
    QJsonObject params{{QStringLiteral("id"), m.contactAvatarId}};
    addRecipient(params, conversationIt.value());
    cliForChat(key).call(QStringLiteral("getAttachment"), params,
               [this, key, ts, author, attempt, token](const QJsonValue &res, const QString &err) {
        m_thumbPending.remove(token);
        if (!err.isEmpty()) {
            if (attempt < 3)
                QTimer::singleShot(2000 * (attempt + 1), this,
                                   [this, key, ts, author, attempt] { fetchContactAvatar(key, ts, author, attempt + 1); });
            return;
        }
        const QJsonObject object = res.toObject();
        QString encoded = object.value(QStringLiteral("data")).toString();
        if (encoded.isEmpty()) encoded = object.value(QStringLiteral("base64")).toString();
        if (encoded.isEmpty() && res.isString()) encoded = res.toString();
        const QByteArray data = QByteArray::fromBase64(encoded.toLatin1());
        const QImage image = AttachmentUtil::imageFromData(data);
        if (image.isNull()) return;
        if (!m_convs.contains(key)) return;
        const Conversation conversation = m_convs.value(key);
        const int i = findMessage(conversation, ts, QStringList{author});
        if (i < 0 || !conversation.msgs[i].hasContact) return;
        Message m = conversation.msgs[i];
        if (key != m_current) m_view->invalidateConversation(key);
        m.contactAvatar = QString::fromLatin1(AttachmentUtil::makeThumbnail(image).toBase64());
        if (!m_convs.replaceMessage(key, ts, QStringList{author}, m)) return;
        if (key == m_current) scheduleConversationRefresh(key);
    });
}

void MainWindow::finishPendingLinkPreviewSend()
{
    if (!m_sendAfterLinkPreview) return;
    const QString text = m_pendingPreviewSendText;
    m_sendAfterLinkPreview = false;
    m_pendingPreviewSendText.clear();
    QTimer::singleShot(0, this, [this, text] {
        if (m_input && m_input->text() == text) sendMessage();
    });
}

void MainWindow::addPendingFiles(const QStringList &files)
{
    const auto kind = Backends::kindOfConversation(m_current);
    if (kind == Backends::Kind::Irc) {
        QMessageBox::information(this, Backends::name(kind),
                                 tr("Attachments are not supported in IRC chats."));
        return;
    }
    const qint64 limit = kind == Backends::Kind::Xmpp ? 50LL * 1024 * 1024 : kMaxAttachment;
    for (const QString &f : files) {
        const QFileInfo fi(f);
        if (!fi.isFile() || !fi.isReadable()) continue;
        if (fi.size() > limit) {
            QMessageBox::warning(this, tr("Attach files"),
                                 kind == Backends::Kind::Xmpp
                                     ? tr("“%1” is larger than 50 MB, the limit for XMPP attachments.").arg(fi.fileName())
                                     : tr("“%1” is larger than 100 MB, the limit for %2 attachments.")
                                           .arg(fi.fileName(), Backends::name(kind)));
            continue;
        }
        if (!m_pendingFiles.contains(fi.absoluteFilePath())) m_pendingFiles << fi.absoluteFilePath();
    }
    updateAttachBar();
    m_input->setFocus();
}

namespace {
#ifdef HAVE_QT_DBUS
// The portal MIME payload is the opaque key returned by StartTransfer().
// RetrieveFiles() exports the sender's documents into the receiving app's
// document-portal view and returns paths that are readable inside this sandbox.
static QStringList retrievePortalFileTransfer(const QMimeData *md, QString *error)
{
    if (!md || !md->hasFormat(QString::fromLatin1(kPortalFileTransferMime))) return {};

    QByteArray token = md->data(QString::fromLatin1(kPortalFileTransferMime));
    while (!token.isEmpty() && (token.endsWith('\0') || token.endsWith('\r') || token.endsWith('\n')))
        token.chop(1);
    token = token.trimmed();
    const QString key = QString::fromUtf8(token);
    if (key.isEmpty() || key.contains(QChar::Null)) {
        if (error) *error = QObject::tr("The desktop portal supplied an invalid file-transfer token.");
        return {};
    }

    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        if (error) *error = QObject::tr("The session D-Bus is not available.");
        return {};
    }

    QDBusInterface portal(QStringLiteral("org.freedesktop.portal.Documents"),
                           QStringLiteral("/org/freedesktop/portal/documents"),
                           QStringLiteral("org.freedesktop.portal.FileTransfer"), bus);
    const QDBusReply<QStringList> reply =
        portal.call(QStringLiteral("RetrieveFiles"), key, QVariantMap{});
    if (!reply.isValid()) {
        if (error) *error = reply.error().message();
        return {};
    }
    return reply.value();
}
#endif
} // namespace

bool MainWindow::attachFromMimeData(const QMimeData *md)
{
    if (!md) return false;

    // Prefer the portal token when offered. Unlike text/uri-list, it does not
    // expose a host path: RetrieveFiles() returns paths exported for this app.
    QString portalError;
    QStringList files;
#ifdef HAVE_QT_DBUS
    if (md->hasFormat(QString::fromLatin1(kPortalFileTransferMime)))
        files = retrievePortalFileTransfer(md, &portalError);
#endif

    // Standard file URLs remain supported for files already visible in the sandbox
    // (and on desktops which do not implement the File Transfer portal).
    if (files.isEmpty()) {
        for (const QUrl &u : md->urls())
            if (u.isLocalFile()) files << u.toLocalFile();
    }
    if (!files.isEmpty()) {
        addPendingFiles(files);
        return true;
    }
    // Raw image data (e.g. a screenshot copied to the clipboard). If there is
    // real text as well (e.g. copied from a document), the text wins.
    if (md->hasImage() && md->text().trimmed().isEmpty()) {
        const QImage img = qvariant_cast<QImage>(md->imageData());
        if (img.isNull() || !m_tmp.isValid()) return false;
        static int counter = 0;
        const QString path = m_tmp.path() + QStringLiteral("/pasted-%1-%2.png")
                                 .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")))
                                 .arg(++counter);
        if (!img.save(path, "PNG")) {
            return false;
        }
        addPendingFiles({path});
        return true;
    }
    return false;
}

void MainWindow::newConversation(const QString &accountKey)
{
    AccountSession *s = session(accountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Signal) : accountKey);
    const QString owner = s ? s->key : accountKey;
    bool ok = false;
    const QString recipient = QInputDialog::getText(this, tr("New conversation"),
                                                 tr("Phone number or Signal username (e.g. username.1234):"),
                                                 QLineEdit::Normal, QString(), &ok)
                               .trimmed();
    if (!ok || recipient.isEmpty()) return;
    const QString key = owner.isEmpty() ? recipient : Accounts::chatKey(owner, recipient);
    const QString contactName = m_contactNames.value(key);
    const Conversation c = conv(key, contactName.isEmpty() ? recipient : contactName);
    if (c.archived) setArchived(key, false);
    m_showArchived = false;
    openConversation(key);
    refreshList();
}

// ------------------------------------------------------ Receive / send

void MainWindow::onEnvelope(const QJsonObject &env)
{
    const QString accountKey = primaryAccountKey(Backends::Kind::Signal);
    if (!accountKey.isEmpty()) {
        onEnvelopeFrom(accountKey, env);
        return;
    }
    onEnvelopeNow(env, QString());
}

void MainWindow::onEnvelopeFrom(const QString &accountKey, const QJsonObject &env)
{
    AccountSession *s = session(accountKey);
    // Matrix and IRC deliver their envelopes live; only Signal has a phone backlog to stage.
    if (s && s->backend != QLatin1String("signal")) {
        onEnvelopeNow(env, accountKey);
        return;
    }
    if (m_catchingUp) {
        int pending = 0;
        for (AccountSession *other : sessions()) if (other->cli) pending += other->cli->pendingBacklog();
        if (QDateTime::currentMSecsSinceEpoch() - m_connectedAtMs > 60 * 1000 && pending == 0 &&
            stagedCount() == 0)
            endCatchUp();
        else m_catchUpTimer.start(kCatchUpIdleMs);
        if (stageEnvelope(env, accountKey)) return;
    }
    onEnvelopeNow(env, accountKey);
}

void MainWindow::updateBacklogTitle()
{
    int pendingBacklog = 0;
    for (AccountSession *s : sessions()) if (s->cli) pendingBacklog += s->cli->pendingBacklog();
    const int pending = pendingBacklog + stagedCount();
    // Only a real backlog is shown: single messages and receipts must not make the title flicker.
    constexpr int kShowFrom = 20;
    if (pending >= kShowFrom) m_backlogShown = true;
    else if (pending == 0) m_backlogShown = false;
    setWindowTitle(m_backlogShown && pending > 0 ? tr("Corvus – receiving messages (%1)").arg(pending)
                                                 : QStringLiteral("Corvus"));
}

bool MainWindow::stageEnvelope(const QJsonObject &env, const QString &accountKey)
{
    const ParsedEnvelope pe = parseEnvelope(env);
    if (pe.kind == ParsedEnvelope::None) return true; // nothing to do, as before
    if (pe.kind == ParsedEnvelope::Typing) return false; // short-lived: handled right away

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_arrivalClock == 0) {
        // Arrival stamps must lie after everything that is in the history already.
        qint64 newest = 0;
        for (auto it = m_convs.constBegin(); it != m_convs.constEnd(); ++it)
            if (!it->msgs.isEmpty()) newest = std::max(newest, it->msgs.last().sortTs());
        m_arrivalClock = std::max(now, newest + 1);
    }
    m_arrivalClock = std::max(m_arrivalClock + 1, now);
    if (stagedCount() == 0) m_stageFirstMs = now;
    m_stageLastMs = now;

    const bool group = !pe.groupId.isEmpty();
    StagedEnvelope staged;
    staged.env = env;
    staged.accountKey = accountKey;
    auto qid = [accountKey](const QString &id) { return id.isEmpty() ? id : Accounts::chatKey(accountKey, id); };
    staged.key = group ? Accounts::chatKey(accountKey, QStringLiteral("g:") + pe.groupId)
                       : resolveKey(qid(pe.outgoing ? pe.destination : pe.src));
    staged.arrivalMs = m_arrivalClock;
    if (pe.kind == ParsedEnvelope::Message_ && !pe.untrustedIdentity) {
        m_stagedMessages.append(std::move(staged));
        m_stageSortDirty = true;
    } else {
        m_stagedOther.append(std::move(staged));
    }

    if (!m_stageRunning) {
        // Wait until the arrival has quieted down (the backlog is mostly through), so that
        // "newest first" has something to choose from; but not for longer than kStageMaxWaitMs.
        const bool waitedLongEnough = now - m_stageFirstMs >= kStageMaxWaitMs;
        if (waitedLongEnough) m_stageRunning = true;
        m_stageTimer.start(waitedLongEnough ? 0 : kStageQuietMs);
    }
    return true;
}

void MainWindow::processStaged()
{
    // A slice of work, then back to the event loop: painting, typing and opening chats go first.
    constexpr qint64 kSliceMs = 10;
    constexpr int kPauseMs = 6;
    static bool running = false;
    if (running) return;
    running = true;
    struct Reset {
        ~Reset() { running = false; }
    } reset;
    m_stageRunning = true;

    QElapsedTimer slice;
    slice.start();
    if (!m_stagedMessages.isEmpty()) {
        if (m_stageSortDirty || m_stageSortedFor != m_current) {
            const QString current = m_current;
            std::stable_sort(m_stagedMessages.begin(), m_stagedMessages.end(),
                             [&current](const StagedEnvelope &a, const StagedEnvelope &b) {
                                 const bool ac = a.key == current;
                                 const bool bc = b.key == current;
                                 if (ac != bc) return ac; // the open chat first
                                 return a.arrivalMs > b.arrivalMs; // newest first
                             });
            m_stageSortDirty = false;
            m_stageSortedFor = current;
        }
        while (!m_stagedMessages.isEmpty() && slice.elapsed() < kSliceMs) {
            const StagedEnvelope s = m_stagedMessages.takeFirst();
            m_envArrivalMs = s.arrivalMs;
            onEnvelopeNow(s.env, s.accountKey);
            m_envArrivalMs = 0;
        }
    } else if (!m_stagedOther.isEmpty()) {
        // Reactions, edits, deletes, receipts ... refer to messages: only now, in original
        // order, and once nothing more is arriving.
        int pendingBacklog = 0;
        for (AccountSession *sess : sessions()) if (sess->cli) pendingBacklog += sess->cli->pendingBacklog();
        const bool arrivalQuiet = QDateTime::currentMSecsSinceEpoch() - m_stageLastMs >= kStageOtherQuietMs &&
                                  pendingBacklog == 0;
        if (!arrivalQuiet) {
            updateBacklogTitle();
            m_stageTimer.start(250);
            return;
        }
        while (!m_stagedOther.isEmpty() && slice.elapsed() < kSliceMs) {
            const StagedEnvelope s = m_stagedOther.takeFirst();
            m_envArrivalMs = s.arrivalMs;
            onEnvelopeNow(s.env, s.accountKey);
            m_envArrivalMs = 0;
        }
    }
    updateBacklogTitle();
    if (stagedCount() > 0) m_stageTimer.start(kPauseMs);
    else m_stageRunning = false;
}

void MainWindow::flushStaged()
{
    for (AccountSession *s : sessions())
        if (s->cli) s->cli->flushBacklog(); // what was read from the backend is staged first
    m_stageTimer.stop();
    static bool flushing = false;
    if (flushing) return;
    flushing = true;
    struct Reset {
        ~Reset() { flushing = false; }
    } reset;
    const QString current = m_current;
    std::stable_sort(m_stagedMessages.begin(), m_stagedMessages.end(),
                     [&current](const StagedEnvelope &a, const StagedEnvelope &b) {
                         const bool ac = a.key == current;
                         const bool bc = b.key == current;
                         if (ac != bc) return ac;
                         return a.arrivalMs > b.arrivalMs;
                     });
    while (!m_stagedMessages.isEmpty()) {
        const StagedEnvelope s = m_stagedMessages.takeFirst();
        m_envArrivalMs = s.arrivalMs;
        onEnvelopeNow(s.env, s.accountKey);
        m_envArrivalMs = 0;
    }
    while (!m_stagedOther.isEmpty()) {
        const StagedEnvelope s = m_stagedOther.takeFirst();
        m_envArrivalMs = s.arrivalMs;
        onEnvelopeNow(s.env, s.accountKey);
        m_envArrivalMs = 0;
    }
    m_stageRunning = false;
    updateBacklogTitle();
}

void MainWindow::onEnvelopeNow(const QJsonObject &env, const QString &accountKey)
{
    ParsedEnvelope pe = parseEnvelope(env);
    if (pe.kind == ParsedEnvelope::None) return;

    QString owner = accountKey;
    if (!session(owner)) owner = activeAccountKey();
    if (owner.isEmpty()) return;
    auto qid = [owner](const QString &id) {
        if (id.isEmpty()) return id;
        return Accounts::isChatKey(id) ? id : Accounts::chatKey(owner, id);
    };
    pe.src = qid(pe.src);
    pe.srcUuid = qid(pe.srcUuid);
    pe.destination = qid(pe.destination);
    pe.targetNumber = qid(pe.targetNumber);
    pe.targetUuid = qid(pe.targetUuid);
    pe.msg.authorKey = qid(pe.msg.authorKey);
    if (pe.msg.quote.valid) pe.msg.quote.authorKey = qid(pe.msg.quote.authorKey);
    pe.msg.contactNumber = qid(pe.msg.contactNumber);
    pe.msg.contactUuid = qid(pe.msg.contactUuid);
    for (MentionRange &mention : pe.msg.mentions) mention.uuid = qid(mention.uuid);

    const bool group = !pe.groupId.isEmpty();
    const QString srcKey = resolveKey(pe.src);
    if (!pe.outgoing && !pe.srcName.isEmpty()) {
        // The sender's profile name also labels @mentions of this person in other messages.
        m_profileNames.insert(srcKey, pe.srcName);
        if (!pe.src.isEmpty()) m_profileNames.insert(pe.src, pe.srcName);
        if (!pe.srcUuid.isEmpty()) m_profileNames.insert(pe.srcUuid, pe.srcName);
    }
    const QString key = group ? Accounts::chatKey(owner, QStringLiteral("g:") + pe.groupId)
                              : (pe.outgoing ? resolveKey(pe.destination) : srcKey);
    const QString me = selfKeyForChat(key);
    if (key.isEmpty()) return;

    // corvus-cli saw an identity key it could not verify (L6): the same warning bar a
    // changed safety number shows, until the contact is verified or the bar dismissed.
    if (pe.untrustedIdentity && !pe.outgoing && pe.kind == ParsedEnvelope::Message_) {
        flagSafetyChange(key, {key, QString(), true});
    }

    // Like signal-cli: messages from blocked contacts are dropped entirely — no chat entry,
    // no notification. Our own outgoing messages are unaffected (the phone may not have blocked).
    if (!pe.outgoing) {
        const auto blockedIt = m_convs.find(key);
        if (!group && blockedIt != m_convs.end() && blockedIt->blocked) return;
        // In a group the sender is a member: their messages (and receipts/typing state)
        // are dropped too when that member is blocked. The block state of a member lives
        // in their direct conversation; without one there is nothing to check.
        const auto senderIt = m_convs.find(srcKey);
        if (senderIt != m_convs.end() && !senderIt->isGroup && senderIt->blocked) return;
    }

    // A dataMessage straight from our own number is a note to ourselves: like the official
    // client we treat it as our own send (no unread badge, no notification for it).
    if (!pe.outgoing && !group && isNoteToSelf(srcKey)) pe.outgoing = true;

    if (pe.kind == ParsedEnvelope::Receipt) {
        // Delivery receipts are always accepted. Read receipts are not processed at all when
        // the local privacy option is disabled; do not mislabel them as delivery receipts.
        if (pe.readReceipt && !m_notify.readReceipts) return;
        const int status = pe.readReceipt ? 2 : (pe.deliveryReceipt ? 1 : 0);
        if (status <= 0) return;
        const qint64 receiptTime = pe.receiptTimeMs > 0 ? pe.receiptTimeMs : QDateTime::currentMSecsSinceEpoch();
        for (qint64 timestamp : std::as_const(pe.receiptTimestamps))
            applyReceipt(key, timestamp, status, srcKey, receiptTime);
        return;
    }

    if (pe.kind == ParsedEnvelope::Typing) {
        if (!m_notify.typingIndicators || srcKey.isEmpty()) return;
        applyTyping(key, srcKey, pe.typingStarted);
        return;
    }

    if (pe.kind == ParsedEnvelope::ExpirationUpdate) {
        if (m_convs.contains(key) && m_convs.value(key).expirationSeconds != pe.expirationSeconds) {
            m_convs.setField(key, QStringLiteral("expirationSeconds"), pe.expirationSeconds);
            persist(Records::expiration(key, pe.expirationSeconds));
        }
        return;
    }

    if (pe.kind == ParsedEnvelope::Reaction) {
        // The reaction's group id sits in the same dataMessage; groupId was not parsed for reactions.
        const QString gid = env.value(QStringLiteral("dataMessage")).toObject().value(QStringLiteral("groupInfo")).toObject()
                                .value(QStringLiteral("groupId")).toString();
        const QString rkey = !gid.isEmpty() ? Accounts::chatKey(owner, QStringLiteral("g:") + gid) : key;
        const QString reactor = pe.outgoing ? me : srcKey;
        applyReaction(rkey, pe.targetTs, {pe.targetNumber, pe.targetUuid}, reactor, pe.remove ? QString() : pe.emoji);
        return;
    }

    if (pe.kind == ParsedEnvelope::Pin || pe.kind == ParsedEnvelope::Unpin) {
        // Same shape as a reaction: an empty dataMessage that references another message.
        const QString gid = env.value(QStringLiteral("dataMessage")).toObject().value(QStringLiteral("groupInfo")).toObject()
                                .value(QStringLiteral("groupId")).toString();
        const QString pkey = !gid.isEmpty() ? Accounts::chatKey(owner, QStringLiteral("g:") + gid) : key;
        const QString by = pe.outgoing ? me : srcKey;
        if (pe.kind == ParsedEnvelope::Pin)
            applyPin(pkey, pe.targetTs, {pe.targetNumber, pe.targetUuid}, by, pe.pinDurationSeconds,
                     QDateTime::currentMSecsSinceEpoch());
        else
            applyUnpin(pkey, pe.targetTs, {pe.targetNumber, pe.targetUuid});
        return;
    }

    if (pe.kind == ParsedEnvelope::PollVote || pe.kind == ParsedEnvelope::PollTerminate) {
        // Same shape as a reaction: an empty dataMessage that references the poll message.
        const QString gid = env.value(QStringLiteral("dataMessage")).toObject().value(QStringLiteral("groupInfo")).toObject()
                                .value(QStringLiteral("groupId")).toString();
        const QString pkey = !gid.isEmpty() ? Accounts::chatKey(owner, QStringLiteral("g:") + gid) : key;
        if (pe.kind == ParsedEnvelope::PollVote) {
            const QString voter = pe.outgoing ? me : srcKey;
            const qint64 voteTs = env.value(QStringLiteral("timestamp")).toVariant().toLongLong();
            applyPollVote(pkey, pe.targetTs, {pe.targetNumber, pe.targetUuid}, voter, pe.pollOptionIndexes,
                          pe.pollVoteCount, voteTs > 0 ? voteTs : QDateTime::currentMSecsSinceEpoch());
        } else {
            // Only the author can end a poll; anything else is dropped.
            const QString author = pe.outgoing ? me : srcKey;
            applyPollTerminate(pkey, pe.targetTs, {author});
        }
        return;
    }

    if (pe.kind == ParsedEnvelope::Delete) {
        // Only the author can delete a message for everyone (the phone or the other side).
        const QString author = pe.outgoing ? me : srcKey;
        applyDelete(key, pe.targetTs, {author});
        return;
    }

    if (pe.kind == ParsedEnvelope::Edit) {
        // Like the official clients: an edit is only applied to a known message written by the
        // same author. Anything else (unknown target, someone else's message) is dropped.
        const QString author = pe.outgoing ? me : srcKey;
        applyEdit(key, pe.targetTs, {author}, pe.msg.text, pe.msg.ts(), pe.msg.textStyles, pe.msg.mentions);
        return;
    }

    Message m = pe.msg;
    // Receiving a message from someone is a definitive end to their typing state,
    // even if their STOPPED typing event was delayed or lost.
    if (!pe.outgoing) applyTyping(key, srcKey, false);
    m.outgoing = pe.outgoing;
    m.authorKey = pe.outgoing ? me : srcKey;
    if (m.outgoing && m.expiresInSeconds > 0) m.expirationStartMs = m.ts();
    if (m.viewOnce) {
        // Signal View Once messages contain only the photo: never surface a caption or quote,
        // including if a non-conformant sender included one. The sender also cannot reopen the
        // media on this device, so discard the own-device attachment reference immediately.
        m.text.clear();
        m.textStyles.clear();
        m.mentions.clear();
        m.quote = Quote();
        m.linkPreview = LinkPreview();
        if (m.outgoing) m.attachments.clear();
    }
    if (m.quote.valid) m.quote.authorKey = resolveKey(m.quote.authorKey);

    if (!pe.outgoing) {
        QString display = m_convs.contains(srcKey) ? m_convs.value(srcKey).title : QString();
        if (display.isEmpty()) display = pe.srcName.isEmpty() ? pe.src : pe.srcName;
        m.sender = display;
    }

    if (pe.outgoing) {
        // An envelope for an earlier send can arrive while another identical message is
        // pending. Don't let that older echo consume the newer message's preview.
        bool alreadyConfirmed = false;
        const auto existingConversation = m_convs.constFind(key);
        if (existingConversation != m_convs.constEnd()) {
            for (const Message &existing : existingConversation->msgs) {
                if (existing.ts() != m.ts() || !existing.outgoing || existing.authorKey != me)
                    continue;
                bool isPendingPreview = false;
                for (auto pendingIt = m_pendingSends.cbegin(); pendingIt != m_pendingSends.cend(); ++pendingIt) {
                    if (pendingIt->conversationKey == key &&
                        pendingIt->temporaryTimestamp == existing.ts()) {
                        isPendingPreview = true;
                        break;
                    }
                }
                if (!isPendingPreview) {
                    alreadyConfirmed = true;
                    break;
                }
            }
        }

        // signal-cli can publish our own message envelope before the send RPC returns.
        // Reconcile it with the visible preview so the chat never shows two bubbles.
        QString pendingId;
        qint64 oldestPendingTimestamp = 0;
        if (!alreadyConfirmed) {
            for (auto it = m_pendingSends.cbegin(); it != m_pendingSends.cend(); ++it) {
                const PendingSend &pending = it.value();
                if (pending.echoReceived || pending.conversationKey != key ||
                    comparableMessageText(pending.message) != comparableMessageText(m))
                    continue;
                // The outgoing View Once envelope has its attachment reference cleared above.
                // Match on the protocol flag before comparing attachment counts, or a one-time
                // photo can accidentally confirm an ordinary image send with the same empty text.
                if (pending.message.viewOnce != m.viewOnce)
                    continue;
                // A poll send and an empty-text image send share the empty comparable text:
                // match on the poll flag before anything else can consume the echo.
                if (pending.message.hasPoll != m.hasPoll)
                    continue;
                if (!pending.message.viewOnce && !pending.message.attachments.isEmpty() &&
                    !m.attachments.isEmpty() && pending.message.attachments.size() != m.attachments.size())
                    continue;
                if (pendingId.isEmpty() || pending.temporaryTimestamp < oldestPendingTimestamp) {
                    pendingId = it.key();
                    oldestPendingTimestamp = pending.temporaryTimestamp;
                }
            }
        }
        if (!pendingId.isEmpty()) {
            auto pendingIt = m_pendingSends.find(pendingId);
            if (pendingIt != m_pendingSends.end()) {
                const qint64 temporaryTimestamp = pendingIt->temporaryTimestamp;
                bool previewExists = false;
                const auto conversationIt = m_convs.constFind(key);
                if (conversationIt != m_convs.constEnd()) {
                    for (const Message &message : conversationIt->msgs) {
                        if (message.ts() == temporaryTimestamp && message.outgoing &&
                            message.authorKey == me) {
                            previewExists = true;
                            break;
                        }
                    }
                }
                if (previewExists) {
                    finalizePendingSend(pendingId, m.ts(), &m);
                    fetchThumbnails(key, m.ts(), m.authorKey);
                    return;
                }
            }
        }
    }

    const QString title = group ? groupTitleFor(key, pe.groupName) : (pe.outgoing ? key : m.sender);
    // Even if signal-cli replays a message that is already in local history, acknowledging it
    // while its conversation is open is correct and prevents a stale unread state on the sender.
    if (!pe.outgoing) queueReadReceipt(key, m.ts(), m.authorKey, m.viewOnce);
    const bool inserted = addMessage(key, m, title, group);
    // The first incoming message creates the row that the identity check needs.
    if (!pe.outgoing && Backends::kindOfConversation(key) == Backends::Kind::Signal)
        checkIdentities(group ? srcKey : key);
    if (!inserted) return;
    if (!pe.outgoing && !group && !pe.srcName.isEmpty()) learnName(key, pe.srcName);
    if (!pe.outgoing) {
        alertIncoming(key, m);
        if (!group) refreshAvatar(key); // the contact may have changed the picture
        else requestMemberAvatar(m.authorKey);
    }
    if (!m.viewOnce) fetchThumbnails(key, m.ts(), m.authorKey);
}

void MainWindow::queueReadReceipt(const QString &key, qint64 timestamp, const QString &author, bool viewOnce)
{
    if (!m_notify.readReceipts || viewOnce || key.isEmpty() || author.isEmpty() || timestamp <= 0) return;
    if (isPlainTextBackend(Backends::kindOfConversation(key))) return;
    m_pendingReadReceipts[key].insert(timestamp, author);
    enqueuePendingReadSync(key, timestamp, author);
    if (key == m_current && userIsLooking()) flushPendingReadReceipts(key);
}

void MainWindow::flushPendingReadReceipts(const QString &key)
{
    if (isPlainTextBackend(Backends::kindOfConversation(key))) return;
    if (!m_notify.readReceipts || key.isEmpty() || !cliForChat(key).isRunning() || !userIsLooking()) return;
    const auto pending = m_pendingReadReceipts.take(key);

    // Receipts to message authors keep their existing per-author batching. Linked-device
    // synchronization is deliberately handled by its own debounced, single-flight queue below.
    if (!pending.isEmpty()) {
        QHash<QString, QJsonArray> byAuthor;
        for (auto it = pending.cbegin(); it != pending.cend(); ++it)
            byAuthor[it.value()].append(QJsonValue(static_cast<qint64>(it.key())));

        for (auto it = byAuthor.cbegin(); it != byAuthor.cend(); ++it) {
            QJsonObject params{{QStringLiteral("recipient"), it.key()},
                               {QStringLiteral("targetTimestamps"), it.value()},
                               {QStringLiteral("type"), QStringLiteral("read")}};
            QJsonObject receiptParams = params;
            receiptParams[QStringLiteral("recipient")] = backendLocalId(it.key());
            cliForChat(key).call(QStringLiteral("sendReceipt"), receiptParams,
                       [this, key, timestamps = it.value(), author = it.key()](const QJsonValue &, const QString &error) {
                if (error.isEmpty()) return;
                qWarning() << "Could not send read receipt:" << error;
                // Do not lose receipts on a transient CLI error; the next activation/open can retry.
                if (!m_notify.readReceipts) return;
                for (const QJsonValue &value : timestamps) {
                    const qint64 timestamp = value.toVariant().toLongLong();
                    if (timestamp > 0) m_pendingReadReceipts[key].insert(timestamp, author);
                }
            });
        }
    }

    schedulePendingReadSyncs(key);
}

void MainWindow::enqueuePendingReadSync(const QString &key, qint64 timestamp, const QString &author)
{
    const auto existing = m_pendingReadSyncs.constFind(key);
    if (existing != m_pendingReadSyncs.cend() && existing->contains(timestamp)) return;

    // Bound memory even when the app is offline or Signal keeps rejecting sync requests.
    // Drop the oldest queued timestamp first; recently read messages are more useful to sync.
    if (m_pendingReadSyncCount >= kMaxPendingReadSyncEntries) {
        auto oldestConversation = m_pendingReadSyncs.end();
        qint64 oldestTimestamp = std::numeric_limits<qint64>::max();
        for (auto it = m_pendingReadSyncs.begin(); it != m_pendingReadSyncs.end(); ++it) {
            if (!it.value().isEmpty() && it.value().firstKey() < oldestTimestamp) {
                oldestTimestamp = it.value().firstKey();
                oldestConversation = it;
            }
        }
        if (oldestConversation != m_pendingReadSyncs.end()) {
            oldestConversation.value().remove(oldestTimestamp);
            if (oldestConversation.value().isEmpty()) m_pendingReadSyncs.erase(oldestConversation);
            --m_pendingReadSyncCount;
        }
    }

    m_pendingReadSyncs[key].insert(timestamp, author);
    ++m_pendingReadSyncCount;
}

void MainWindow::schedulePendingReadSyncs(const QString &key, int delayMs)
{
    if (!m_notify.readReceipts || key.isEmpty() || key != m_current ||
        !cli().isRunning() || !userIsLooking() || m_readSyncInFlight) return;
    const auto it = m_pendingReadSyncs.constFind(key);
    if (it == m_pendingReadSyncs.cend() || it->isEmpty()) return;

    // Keep a retry backoff for the same chat, but let a newly opened chat take priority.
    if (m_readSyncTimer.isActive()) {
        if (m_readSyncScheduledKey == key) return;
        m_readSyncTimer.stop();
    }
    m_readSyncScheduledKey = key;
    m_readSyncTimer.start(qMax(0, delayMs));
}

void MainWindow::flushPendingReadSyncs(const QString &key)
{
    if (!m_notify.readReceipts || key.isEmpty() || key != m_current ||
        !cliForChat(key).isRunning() || !userIsLooking() || m_readSyncInFlight) return;
    auto pending = m_pendingReadSyncs.find(key);
    if (pending == m_pendingReadSyncs.end() || pending->isEmpty()) return;

    QJsonArray reads;
    QMap<qint64, QString> batch;
    auto it = pending->begin();
    while (it != pending->end() && batch.size() < kReadSyncBatchSize) {
        const qint64 timestamp = it.key();
        const QString sender = it.value();
        reads.append(QJsonObject{
            {QStringLiteral("sender"), backendLocalId(sender)},
            {QStringLiteral("timestamp"), QJsonValue(timestamp)}
        });
        batch.insert(timestamp, sender);
        it = pending->erase(it);
    }
    m_pendingReadSyncCount -= batch.size();
    if (pending->isEmpty()) m_pendingReadSyncs.erase(pending);
    if (reads.isEmpty()) return;

    m_readSyncInFlight = true;
    cliForChat(key).call(QStringLiteral("syncReadMessages"),
               QJsonObject{{QStringLiteral("reads"), reads}},
               [this, key, batch = std::move(batch)](const QJsonValue &, const QString &error) {
        m_readSyncInFlight = false;
        if (!error.isEmpty()) {
            qWarning() << "Could not synchronize read messages to linked devices:" << error;
            if (m_notify.readReceipts) {
                for (auto it = batch.cbegin(); it != batch.cend(); ++it)
                    enqueuePendingReadSync(key, it.key(), it.value());
            }
            if (key == m_current) {
                schedulePendingReadSyncs(key, m_readSyncRetryDelayMs);
                m_readSyncRetryDelayMs = qMin(m_readSyncRetryDelayMs * 2, kReadSyncMaxRetryDelayMs);
            } else {
                schedulePendingReadSyncs(m_current, kReadSyncDebounceMs);
            }
            return;
        }

        m_readSyncRetryDelayMs = 10000;
        schedulePendingReadSyncs(m_current, kReadSyncDebounceMs);
    });
}

void MainWindow::applyReceipt(const QString &key, qint64 timestamp, int status,
                              const QString &recipientKey, qint64 receiptTimeMs)
{
    if (timestamp <= 0 || status <= 0 || recipientKey.isEmpty() ||
        (status >= 2 && !m_notify.readReceipts)) return;
    status = qBound(1, status, 2);
    const QString recipient = resolveKey(recipientKey).isEmpty() ? recipientKey : resolveKey(recipientKey);
    bool changed = false;
    auto applyToConversation = [&](const QString &conversationKey) {
        const Conversation conversation = m_convs.value(conversationKey);
        for (int messageIndex = 0; messageIndex < conversation.msgs.size(); ++messageIndex) {
            Message message = conversation.msgs.at(messageIndex);
            if (!message.outgoing || (message.ts() != timestamp && message.latestTs() != timestamp)) continue;
            RecipientReceipt receipt = message.recipientReceipts.value(recipient);
            const int oldStatus = receipt.status;
            const qint64 oldDeliveredAt = receipt.deliveredAtMs;
            const qint64 oldReadAt = receipt.readAtMs;
            if (status > receipt.status) receipt.status = status;
            if (status == 1 && receipt.deliveredAtMs <= 0) receipt.deliveredAtMs = receiptTimeMs;
            if (status == 2 && receipt.readAtMs <= 0) receipt.readAtMs = receiptTimeMs;
            if (oldStatus == receipt.status && oldDeliveredAt == receipt.deliveredAtMs && oldReadAt == receipt.readAtMs)
                continue;
            // The core records the state per recipient; the record keeps the file in step.
            m_convs.setReceipt(conversationKey, message.ts(), receipt.status, recipient,
                               status == 1 ? receiptTimeMs : 0, status == 2 ? receiptTimeMs : 0);
            message.recipientReceipts.insert(recipient, receipt);
            message.receiptStatus = qMax(message.receiptStatus, receipt.status);
            m_view->updateMessageReceipt(conversationKey, messageIndex, message.receiptStatus);
            persist(Records::receiptStatusUpdate(conversationKey, message));
            changed = true;
        }
    };

    if (m_convs.contains(key)) applyToConversation(key);
    // Group receipts identify the member, while the acknowledged timestamp identifies the sent
    // message. If the direct conversation has no matching outgoing message, search group chats.
    if (!changed) {
        for (const QString &conversationKey : m_convs.keys())
            if (conversationKey != key) applyToConversation(conversationKey);
    }
    // Receipt updates only change the two status ticks. The view is updated in place,
    // including cached background conversations; rebuilding the full message layout here
    // made ordinary delivery/read events block the GUI for long histories.
}

void MainWindow::showMessageDetails(int idx)
{
    const auto conversationIt = m_convs.constFind(m_current);
    if (conversationIt == m_convs.cend() || idx < 0 || idx >= conversationIt->msgs.size()) return;
    const Conversation &conversation = conversationIt.value();
    const Message message = conversation.msgs.at(idx);

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Message details"));
    dialog.setModal(true);
    dialog.resize(660, 360);
    auto *layout = new QVBoxLayout(&dialog);

    const QString timestamp = message.time.isValid()
        ? QLocale().toString(message.time.toLocalTime(), QLocale::LongFormat)
        : tr("Unknown");
    auto *timestampLabel = new QLabel(tr("Message timestamp: %1").arg(timestamp), &dialog);
    timestampLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(timestampLabel);

    if (message.outgoing) {
        auto *table = new QTableWidget(&dialog);
        table->setColumnCount(4);
        table->setHorizontalHeaderLabels({tr("Recipient"), tr("Status"), tr("Delivered at"), tr("Read at")});
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->verticalHeader()->hide();
        table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);

        QStringList recipients;
        if (conversation.isGroup) {
            recipients = m_groupMembers.value(m_current);
        } else if (!m_current.isEmpty()) {
            recipients.append(m_current);
        }
        for (auto it = message.recipientReceipts.cbegin(); it != message.recipientReceipts.cend(); ++it)
            if (!recipients.contains(it.key())) recipients.append(it.key());
        recipients.removeAll(accountOfChat(m_current));
        recipients.removeAll(resolveKey(accountOfChat(m_current)));
        recipients.removeDuplicates();
        std::sort(recipients.begin(), recipients.end(), [this](const QString &a, const QString &b) {
            return displayName(a).localeAwareCompare(displayName(b)) < 0;
        });

        auto formattedReceiptTime = [this](qint64 ms) {
            if (ms <= 0) return QStringLiteral("—");
            return QLocale().toString(QDateTime::fromMSecsSinceEpoch(ms).toLocalTime(), QLocale::LongFormat);
        };
        table->setRowCount(recipients.size());
        int row = 0;
        for (const QString &recipientKey : std::as_const(recipients)) {
            const RecipientReceipt receipt = message.recipientReceipts.value(recipientKey);
            int effectiveStatus = receipt.status;
            if (!m_notify.readReceipts && effectiveStatus >= 2) effectiveStatus = 1;
            const QString status = effectiveStatus >= 2 ? tr("Read")
                                  : effectiveStatus == 1 ? tr("Delivered") : tr("Sent");
            auto *nameItem = new QTableWidgetItem(displayName(recipientKey));
            nameItem->setData(Qt::UserRole, recipientKey);
            table->setItem(row, 0, nameItem);
            table->setItem(row, 1, new QTableWidgetItem(status));
            table->setItem(row, 2, new QTableWidgetItem(formattedReceiptTime(receipt.deliveredAtMs)));
            table->setItem(row, 3, new QTableWidgetItem(m_notify.readReceipts
                ? formattedReceiptTime(receipt.readAtMs) : QStringLiteral("—")));
            ++row;
        }
        if (recipients.isEmpty()) {
            auto *none = new QLabel(tr("No recipient status is available yet."), &dialog);
            none->setWordWrap(true);
            layout->addWidget(none);
        } else {
            table->setMinimumHeight(qMin(260, 30 + recipients.size() * 30));
            layout->addWidget(table, 1);
        }
        if (!m_notify.readReceipts) {
            auto *note = new QLabel(tr("Read status is hidden because Read receipts is disabled."), &dialog);
            note->setWordWrap(true);
            layout->addWidget(note);
        }
    } else {
        auto *received = new QLabel(tr("Received from: %1").arg(message.sender.isEmpty()
            ? displayName(message.authorKey) : message.sender), &dialog);
        received->setTextFormat(Qt::PlainText); // sender and profile names are remote data
        received->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(received);
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons->button(QDialogButtonBox::Close), &QPushButton::clicked, &dialog, &QDialog::accept);
    layout->addWidget(buttons);
    dialog.exec();
}

void MainWindow::applyTyping(const QString &key, const QString &sender, bool started)
{
    if (!m_notify.typingIndicators || key.isEmpty() || sender.isEmpty()) return;
    // A conversation can have been created from an older UUID-based history entry,
    // while newer signal-cli envelopes identify the same contact by phone number.
    // Store direct-chat typing state under the same canonical key used by contacts.
    const QString canonicalKey = Accounts::isGroupKey(key) ? key : resolveKey(key);
    const QString canonicalSender = resolveKey(sender);
    if (started) {
        // signal-cli typing events expire after roughly 15 seconds; use a slightly
        // shorter local expiry so a lost STOP does not leave a stale indicator visible.
        m_typingUntil[canonicalKey].insert(canonicalSender, QDateTime::currentMSecsSinceEpoch() + 12000);
    } else {
        // STOP can arrive with the other identifier for the same contact. Remove the
        // sender from every alias-equivalent direct-chat bucket so a stale UUID-keyed
        // indicator cannot mask the STOP received under a phone-number key (or vice versa).
        for (auto conversation = m_typingUntil.begin(); conversation != m_typingUntil.end();) {
            const bool sameConversation = conversation.key() == canonicalKey ||
                (!Accounts::isGroupKey(canonicalKey) &&
                 !Accounts::isGroupKey(conversation.key()) &&
                 resolveKey(conversation.key()) == resolveKey(canonicalKey));
            if (sameConversation) {
                conversation->remove(canonicalSender);
                if (sender != canonicalSender) conversation->remove(sender);
                if (conversation->isEmpty()) {
                    conversation = m_typingUntil.erase(conversation);
                    continue;
                }
            }
            ++conversation;
        }
    }
    // Refresh even when the event belongs to a different conversation. This also
    // clears a stale label promptly when a fast chat switch races with a STOP event.
    updateTypingIndicator();
}

void MainWindow::updateTypingIndicator()
{
    if (!m_typingLabel) return;
    const QString currentKey = Accounts::isGroupKey(m_current) ? m_current : resolveKey(m_current);
    QString lookupKey = currentKey;
    if (!m_typingUntil.contains(lookupKey) && m_typingUntil.contains(m_current))
        lookupKey = m_current; // migrate in-memory state written before canonicalization
    // Historical chats can retain a UUID key while a fresh envelope is keyed by
    // phone number (or vice versa). Match equivalent direct-chat aliases as a final
    // fallback rather than silently hiding a typing event routed under the other key.
    if (!m_typingUntil.contains(lookupKey) && !Accounts::isGroupKey(currentKey)) {
        for (auto it = m_typingUntil.cbegin(); it != m_typingUntil.cend(); ++it) {
            if (!Accounts::isGroupKey(it.key()) && resolveKey(it.key()) == resolveKey(currentKey)) {
                lookupKey = it.key();
                break;
            }
        }
    }
    if (!m_notify.typingIndicators || m_current.isEmpty() || !m_typingUntil.contains(lookupKey) ||
        m_typingUntil.value(lookupKey).isEmpty()) {
        m_typingLabel->clear();
        m_typingLabel->hide();
        return;
    }
    const auto peers = m_typingUntil.value(lookupKey);
    if (peers.size() == 1) {
        // Include the sender's display name for both direct and group chats.
        m_typingLabel->setText(tr("%1 is typing…").arg(displayName(peers.constBegin().key())));
    } else {
        m_typingLabel->setText(tr("%1 people are typing…").arg(peers.size()));
    }
    m_typingLabel->show();
}

void MainWindow::sendTypingStatus(const QString &key, bool stop)
{
    if (!supportsTyping(Backends::kindOfConversation(key))) return;
    if (!cliForChat(key).isRunning() || key.isEmpty() || !m_convs.contains(key) || isNoteToSelf(key)) return;
    if (!stop && m_convs.value(key).blocked) return;

    QJsonObject params;
    if (backendLocalId(key).startsWith(QLatin1String("g:"))) {
        params.insert(QStringLiteral("groupIds"), QJsonArray{backendGroupId(key)});
    } else {
        params.insert(QStringLiteral("recipients"), QJsonArray{backendLocalId(resolveKey(key))});
    }
    params.insert(QStringLiteral("stop"), stop);
    cliForChat(key).call(QStringLiteral("sendTyping"), params, [](const QJsonValue &, const QString &error) {
        if (!error.isEmpty()) qWarning() << "Could not send typing indicator:" << error;
    });
}

void MainWindow::stopLocalTyping()
{
    m_localTypingTimer.stop();
    m_typingIdleTimer.stop();
    const QString oldKey = m_localTypingKey;
    m_localTypingKey.clear();
    if (!oldKey.isEmpty()) sendTypingStatus(oldKey, true);
}

void MainWindow::updateLocalTypingState()
{
    if (m_loadingDraft) return;
    const QString text = m_input ? m_input->text().trimmed() : QString();
    const bool eligible = m_notify.typingIndicators && cli().isRunning() && !m_current.isEmpty() &&
                          m_convs.contains(m_current) && !m_convs.value(m_current).blocked &&
                          !isNoteToSelf(m_current) && !text.isEmpty() &&
                          supportsTyping(Backends::kindOfConversation(m_current));
    if (!eligible) {
        stopLocalTyping();
        return;
    }
    if (m_localTypingKey != m_current) {
        stopLocalTyping();
        m_localTypingKey = m_current;
        sendTypingStatus(m_localTypingKey, false);
        m_localTypingTimer.start();
    }
    // Only show the indicator while there has been recent keyboard input. The pulse timer
    // refreshes it during continuous typing; a short idle timeout sends STOP during pauses.
    m_typingIdleTimer.start();
}

void MainWindow::addRecipient(QJsonObject &params, const Conversation &c) const
{
    if (c.isGroup)
        params[QStringLiteral("groupId")] = backendGroupId(c.key);
    else
        params[QStringLiteral("recipient")] = QJsonArray{backendLocalId(c.key)};
}

void MainWindow::startReply(int idx)
{
    if (!m_convs.contains(m_current) || idx < 0 || idx >= m_convs.value(m_current).msgs.size()) return;
    const Conversation &c = m_convs.value(m_current);
    const Message &m = c.msgs[idx];
    if (m.deleted) return;
    m_replyQuote = Quote();
    m_replyQuote.valid = true;
    m_replyQuote.id = m.latestTs(); // peers know an edited message by its latest timestamp
    m_replyQuote.authorKey = effectiveAuthor(c, m);
    m_replyQuote.text = m.text;
    if (m.hasPoll) m_replyQuote.text = tr("Poll: %1").arg(m.poll.question);
    if (m.text.isEmpty() && !m.attachments.isEmpty()) m_replyQuote.attachmentNote = m.attachments.first().contentType;
    if (m_viewOnceBtn) m_viewOnceBtn->setChecked(false);
    updateReplyBar();
    m_input->setFocus();
}

void MainWindow::forwardMessage(int idx)
{
    if (!m_convs.contains(m_current) || idx < 0 || idx >= m_convs.value(m_current).msgs.size()) return;
    const Conversation &sourceConversation = m_convs.value(m_current);
    const QString sourceKey = sourceConversation.key;
    const Message source = sourceConversation.msgs.at(idx);
    // A consumed or unopened View Once message must never be re-uploaded from the desktop client.
    if (source.deleted || source.viewOnce) return;
    if (source.text.isEmpty() && source.attachments.isEmpty()) {
        return;
    }
    // Forwarding stays inside one protocol: the message keeps its formatting, mentions
    // and attachment rules, which another protocol cannot read.
    const Backends::Kind sourceKind = Backends::kindOfConversation(sourceKey);
    const QString backendName = Backends::name(sourceKind);

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Forward message"));
    dialog.setMinimumSize(420, 500);
    auto *layout = new QVBoxLayout(&dialog);
    auto *description = new QLabel(tr("Choose up to 5 %1 chats to forward this message to.").arg(backendName), &dialog);
    description->setWordWrap(true);
    layout->addWidget(description);

    auto *search = new QLineEdit(&dialog);
    search->setPlaceholderText(tr("Search chats"));
    layout->addWidget(search);

    auto *list = new QListWidget(&dialog);
    layout->addWidget(list, 1);

    // Same as in rebuildList: the pointers must point into a list that outlives the loop.
    const QList<Conversation> chats = m_convs.all();
    QList<const Conversation *> destinations;
    destinations.reserve(chats.size());
    for (const Conversation &c : chats) {
        if (c.blocked || isHiddenChat(c)) continue;
        if (Backends::kindOfConversation(c.key) != sourceKind) continue;
        destinations.append(&c);
    }
    if (destinations.isEmpty()) {
        QMessageBox::information(this, tr("Forward message"),
                                 tr("There are no %1 chats to forward this message to.").arg(backendName));
        return;
    }
    std::sort(destinations.begin(), destinations.end(), [](const Conversation *a, const Conversation *b) {
        const int cmp = a->title.compare(b->title, Qt::CaseInsensitive);
        return cmp == 0 ? a->key < b->key : cmp < 0;
    });
    for (const Conversation *c : destinations) {
        QString label = c->isGroup ? QStringLiteral("👥 ") + c->title : c->title;
        if (label.trimmed().isEmpty()) label = c->key;
        auto *item = new QListWidgetItem(label, list);
        item->setData(Qt::UserRole, c->key);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable | Qt::ItemIsEnabled);
        item->setCheckState(Qt::Unchecked);
        item->setToolTip(c->key);
    }
    QObject::connect(search, &QLineEdit::textChanged, list, [list](const QString &needle) {
        for (int i = 0; i < list->count(); ++i) {
            QListWidgetItem *item = list->item(i);
            item->setHidden(!item->text().contains(needle, Qt::CaseInsensitive) &&
                            !item->data(Qt::UserRole).toString().contains(needle, Qt::CaseInsensitive));
        }
    });

    auto *countLabel = new QLabel(tr("0 of 5 chats selected"), &dialog);
    layout->addWidget(countLabel);
    auto *note = new QLineEdit(&dialog);
    note->setPlaceholderText(tr("Add a message (optional)"));
    layout->addWidget(note);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Forward"));
    buttons->button(QDialogButtonBox::Ok)->setEnabled(false);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(list, &QListWidget::itemChanged, &dialog, [list, countLabel, buttons](QListWidgetItem *changed) {
        int checked = 0;
        for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->checkState() == Qt::Checked) ++checked;
        if (checked > 5 && changed->checkState() == Qt::Checked) {
            QSignalBlocker blocker(list);
            changed->setCheckState(Qt::Unchecked);
            --checked;
            countLabel->setText(QObject::tr("Select no more than 5 chats."));
        } else {
            countLabel->setText(QObject::tr("%1 of 5 chats selected").arg(checked));
        }
        buttons->button(QDialogButtonBox::Ok)->setEnabled(checked > 0 && checked <= 5);
    });

    if (dialog.exec() != QDialog::Accepted) return;
    QStringList targetKeys;
    for (int i = 0; i < list->count(); ++i) {
        const QListWidgetItem *item = list->item(i);
        if (item->checkState() == Qt::Checked) targetKeys.append(item->data(Qt::UserRole).toString());
    }
    if (targetKeys.isEmpty() || targetKeys.size() > 5) return;

    auto operation = std::make_shared<ForwardOperation>();
    operation->sourceKey = sourceKey;
    operation->source = source;
    operation->destinations = targetKeys;
    operation->note = note->text().trimmed();
    operation->stageDir = m_tmp.path() + QStringLiteral("/forward-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!QDir().mkpath(operation->stageDir)) {
        return;
    }

    if (source.attachments.isEmpty()) {
        sendForwardedMessage(operation);
    } else {
        fetchForwardAttachment(operation, 0);
    }
}

void MainWindow::fetchForwardAttachment(const std::shared_ptr<ForwardOperation> &operation, int index)
{
    if (!operation || index < 0 || index >= operation->source.attachments.size()) {
        if (operation) sendForwardedMessage(operation);
        return;
    }
    const Attachment attachment = operation->source.attachments.at(index);
    if (attachment.size > kMaxAttachment) {
        QDir(operation->stageDir).removeRecursively();
        return;
    }
    fetchAttachmentData(operation->sourceKey, attachment,
                        [this, operation, index](const QByteArray &data, const QString &error) {
        if (!error.isEmpty() || data.isEmpty() || data.size() > kMaxAttachment) {
            const Message &source = operation->source;
            const bool canForwardStickerByReference = source.text.isEmpty() && source.attachments.size() == 1 &&
                source.attachments.first().isSticker() &&
                !source.attachments.first().stickerPackId().isEmpty() &&
                source.attachments.first().stickerId() >= 0 && operation->note.isEmpty();
            if (canForwardStickerByReference) {
                // The pack/id reference is enough to forward the sticker even if its preview
                // cannot be downloaded on this device.
                sendForwardedMessage(operation);
                return;
            }
            QDir(operation->stageDir).removeRecursively();
            return;
        }
        qint64 totalBytes = data.size();
        for (const QByteArray &previous : std::as_const(operation->attachmentData)) totalBytes += previous.size();
        if (totalBytes > kMaxAttachment) {
            QDir(operation->stageDir).removeRecursively();
            return;
        }
        operation->attachmentData.append(data);
        if (index + 1 < operation->source.attachments.size())
            fetchForwardAttachment(operation, index + 1);
        else
            sendForwardedMessage(operation);
    });
}

void MainWindow::sendForwardedMessage(const std::shared_ptr<ForwardOperation> &operation)
{
    if (!operation || operation->destinations.isEmpty()) return;
    const Message &source = operation->source;
    const Message signalSource = signalReadyMessage(source, [this](const QString &id) { return displayName(id); });
    const QString prefix = operation->note.isEmpty() ? QString() : operation->note + QStringLiteral("\n\n");
    const QString forwardedText = prefix + signalSource.text;
    QJsonArray styles;
    for (const TextStyleRange &style : signalSource.textStyles) {
        if (style.start < 0 || style.length <= 0 || style.style.isEmpty()) continue;
        styles.append(QStringLiteral("%1:%2:%3").arg(style.start + prefix.size()).arg(style.length).arg(style.style));
    }
    QList<MentionRange> forwardedMentions = signalSource.mentions;
    for (MentionRange &mention : forwardedMentions) mention.start += prefix.size();

    const bool directSticker = source.text.isEmpty() && source.attachments.size() == 1 &&
                               source.attachments.first().isSticker() &&
                               !source.attachments.first().stickerPackId().isEmpty() &&
                               source.attachments.first().stickerId() >= 0 && operation->note.isEmpty();
    operation->stagedPaths.clear();
    for (int i = 0; i < source.attachments.size() && !directSticker; ++i) {
        if (i >= operation->attachmentData.size()) {
            QDir(operation->stageDir).removeRecursively();
            return;
        }
        const Attachment &attachment = source.attachments.at(i);
        QString filename = QFileInfo(attachment.filename).fileName();
        if (filename.isEmpty() || filename.contains(QLatin1Char('/')) || filename.contains(QLatin1Char('\\')) ||
            filename == QStringLiteral(".") || filename == QStringLiteral("..")) {
            filename = AttachmentUtil::genericFileName(attachment.contentType, QStringLiteral("attachment"), source.time);
        }
        if (attachment.isSticker()) filename = QStringLiteral("sticker.webp");
        const QString fileDir = operation->stageDir + QStringLiteral("/named-") + QString::number(i);
        if (!QDir().mkpath(fileDir)) {
            QDir(operation->stageDir).removeRecursively();
            return;
        }
        const QString path = fileDir + QLatin1Char('/') + filename;
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(operation->attachmentData.at(i)) != operation->attachmentData.at(i).size()) {
            QDir(operation->stageDir).removeRecursively();
            return;
        }
        file.close();
        operation->stagedPaths.append(path);
    }

    const QStringList staged = SignalCli::stageFiles(operation->stagedPaths,
                                                      operation->stageDir + QStringLiteral("/cli-stage"));
    int started = 0;
    const Backends::Kind sourceKind = Backends::kindOfConversation(operation->sourceKey);
    for (const QString &key : operation->destinations) {
        if (!m_convs.contains(key) || m_convs.value(key).blocked) continue;
        // Second guard: the destination list came from the dialog, but chats can go away
        // or change owner while the user picks them.
        if (Backends::kindOfConversation(key) != sourceKind) continue;
        const Conversation targetConversation = m_convs.value(key);
        QJsonObject params;
        if (!forwardedText.isEmpty()) {
            params[QStringLiteral("message")] = forwardedText;
            if (!styles.isEmpty()) params[QStringLiteral("textStyle")] = styles;
            const QJsonArray nativeMentions = mentionCliArguments(forwardedMentions);
            if (!nativeMentions.isEmpty() && targetConversation.isGroup)
                params[QStringLiteral("mention")] = nativeMentions;
        }
        if (directSticker) {
            const Attachment &sticker = source.attachments.first();
            params[QStringLiteral("sticker")] = sticker.stickerPackId() + QLatin1Char(':') + QString::number(sticker.stickerId());
        } else if (!staged.isEmpty()) {
            params[QStringLiteral("attachments")] = QJsonArray::fromStringList(staged);
        }
        addRecipient(params, targetConversation);

        Message preview;
        preview.time = QDateTime::currentDateTime();
        preview.text = forwardedText;
        preview.textStyles = signalSource.textStyles;
        for (TextStyleRange &style : preview.textStyles) style.start += prefix.size();
        preview.mentions = targetConversation.isGroup ? forwardedMentions : QList<MentionRange>();
        preview.outgoing = true;
        preview.authorKey = accountOfChat(key);
        preview.expiresInSeconds = targetConversation.expirationSeconds;
        preview.orderTs = std::max(preview.ts(), (targetConversation.msgs.isEmpty() ? qint64(0) : targetConversation.msgs.last().sortTs()) + 1);
        for (int i = 0; i < source.attachments.size(); ++i) {
            Attachment copy = source.attachments.at(i);
            copy.id.clear();
            copy.path = directSticker ? QString() : operation->stagedPaths.value(i);
            if (i < operation->attachmentData.size()) {
                copy.size = operation->attachmentData.at(i).size();
                if (copy.isImage() && copy.thumb.isEmpty()) {
                    const QImage image = AttachmentUtil::imageFromData(operation->attachmentData.at(i));
                    if (!image.isNull()) {
                        copy.width = image.width();
                        copy.height = image.height();
                        copy.thumb = AttachmentUtil::makeThumbnail(image);
                    }
                }
            }
            if (!directSticker && copy.isSticker()) copy.filename = QStringLiteral("sticker.webp");
            preview.attachments.append(copy);
        }

        qint64 temporaryTimestamp = preview.ts();
        while (findMessage(m_convs.value(key), temporaryTimestamp, {}) >= 0) {
            ++temporaryTimestamp;
            preview.time = QDateTime::fromMSecsSinceEpoch(temporaryTimestamp);
        }
        const QString pendingId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        PendingSend pending;
        pending.conversationKey = key;
        pending.temporaryTimestamp = temporaryTimestamp;
        pending.message = preview;
        m_pendingSends.insert(pendingId, pending);

        m_convs.insertMessage(key, preview, preview.orderTs);
        if (key == m_current) showConversation(true);
        refreshList();
        ++started;

        cliForChat(key).call(QStringLiteral("send"), params,
                   [this, pendingId, key](const QJsonValue &result, const QString &error) {
            auto it = m_pendingSends.find(pendingId);
            if (it == m_pendingSends.end()) return;
            if (!error.isEmpty() && !it->echoReceived) {
                const PendingSend pending = it.value();
                removePendingPreview(pending);
                m_pendingSends.erase(it);
                if (SafetyNumber::isUntrustedIdentityError(error)) checkIdentities(key, true);
                return;
            }
            if (it->echoReceived) {
                m_pendingSends.erase(it);
                return;
            }
            qint64 timestamp = result.toObject().value(QStringLiteral("timestamp")).toVariant().toLongLong();
            if (timestamp <= 0) timestamp = QDateTime::currentMSecsSinceEpoch();
            finalizePendingSend(pendingId, timestamp);
            checkSendResults(result);
        });
    }
    if (started == 0) {
        QDir(operation->stageDir).removeRecursively();
    } else {
    }
}

void MainWindow::sendMessage()
{
    sendMessageWithPlaintext(false);
}

void MainWindow::sendMessageWithPlaintext(bool allowPlaintext)
{
    if (!m_editKey.isEmpty()) {
        if (!supportsEdits()) return;
        const QString raw = m_input->text();
        const bool allowMentions = m_convs.contains(m_editKey) && m_convs.value(m_editKey).isGroup;
        const PreparedComposerMessage prepared = prepareComposerMessage(raw, m_input->textStyles(),
                                                                         m_input->mentionRanges(), allowMentions);
        sendEdit(prepared.text, prepared.textStyles, prepared.mentions);
        return;
    }
    const QString rawText = m_input->text();
    const QString rawRichText = m_input->richText();
    const int rawCursor = m_input->textCursor().position();
    const QList<MentionRange> rawMentionRanges = m_input->mentionRanges();
    if (!m_convs.contains(m_current)) return;
    const Conversation c = m_convs.value(m_current);
    const auto chatKind = Backends::kindOfConversation(c.key);
    const bool ircChat = chatKind == Backends::Kind::Irc;
    const bool plainTextChat = isPlainTextBackend(chatKind);
    const PreparedComposerMessage prepared = prepareComposerMessage(rawText, m_input->textStyles(), rawMentionRanges, c.isGroup);
    QString text = prepared.text;
    const QJsonArray textStyles = prepared.textStyles;
    const QList<MentionRange> mentions = prepared.mentions;
    if (text.isEmpty() && m_pendingFiles.isEmpty()) return;
    if (m_convs.value(m_current).blocked) {
        return;
    }
    bool ircAction = false;
    if (ircChat && !m_pendingFiles.isEmpty()) {
        QMessageBox::information(this, Backends::name(chatKind),
                                 tr("Attachments are not supported in IRC chats."));
        return;
    }
    if (ircChat) {
        if (!m_ircLiteralSend && text.startsWith(QLatin1Char('/'))) {
            if (text.compare(QStringLiteral("/me"), Qt::CaseInsensitive) == 0 ||
                text.startsWith(QStringLiteral("/me "), Qt::CaseInsensitive)) {
                const QString actionText = text.mid(3).trimmed();
                if (actionText.isEmpty()) {
                    QMessageBox::information(this, tr("IRC"), tr("Usage: /me action"));
                    return;
                }
                text = actionText;
                ircAction = true;
            } else {
                m_input->clear();
                m_replyQuote = Quote();
                updateReplyBar();
                handleIrcCommand(text);
                return;
            }
        }
        if (text.contains(QLatin1Char('\n')) || text.contains(QLatin1Char('\r'))) {
            QMessageBox::information(this, tr("IRC"), tr("IRC messages can only be one line."));
            return;
        }
    }
    const QString pendingPreviewUrl = plainTextChat ? QString() : firstHttpsLink(rawText);
    if (m_appearance.generateLinkPreviews && !pendingPreviewUrl.isEmpty() &&
        pendingPreviewUrl != m_dismissedPreviewUrl && m_linkPreviewLoading &&
        m_previewRequestedUrl == pendingPreviewUrl) {
        m_sendAfterLinkPreview = true;
        m_pendingPreviewSendText = rawText;
        return;
    }

    const QStringList files = m_pendingFiles;
    const Quote quote = m_replyQuote;
    const QUrl giphySentAnalyticsUrl = m_pendingGifAnalyticsUrl;
    const bool viewOnce = m_viewOnceBtn && m_viewOnceBtn->isChecked();
    if (viewOnce) {
        const bool oneStaticImage = files.size() == 1 &&
            AttachmentUtil::mimeTypeForFile(files.first()).startsWith(QLatin1String("image/"), Qt::CaseInsensitive) &&
            QFileInfo(files.first()).suffix().compare(QLatin1String("gif"), Qt::CaseInsensitive) != 0 &&
            !m_voiceFiles.contains(QFileInfo(files.first()).absoluteFilePath());
        if (!oneStaticImage || !text.isEmpty() || quote.valid) {
            return;
        }
        if (QVersionNumber::fromString(m_version) < QVersionNumber(0, 13, 18)) {
            return;
        }
    }

    QJsonObject p;
    if (!text.isEmpty()) {
        p[QStringLiteral("message")] = text;
        if (!textStyles.isEmpty()) p[QStringLiteral("textStyle")] = textStyles;
        const QJsonArray nativeMentions = mentionCliArguments(mentions);
        if (!nativeMentions.isEmpty()) p[QStringLiteral("mention")] = nativeMentions;
    }
    if (ircAction) p[QStringLiteral("action")] = true;
    // XMPP sends unencrypted only when the backend is told it may; the UI sets
    // this after the user confirmed, never by default.
    if (allowPlaintext) p[QStringLiteral("allowPlaintext")] = true;

    LinkPreview previewForSend;
    const QString textPreviewUrl = plainTextChat ? QString() : firstHttpsLink(text);
    if (!viewOnce && m_appearance.generateLinkPreviews && !textPreviewUrl.isEmpty() &&
        textPreviewUrl != m_dismissedPreviewUrl && m_draftLinkPreview.isValid() &&
        m_draftLinkPreview.url == textPreviewUrl) {
        previewForSend = m_draftLinkPreview;
    }

    QList<Attachment> atts;
    QStringList paths;
    const QString stageDir = m_tmp.path() + QStringLiteral("/send-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QDateTime sendTime = QDateTime::currentDateTime();
    int fileIndex = 0;
    for (const QString &f : files) {
        const QFileInfo fi(f);
        Attachment a;
        a.path = fi.absoluteFilePath();
        a.filename = fi.fileName();
        a.size = fi.size();
        a.contentType = AttachmentUtil::mimeTypeForFile(f);
        QString sendPath = a.path;
        if (a.isImage()) {
            // Like the official Signal clients: images go out under a generic, time-based
            // name instead of the local file name. One folder per file keeps the name intact.
            const QString prefix = chatKind == Backends::Kind::Signal
                                       ? QStringLiteral("signal")
                                       : Backends::name(chatKind);
            const QString generic = AttachmentUtil::genericFileName(a.contentType, a.filename,
                                                                    sendTime.addMSecs(fileIndex),
                                                                    prefix);
            const QString renamed = stageDir + QStringLiteral("/named-") + QString::number(fileIndex) +
                                    QLatin1Char('/') + generic;
            if (QDir().mkpath(QFileInfo(renamed).path()) && QFile::copy(a.path, renamed)) {
                sendPath = renamed;
                a.filename = generic;
            }
        }
        ++fileIndex;
        if (a.isImage()) {
            const QImage img = AttachmentUtil::loadImage(f);
            if (!img.isNull()) {
                a.width = img.width();
                a.height = img.height();
                a.thumb = AttachmentUtil::makeThumbnail(img);
            }
        }
        atts << a;
        paths.append(sendPath);
    }
    if (!paths.isEmpty())
        p[QStringLiteral("attachments")] = QJsonArray::fromStringList(SignalCli::stageFiles(paths, stageDir));
    if (previewForSend.isValid()) {
        p[QStringLiteral("previewUrl")] = previewForSend.url;
        p[QStringLiteral("previewTitle")] = previewForSend.title;
        if (!previewForSend.description.isEmpty()) p[QStringLiteral("previewDescription")] = previewForSend.description;
        if (!previewForSend.imagePath.isEmpty() && QFileInfo::exists(previewForSend.imagePath))
            p[QStringLiteral("previewImage")] = SignalCli::stageFiles({previewForSend.imagePath}, stageDir).value(0, previewForSend.imagePath);
    }
    if (viewOnce) p[QStringLiteral("viewOnce")] = true;
    // Recorded voice messages go out as voice notes (shown inline by the Signal apps) when this
    // signal-cli can do that and nothing but recordings is attached.
    if (allVoiceNotes(files) && VoiceRecording::supportsVoiceNote(m_version))
        p[QStringLiteral("voiceNote")] = true;

    if (quote.valid && !quote.authorKey.isEmpty()) {
        p[QStringLiteral("quoteTimestamp")] = QJsonValue(static_cast<qint64>(quote.id));
        p[QStringLiteral("quoteAuthor")] = backendLocalId(quote.authorKey);
        p[QStringLiteral("quoteMessage")] = quote.text;
    }
    addRecipient(p, c);

    // Insert a temporary local message before waiting for signal-cli. It is kept out of
    // encrypted history until the send succeeds, so a failed send leaves no stale record.
    Message preview;
    preview.time = QDateTime::currentDateTime();
    preview.textStyles = styleRangesFromJson(textStyles);
    qint64 temporaryTimestamp = preview.ts();
    const Conversation target = m_convs.value(m_current);
    while (findMessage(target, temporaryTimestamp, {}) >= 0) {
        ++temporaryTimestamp;
        preview.time = QDateTime::fromMSecsSinceEpoch(temporaryTimestamp);
    }
    preview.text = text;
    preview.mentions = mentions;
    preview.outgoing = true;
    preview.authorKey = accountOfChat(c.key);
    preview.expiresInSeconds = c.expirationSeconds;
    preview.quote = quote;
    preview.linkPreview = previewForSend;
    preview.viewOnce = viewOnce;
    preview.attachments = atts;
    preview.orderTs = std::max(preview.ts(), (target.msgs.isEmpty() ? qint64(0) : target.msgs.last().sortTs()) + 1);

    const QString key = c.key;
    const QString pendingId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    PendingSend pending;
    pending.conversationKey = key;
    pending.temporaryTimestamp = temporaryTimestamp;
    pending.message = preview;
    m_pendingSends.insert(pendingId, pending);

    const int at = m_convs.insertMessage(key, preview, preview.orderTs);

    m_input->clear();
    m_dismissedPreviewUrl.clear();
    m_pendingFiles.clear();
    if (m_viewOnceBtn) m_viewOnceBtn->setChecked(false);
    m_replyQuote = Quote();
    updateAttachBar();
    updateReplyBar();
    if (key == m_current) {
        // The new local echo is always ordered at the end. Append just that item instead
        // of rebuilding the whole chat history after a single outgoing message.
        if (at == m_convs.value(key).msgs.size() - 1 && m_view->messageCount() == at)
            m_view->appendMessage(preview);
        else
            showConversation(true);
    }

    cliForChat(key).call(QStringLiteral("send"), p,
               [this, pendingId, key, text, rawText, rawRichText, rawCursor, rawMentionRanges, textStyles, files, quote, viewOnce, giphySentAnalyticsUrl, stageDir](const QJsonValue &res, const QString &err) {
        QDir(stageDir).removeRecursively();
        auto pendingIt = m_pendingSends.find(pendingId);
        if (pendingIt == m_pendingSends.end()) return;

        if (!err.isEmpty() && !pendingIt->echoReceived) {
            const PendingSend pending = pendingIt.value();
            removePendingPreview(pending);
            m_pendingSends.erase(pendingIt);
            if (SafetyNumber::isUntrustedIdentityError(err)) checkIdentities(key, true);
            auto restoreDraft = [&]() {
                if (key != m_current) {
                    // The user has moved on to another chat: put the unsent message back into
                    // that chat's draft, never into the composer of the chat that is open now.
                    Draft &d = m_drafts[key];
                    if (d.text.isEmpty() && d.files.isEmpty() && !d.reply.valid) {
                        d.text = rawText;
                        d.richText = rawRichText;
                        d.mentions = rawMentionRanges;
                        d.cursor = rawCursor;
                        d.files = files;
                        d.reply = quote;
                        d.viewOnce = viewOnce;
                    }
                    if (d.text.isEmpty() && d.files.isEmpty() && !d.reply.valid) m_drafts.remove(key);
                    return;
                }
                const bool draftWasEmpty = m_input->text().isEmpty();
                if (draftWasEmpty) {
                    if (!rawRichText.isEmpty()) m_input->setRichText(rawRichText);
                    else m_input->setText(rawText);
                    for (const MentionRange &mention : rawMentionRanges)
                        m_input->applyMentionFormat(mention.start, mention.length, mention.uuid);
                    m_input->setCursorPosition(rawCursor);
                } // don't overwrite a newer draft
                if (draftWasEmpty && m_pendingFiles.isEmpty() && !files.isEmpty()) {
                    m_pendingFiles = files;
                    if (m_viewOnceBtn) m_viewOnceBtn->setChecked(viewOnce);
                    updateAttachBar();
                }
                if (draftWasEmpty && !m_replyQuote.valid && quote.valid) {
                    m_replyQuote = quote;
                    updateReplyBar();
                }
            };
            const auto failedKind = Backends::kindOfConversation(key);
            const QString plaintextPrefix = QStringLiteral("plaintext confirmation required: ");
            if (failedKind == Backends::Kind::Xmpp && err.startsWith(plaintextPrefix)) {
                const QString accountId = accountIdOfKey(Accounts::chatAccountKey(key));
                if (QSettings().value(xmppPlaintextBlockedKey(accountId), false).toBool()) {
                    restoreDraft();
                    QMessageBox::warning(this, tr("XMPP"),
                                         tr("The message was not sent. Unencrypted sending is turned off for this account."));
                    return;
                }
                if (key == m_current && !m_input->text().isEmpty()) {
                    QMessageBox::warning(this, tr("XMPP"),
                                         tr("The message was not sent because OMEMO encryption is not available "
                                            "and the message field already contains a newer draft."));
                    return;
                }
                restoreDraft();
                if (key != m_current) {
                    m_showArchived = false;
                    switchConversation(key);
                    refreshList();
                    showConversation();
                }
                const QString reason = err.mid(plaintextPrefix.size());
                const auto answer = QMessageBox::question(
                    this, tr("Send unencrypted message?"),
                    tr("OMEMO encryption is not available for this message (%1).\n\n"
                       "Send it unencrypted anyway?\n\n"
                       "You can turn off unencrypted sending for this account in the Accounts menu.").arg(reason),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
                if (answer == QMessageBox::Yes) {
                    QTimer::singleShot(0, this, [this, key]() {
                        if (m_current == key) sendMessageWithPlaintext(true);
                    });
                }
                return;
            }
            if (isPlainTextBackend(failedKind))
                QMessageBox::warning(this, Backends::name(failedKind),
                                     tr("The message was not sent: %1").arg(err.toHtmlEscaped()));
            restoreDraft();
            return;
        }

        // An outgoing envelope is stronger evidence than a failed/late RPC response.
        // The preview is already confirmed and persisted in that case.
        if (pendingIt->echoReceived) {
            m_pendingSends.erase(pendingIt);
            registerGiphyAnalytics(giphySentAnalyticsUrl);
            if (m_pendingGifAnalyticsUrl == giphySentAnalyticsUrl) m_pendingGifAnalyticsUrl.clear();
            return;
        }

        qint64 ts = res.toObject().value(QStringLiteral("timestamp")).toVariant().toLongLong();
        if (ts <= 0) ts = QDateTime::currentMSecsSinceEpoch();
        finalizePendingSend(pendingId, ts);
        registerGiphyAnalytics(giphySentAnalyticsUrl);
        if (m_pendingGifAnalyticsUrl == giphySentAnalyticsUrl) m_pendingGifAnalyticsUrl.clear();
        checkSendResults(res);
    });
}

void MainWindow::startEdit(int idx)
{
    if (!supportsEdits()) return;
    if (!m_convs.contains(m_current) || idx < 0 || idx >= m_convs.value(m_current).msgs.size()) return;
    const Conversation &c = m_convs.value(m_current);
    const Message &m = c.msgs[idx];
    if (!m.canEdit(QDateTime::currentMSecsSinceEpoch())) {
        return;
    }
    if (m_editKey.isEmpty()) {
        m_editDraft = m_input->text();
        m_editDraftRichText = m_input->richText();
    } // keep an already running edit's draft
    m_editKey = c.key;
    m_editTs = m.ts();
    // A multi-line message needs the expanded field, otherwise only one line would be visible.
    // Remember that we opened it ourselves so it is collapsed again when the edit ends.
    if (m.text.contains(QLatin1Char('\n')) && !m_input->isExpanded()) {
        m_input->setExpanded(true);
        m_editExpandedInput = true;
    }
    const ComposerRepresentation editable = composerRepresentation(m, [this](const QString &id) { return displayName(id); });
    m_input->setText(editable.text);
    for (const MentionRange &mention : editable.mentions)
        m_input->applyMentionFormat(mention.start, mention.length, mention.uuid);
    m_input->setCursorPosition(editable.text.size());
    updateEditBar();
    m_input->setFocus();
}

void MainWindow::editLastMessage()
{
    if (!m_input->text().isEmpty() || !m_editKey.isEmpty() || !m_pendingFiles.isEmpty() || !m_convs.contains(m_current))
        return;

    const Conversation &conversation = m_convs.value(m_current);
    const QString selfKey = accountOfChat(conversation.key);
    for (int i = conversation.msgs.size() - 1; i >= 0; --i) {
        const Message &message = conversation.msgs[i];
        if (!message.outgoing || (!selfKey.isEmpty() && effectiveAuthor(conversation, message) != selfKey)) continue;
        bool pending = false;
        for (auto it = m_pendingSends.cbegin(); it != m_pendingSends.cend(); ++it) {
            if (it->conversationKey == conversation.key && it->temporaryTimestamp == message.ts()) {
                pending = true;
                break;
            }
        }
        if (pending) continue;
        startEdit(i);
        return;
    }
}

void MainWindow::cancelEdit(bool restoreDraft)
{
    if (m_editKey.isEmpty()) return;
    m_editKey.clear();
    m_editTs = 0;
    if (restoreDraft) {
        if (!m_editDraftRichText.isEmpty()) m_input->setRichText(m_editDraftRichText);
        else m_input->setText(m_editDraft);
    }
    m_editDraft.clear();
    m_editDraftRichText.clear();
    if (m_editExpandedInput) {
        m_editExpandedInput = false;
        m_input->setExpanded(false);
    }
    updateEditBar();
}

void MainWindow::updateEditBar()
{
    if (m_editKey.isEmpty()) {
        m_editBar->hide();
        return;
    }
    // In the expanded field Enter inserts a line break, so saving goes through the Send button.
    m_editLabel->setText(m_input->isExpanded() ? tr("✎ Editing message – click Send to save, Esc to cancel")
                                               : tr("✎ Editing message – Enter to save, Esc to cancel"));
    m_editBar->show();
}

void MainWindow::sendEdit(const QString &text, const QJsonArray &textStyles, const QList<MentionRange> &mentions)
{
    auto it = m_convs.find(m_editKey);
    if (it == m_convs.end()) {
        cancelEdit();
        return;
    }
    const Conversation c = it.value();
    const QString selfKey = accountOfChat(c.key);
    const int i = findMessage(c, m_editTs, {selfKey});
    if (i < 0) {
        cancelEdit();
        return;
    }
    const Message m = c.msgs[i];
    if (text.isEmpty()) {
        return;
    }
    const QJsonArray mentionParams = mentionCliArguments(mentions);
    if (text == m.text && textStyles == styleRangesToJson(m.textStyles) && mentionParams == mentionCliArguments(m.mentions)) {
        cancelEdit();
        return;
    }
    if (!m.canEdit(QDateTime::currentMSecsSinceEpoch())) {
        cancelEdit();
        return;
    }

    // signal-cli uses `send --edit-timestamp`; the target is the latest revision the
    // peers know (Telegram keeps the original timestamp, see targetTimestampForMessage).
    QJsonObject p{{QStringLiteral("message"), text},
                  {QStringLiteral("editTimestamp"), QJsonValue(targetTimestampForMessage(c.key, m))}};
    if (!textStyles.isEmpty()) p[QStringLiteral("textStyle")] = textStyles;
    if (!mentionParams.isEmpty()) p[QStringLiteral("mention")] = mentionParams;
    if (m.quote.valid && !m.quote.authorKey.isEmpty()) { // an edit keeps the reply it belongs to
        p[QStringLiteral("quoteTimestamp")] = QJsonValue(static_cast<qint64>(m.quote.id));
        p[QStringLiteral("quoteAuthor")] = backendLocalId(m.quote.authorKey);
        p[QStringLiteral("quoteMessage")] = m.quote.text;
    }
    addRecipient(p, c);

    const QString key = c.key;
    const qint64 origTs = m.ts();
    cliForChat(key).call(QStringLiteral("send"), p, [this, key, origTs, selfKey, text, textStyles, mentions](const QJsonValue &res, const QString &err) {
        if (!err.isEmpty()) {
            // The composer is already available; keep the failure visible without replacing its draft.
            return;
        }
        qint64 ts = res.toObject().value(QStringLiteral("timestamp")).toVariant().toLongLong();
        if (ts <= 0) ts = QDateTime::currentMSecsSinceEpoch();
        applyEdit(key, origTs, {selfKey}, text, ts, styleRangesFromJson(textStyles), mentions);
    });
    // The RPC is asynchronous; leave edit mode now so the composer is immediately
    // available for a new message. The callback only updates the original message.
    cancelEdit();
}

void MainWindow::sendReaction(int idx, const QString &emoji)
{
    if (!supportsReactions()) return;
    if (!m_convs.contains(m_current) || idx < 0 || idx >= m_convs.value(m_current).msgs.size()) return;
    const Conversation c = m_convs.value(m_current);
    const Message m = c.msgs[idx];
    if (m.deleted) return;
    const QString author = effectiveAuthor(c, m);
    const QString me = selfKeyForChat(c.key);
    const bool remove = m.reactions.value(me) == emoji; // same emoji again = take it back

    QJsonObject p{{QStringLiteral("emoji"), emoji},
                  {QStringLiteral("targetAuthor"), backendLocalId(author)},
                  {QStringLiteral("targetTimestamp"), QJsonValue(targetTimestampForMessage(c.key, m))},
                  {QStringLiteral("remove"), remove}};
    addRecipient(p, c);

    const QString key = c.key;
    const qint64 ts = m.ts();
    cliForChat(key).call(QStringLiteral("sendReaction"), p, [this, key, ts, author, emoji, remove](const QJsonValue &, const QString &err) {
        if (!err.isEmpty()) {
            return;
        }
        applyReaction(key, ts, {author}, selfKeyForChat(key), remove ? QString() : emoji);
    });
}

// --------------------------------------------------------------- Feature gates

// Telegram edits, reactions and deleting for everyone exist since corvus-gram 1.1.0.
bool MainWindow::supportsTelegramMessageActions() const
{
    if (AccountSession *s = sessionForConversation(m_current))
        if (!s->backendVersion.isEmpty())
            return QVersionNumber::fromString(s->backendVersion) >= QVersionNumber(1, 1, 0);
    return QVersionNumber::fromString(m_backendVersion) >= QVersionNumber(1, 1, 0);
}

// Matrix reactions exist since corvus-matrix 1.3.0.
bool MainWindow::supportsMatrixMessageActions() const
{
    if (AccountSession *s = sessionForConversation(m_current))
        if (!s->backendVersion.isEmpty())
            return QVersionNumber::fromString(s->backendVersion) >= QVersionNumber(1, 3, 0);
    return QVersionNumber::fromString(m_backendVersion) >= QVersionNumber(1, 3, 0);
}

// Signal offers reactions and edits; Matrix offers reactions and edits since
// corvus-matrix 1.3.0. Telegram does since corvus-gram 1.1.0. IRC and XMPP stay
// plain text.
bool MainWindow::supportsReactions() const
{
    const Backends::Kind kind = Backends::kindOfConversation(m_current);
    if (kind == Backends::Kind::Signal) return true;
    if (kind == Backends::Kind::Telegram) return supportsTelegramMessageActions();
    if (kind == Backends::Kind::Matrix) return supportsMatrixMessageActions();
    return false;
}

bool MainWindow::supportsEdits() const
{
    const Backends::Kind kind = Backends::kindOfConversation(m_current);
    if (!isPlainTextBackend(kind)) return true;
    return kind == Backends::Kind::Telegram && supportsTelegramMessageActions();
}

// Signal and Matrix delete for everyone; Telegram does since corvus-gram 1.1.0.
bool MainWindow::supportsRemoteDelete() const
{
    const Backends::Kind kind = Backends::kindOfConversation(m_current);
    if (!isPlainTextBackend(kind)) return true;
    return kind == Backends::Kind::Telegram && supportsTelegramMessageActions();
}

qint64 MainWindow::targetTimestampForMessage(const QString &key, const Message &m) const
{
    return Backends::kindOfConversation(key) == Backends::Kind::Telegram ? m.ts() : m.latestTs();
}

// --------------------------------------------------------------- Polls

// sendPollCreate / sendPollVote / sendPollTerminate exist since corvus-cli 1.4.0.
bool MainWindow::supportsPolls() const
{
    if (AccountSession *s = sessionForConversation(m_current))
        if (!s->backendVersion.isEmpty()) return s->supportsPolls;
    return QVersionNumber::fromString(m_backendVersion) >= QVersionNumber(1, 4, 0);
}

// Contact cards ride on DataMessage.contact: corvus-cli can send and report them since 1.5.0.
bool MainWindow::supportsContacts() const
{
    if (AccountSession *s = sessionForConversation(m_current))
        if (!s->backendVersion.isEmpty()) return s->supportsContacts;
    return QVersionNumber::fromString(m_backendVersion) >= QVersionNumber(1, 5, 0);
}

// ➕ button: the attach menu of the official clients. "Photos & Videos" and "File" open
// the file dialog with the matching filter, "Poll" opens the poll editor and "Contact"
// sends a contact card — both only when the connected backend supports them.
void MainWindow::showAttachMenu()
{
    if (!m_composerConnected || Backends::kindOfConversation(m_current) == Backends::Kind::Irc) return;
    QMenu menu(this);
    menu.setToolTipsVisible(true);

    // One list of both photos and videos, like the official clients' "Photos & videos".
    QAction *photos = menu.addAction(QStringLiteral("🖼 ") + tr("Photos && videos"));
    photos->setToolTip(tr("Attach one or more photos or videos"));
    connect(photos, &QAction::triggered, this, [this] {
        addPendingFiles(QFileDialog::getOpenFileNames(this, tr("Attach photos && videos"), QString(),
                                                      tr("Photos & videos (*.png *.jpg *.jpeg *.gif *.webp *.heic *.bmp *.svg "
                                                         "*.mp4 *.mov *.webm *.mkv *.avi *.m4v *.3gp *.ogv);;"
                                                         "All files (*)")));
    });

    QAction *file = menu.addAction(QStringLiteral("📎 ") + tr("File"));
    file->setToolTip(tr("Attach one or more files"));
    connect(file, &QAction::triggered, this, [this] {
        addPendingFiles(QFileDialog::getOpenFileNames(this, tr("Attach files")));
    });

    QAction *contact = menu.addAction(QStringLiteral("👤 ") + tr("Contact"));
    contact->setToolTip(supportsContacts() ? (m_contacts.isEmpty() ? tr("No contacts known yet")
                                                                  : tr("Send a contact card"))
                                           : tr("The connected backend does not support contact cards"));
    contact->setEnabled(supportsContacts() && !m_contacts.isEmpty());
    connect(contact, &QAction::triggered, this, &MainWindow::sendContactCard);

    QAction *poll = menu.addAction(QStringLiteral("📊 ") + tr("Poll"));
    poll->setToolTip(supportsPolls() ? tr("Create a poll and send it")
                                     : tr("The connected backend does not support polls"));
    poll->setEnabled(supportsPolls());
    connect(poll, &QAction::triggered, this, &MainWindow::createPoll);

    menu.exec(m_attachBtn->mapToGlobal(QPoint(0, m_attachBtn->height() + 4)));
}

// "Contact" of the ➕ menu: pick a contact from the address book and send a contact card
// (DataMessage.contact, like the official clients): name, phone number and, when the
// profile avatar is cached, the avatar image inline. Like a poll the card appears
// immediately as a local preview and is persisted once the send is confirmed.
void MainWindow::sendContactCard()
{
    if (!m_convs.contains(m_current) || !supportsContacts()) return;
    const Conversation c = m_convs.value(m_current);
    if (c.blocked) return;
    if (m_contacts.isEmpty()) return;

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Share a contact"));
    dialog.setModal(true);
    dialog.resize(360, 440);
    auto *lay = new QVBoxLayout(&dialog);
    auto *filter = new QLineEdit(&dialog);
    filter->setPlaceholderText(tr("Search"));
    lay->addWidget(filter);
    auto *list = new QListWidget(&dialog);
    list->setObjectName(QStringLiteral("contactPickerList"));
    lay->addWidget(list, 1);

    QList<QString> keys = m_contacts.keys();
    std::sort(keys.begin(), keys.end(), [this](const QString &a, const QString &b) {
        return m_contacts.value(a).compare(m_contacts.value(b), Qt::CaseInsensitive) < 0;
    });
    for (const QString &key : keys) {
        const QString name = m_contacts.value(key);
        auto *item = new QListWidgetItem(name, list);
        if (key != name) item->setToolTip(key);
        item->setData(Qt::UserRole, key);
    }
    connect(filter, &QLineEdit::textChanged, list, [this, list](const QString &text) {
        const QString needle = text.simplified();
        for (int i = 0; i < list->count(); ++i) {
            QListWidgetItem *item = list->item(i);
            item->setHidden(!needle.isEmpty() && !m_contacts.value(item->data(Qt::UserRole).toString())
                                                          .contains(needle, Qt::CaseInsensitive));
        }
    });
    connect(list, &QListWidget::itemDoubleClicked, &dialog, &QDialog::accept);

    auto *buttons = new QHBoxLayout;
    auto *cancel = new QPushButton(tr("Cancel"), &dialog);
    auto *share = new QPushButton(tr("Share"), &dialog);
    share->setEnabled(false);
    buttons->addStretch(1);
    buttons->addWidget(cancel);
    buttons->addWidget(share);
    lay->addLayout(buttons);

    connect(list, &QListWidget::itemSelectionChanged, share, [list, share] { share->setEnabled(!list->selectedItems().isEmpty()); });
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(share, &QPushButton::clicked, &dialog, &QDialog::accept);
    if (dialog.exec() != QDialog::Accepted || list->selectedItems().isEmpty()) return;

    const QString contactKey = list->selectedItems().first()->data(Qt::UserRole).toString();
    const QString name = m_contacts.value(contactKey);
    if (name.isEmpty()) return;
    // Only real phone numbers ride on the card; a UUID-only contact is shared by name.
    const QString number = resolveKey(contactKey);
    const bool hasNumber = number.startsWith(QLatin1Char('+'));
    // The serviceId lets the recipient open the chat even when we cannot share the number.
    QString uuid;
    if (contactKey.contains(QLatin1Char('-'))) uuid = contactKey; // UUID keys contain dashes
    else for (auto it = m_alias.cbegin(); it != m_alias.cend(); ++it)
        if (it.value() == contactKey) { uuid = it.key(); break; }

    // The avatar comes from the 64 px circular cache; JPEG keeps the card small on the wire.
    QString avatarBase64;
    const auto avatarIt = m_avatars.constFind(contactKey);
    if (avatarIt != m_avatars.constEnd()) {
        const QImage avatarImage = avatarIt->toImage();
        if (!avatarImage.isNull()) {
            QBuffer buffer;
            buffer.open(QIODevice::WriteOnly);
            avatarImage.save(&buffer, "JPEG", 85);
            avatarBase64 = QString::fromLatin1(buffer.data().toBase64());
        }
    }

    QJsonObject p{{QStringLiteral("name"), name}};
    if (hasNumber) p[QStringLiteral("number")] = number;
    if (!uuid.isEmpty()) p[QStringLiteral("uuid")] = uuid;
    if (!avatarBase64.isEmpty()) p[QStringLiteral("avatar")] = avatarBase64;
    addRecipient(p, c);

    // Insert a temporary local contact card before waiting for the backend (like a poll);
    // it is only persisted once the send is confirmed.
    Message preview;
    preview.time = QDateTime::currentDateTime();
    preview.hasContact = true;
    preview.contactName = name;
    preview.contactNumber = hasNumber ? number : QString();
    preview.contactAvatar = avatarBase64;
    preview.outgoing = true;
    preview.authorKey = accountOfChat(c.key);
    preview.expiresInSeconds = c.expirationSeconds;
    preview.orderTs = std::max(preview.ts(), (c.msgs.isEmpty() ? qint64(0) : c.msgs.last().sortTs()) + 1);

    const QString key = c.key;
    const QString pendingId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    PendingSend pending;
    pending.conversationKey = key;
    pending.temporaryTimestamp = preview.ts();
    pending.message = preview;
    m_pendingSends.insert(pendingId, pending);

    m_convs.insertMessage(key, preview, preview.orderTs);
    if (key == m_current) showConversation(true);
    refreshList();

    cliForChat(key).call(QStringLiteral("sendContact"), p, [this, pendingId, key](const QJsonValue &res, const QString &err) {
        auto pendingIt = m_pendingSends.find(pendingId);
        if (pendingIt == m_pendingSends.end()) return;
        if (!err.isEmpty() && !pendingIt->echoReceived) {
            const PendingSend failed = pendingIt.value();
            removePendingPreview(failed);
            m_pendingSends.erase(pendingIt);
            if (SafetyNumber::isUntrustedIdentityError(err)) checkIdentities(key, true);
            return;
        }
        if (pendingIt->echoReceived) {
            m_pendingSends.erase(pendingIt);
            return;
        }
        qint64 ts = res.toObject().value(QStringLiteral("timestamp")).toVariant().toLongLong();
        if (ts <= 0) ts = QDateTime::currentMSecsSinceEpoch();
        finalizePendingSend(pendingId, ts);
        checkSendResults(res);
    });
}

// Click on a contact card: open (or create) the 1:1 chat with that contact, like the
// official clients. Cards without a phone number cannot be opened.
void MainWindow::openContactChat(int idx)
{
    if (!m_convs.contains(m_current) || idx < 0 || idx >= m_convs.value(m_current).msgs.size()) return;
    const Message m = m_convs.value(m_current).msgs[idx];
    if (m.deleted || !m.hasContact) return;
    // Like the official clients: open (or create) the 1:1 chat with the contact on the
    // card. The card may carry only a phone number, only a UUID (Signal hides phone
    // numbers these days) or both — use whichever we have. If a chat already exists
    // under the other identifier (the alias map may have been loaded after that chat
    // was created), open that one instead of creating a duplicate.
    const QString number = resolveKey(m.contactNumber);
    const QString uuid = m.contactUuid;
    QString key;
    if (number.startsWith(QLatin1Char('+'))) key = number;
    else if (!uuid.isEmpty()) key = resolveKey(uuid);
    if (key.isEmpty()) return; // card without any usable identifier: nothing to open
    if (!m_convs.contains(key)) {
        const QString other = key == number ? uuid : number;
        if (!other.isEmpty() && m_convs.contains(other)) key = other;
    }
    conv(key, m.contactName, false);
    openConversation(key);
}

// "Poll" action of the ➕ menu: "New poll" dialog, then the same pending-preview flow as a normal send.
void MainWindow::createPoll()
{
    if (!m_convs.contains(m_current) || !supportsPolls()) return;
    const Conversation c = m_convs.value(m_current);
    if (c.blocked) return;

    PollDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted) return;
    const QString question = dialog.question();
    const QStringList options = dialog.options();
    if (question.isEmpty() || options.size() < 2) return;

    QJsonObject p{{QStringLiteral("question"), question},
                  {QStringLiteral("noMulti"), !dialog.allowMultiple()}};
    QJsonArray optionParams;
    for (const QString &option : options) optionParams.append(option);
    p[QStringLiteral("option")] = optionParams;
    addRecipient(p, c);

    // Insert a temporary local poll message before waiting for the backend (like a
    // text send); it is only persisted once the send is confirmed.
    Message preview;
    preview.time = QDateTime::currentDateTime();
    preview.hasPoll = true;
    preview.poll.question = question;
    preview.poll.options = options;
    preview.poll.allowMultiple = dialog.allowMultiple();
    preview.outgoing = true;
    preview.authorKey = accountOfChat(c.key);
    preview.expiresInSeconds = c.expirationSeconds;
    preview.orderTs = std::max(preview.ts(), (c.msgs.isEmpty() ? qint64(0) : c.msgs.last().sortTs()) + 1);

    const QString key = c.key;
    const QString pendingId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    PendingSend pending;
    pending.conversationKey = key;
    pending.temporaryTimestamp = preview.ts();
    pending.message = preview;
    m_pendingSends.insert(pendingId, pending);

    m_convs.insertMessage(key, preview, preview.orderTs);
    if (key == m_current) showConversation(true);
    refreshList();

    cliForChat(key).call(QStringLiteral("sendPollCreate"), p, [this, pendingId, key](const QJsonValue &res, const QString &err) {
        auto pendingIt = m_pendingSends.find(pendingId);
        if (pendingIt == m_pendingSends.end()) return;
        if (!err.isEmpty() && !pendingIt->echoReceived) {
            const PendingSend failed = pendingIt.value();
            removePendingPreview(failed);
            m_pendingSends.erase(pendingIt);
            if (SafetyNumber::isUntrustedIdentityError(err)) checkIdentities(key, true);
            return;
        }
        if (pendingIt->echoReceived) {
            m_pendingSends.erase(pendingIt);
            return;
        }
        qint64 ts = res.toObject().value(QStringLiteral("timestamp")).toVariant().toLongLong();
        if (ts <= 0) ts = QDateTime::currentMSecsSinceEpoch();
        finalizePendingSend(pendingId, ts);
        checkSendResults(res);
    });
}

// One click on an option row votes, like in the official clients. The vote message
// always carries the full current selection: single choice replaces the vote (clicking
// the chosen option again takes it back), multiple choice toggles the option.
void MainWindow::sendPollVote(int idx, int optionIndex)
{
    if (!m_convs.contains(m_current) || idx < 0 || idx >= m_convs.value(m_current).msgs.size()) return;
    const Conversation c = m_convs.value(m_current);
    const Message m = c.msgs[idx];
    if (m.deleted || !m.hasPoll || m.poll.terminated) return;
    if (optionIndex < 0 || optionIndex >= m.poll.options.size()) return;

    QList<int> indexes = m.poll.voteOf(selfKeyForChat(c.key));
    if (m.poll.allowMultiple) {
        if (indexes.contains(optionIndex)) indexes.removeAll(optionIndex);
        else indexes.append(optionIndex);
        std::sort(indexes.begin(), indexes.end());
    } else {
        indexes = indexes == QList<int>{optionIndex} ? QList<int>() : QList<int>{optionIndex};
    }
    // Like the official clients: every vote counts up from the voter's previous one.
    const QString me = selfKeyForChat(c.key);
    const qint64 voteCount = m.poll.votes.value(me).voteCount + 1;

    QJsonObject p{{QStringLiteral("pollAuthor"), backendLocalId(effectiveAuthor(c, m))},
                  {QStringLiteral("pollTimestamp"), QJsonValue(static_cast<qint64>(m.latestTs()))},
                  {QStringLiteral("voteCount"), QJsonValue(static_cast<qint64>(voteCount))}};
    QJsonArray optionParams;
    for (int index : indexes) optionParams.append(index);
    p[QStringLiteral("option")] = optionParams;
    addRecipient(p, c);

    const QString key = c.key;
    const qint64 ts = m.ts();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    cliForChat(key).call(QStringLiteral("sendPollVote"), p,
               [this, key, ts, indexes, voteCount, now](const QJsonValue &, const QString &err) {
        if (!err.isEmpty()) {
            return;
        }
        applyPollVote(key, ts, {selfKeyForChat(key)}, selfKeyForChat(key), indexes, static_cast<int>(voteCount), now);
    });
}

// "End poll" in the message menu: only the poll's author can do this, like the official clients.
void MainWindow::sendPollTerminate(int idx)
{
    if (!m_convs.contains(m_current) || idx < 0 || idx >= m_convs.value(m_current).msgs.size()) return;
    const Conversation c = m_convs.value(m_current);
    const Message m = c.msgs[idx];
    if (m.deleted || !m.hasPoll || m.poll.terminated || !m.outgoing) return;

    QJsonObject p{{QStringLiteral("pollTimestamp"), QJsonValue(static_cast<qint64>(m.latestTs()))}};
    addRecipient(p, c);

    const QString key = c.key;
    const qint64 ts = m.ts();
    cliForChat(key).call(QStringLiteral("sendPollTerminate"), p, [this, key, ts](const QJsonValue &, const QString &err) {
        if (!err.isEmpty()) {
            return;
        }
        applyPollTerminate(key, ts, {selfKeyForChat(key)});
    });
}

// "View votes…": the poll question and, per option, who voted for it.
void MainWindow::showPollVotes(int idx)
{
    if (!m_convs.contains(m_current) || idx < 0 || idx >= m_convs.value(m_current).msgs.size()) return;
    const Conversation &c = m_convs.value(m_current);
    const Message &m = c.msgs[idx];
    if (!m.hasPoll) return;

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Poll details"));
    dialog.setModal(true);
    dialog.resize(420, 380);
    auto *lay = new QVBoxLayout(&dialog);

    auto *question = new QLabel(m.poll.question, &dialog);
    question->setTextFormat(Qt::PlainText); // the question comes from any group member
    question->setWordWrap(true);
    QFont bold = question->font();
    bold.setBold(true);
    question->setFont(bold);
    lay->addWidget(question);
    lay->addSpacing(6);

    const QList<int> counts = m.poll.optionCounts();
    for (int o = 0; o < m.poll.options.size(); ++o) {
        QStringList voters;
        for (auto it = m.poll.votes.cbegin(); it != m.poll.votes.cend(); ++it)
            if (it.value().optionIndexes.contains(o)) voters << displayName(it.key());
        voters.removeAll(QString());
        std::sort(voters.begin(), voters.end(), [](const QString &a, const QString &b) { return a.compare(b, Qt::CaseInsensitive) < 0; });
        auto *label = new QLabel(&dialog);
        label->setWordWrap(true);
        label->setTextFormat(Qt::RichText);
        label->setText(QStringLiteral("<b>%1</b> — %2<br><span style=\"color: gray;\">%3</span>")
                           .arg(m.poll.options.at(o).toHtmlEscaped())
                           .arg(tr("%n vote(s)", "", counts.value(o, 0)))
                           .arg(voters.isEmpty() ? tr("Nobody") : voters.join(QStringLiteral(", ")).toHtmlEscaped()));
        lay->addWidget(label);
    }
    if (m.poll.votes.isEmpty())
        lay->addWidget(new QLabel(tr("No votes"), &dialog));

    auto *close = new QPushButton(tr("Close"), &dialog);
    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    lay->addWidget(close, 0, Qt::AlignRight);
    dialog.exec();
}

// A vote (own or received) replaces the voter's previous one: the vote with the highest
// voteCount wins, on a tie the later one. An empty selection takes the vote back.
bool MainWindow::applyPollVote(const QString &key, qint64 targetTs, const QStringList &authors, const QString &voter,
                               const QList<int> &optionIndexes, int voteCount, qint64 voteTs)
{
    if (voter.isEmpty()) return false;
    if (!m_convs.contains(key)) return false;
    const Conversation c = m_convs.value(key);
    const int i = findMessage(c, targetTs, authors);
    if (i < 0) return false;
    const Message m = c.msgs.at(i);
    if (m.deleted || !m.hasPoll) return false;
    const QString author = effectiveAuthor(c, m);

    QList<int> indexes;
    for (int index : optionIndexes)
        if (index >= 0 && index < m.poll.options.size()) indexes.append(index);

    PollVote existing = m.poll.votes.value(voter);
    // The vote with the highest voteCount wins; on a tie the later one. A retraction
    // that arrives out of order (lower voteCount than the current vote) is ignored.
    const bool newer = voteCount > existing.voteCount ||
                       (voteCount == existing.voteCount && voteTs >= existing.voteTs);
    if (!newer) return false;
    if (key != m_current) m_view->invalidateConversation(key);

    if (!m_convs.applyPollVote(key, targetTs, author, voter, indexes, voteCount, voteTs)) return false;
    persist(Records::pollVote(key, m.ts(), author, voter, indexes, voteCount, voteTs));

    // Like the official clients: the poll author is told about new votes on their poll.
    const bool voted = !indexes.isEmpty();
    if (voted && author == selfKeyForChat(key) && voter != selfKeyForChat(key) && m_notify.notifications) {
        const auto convIt = m_convs.constFind(key);
        if (convIt != m_convs.constEnd() && !convIt->muted && !(key == m_current && userIsLooking()))
            m_notifier->notify(key, convIt->title, tr("%1 voted in the poll \"%2\"").arg(displayName(voter), m.poll.question),
                               avatarPixmap(*convIt));
    }
    if (key == m_current) showConversation(true);
    return true;
}

bool MainWindow::applyPollTerminate(const QString &key, qint64 targetTs, const QStringList &authors)
{
    if (!m_convs.contains(key)) return false;
    const Conversation c = m_convs.value(key);
    const int i = findMessage(c, targetTs, authors);
    if (i < 0) return false;
    const Message m = c.msgs.at(i);
    if (m.deleted || !m.hasPoll || m.poll.terminated) return false;
    if (key != m_current) m_view->invalidateConversation(key);
    // findMessage already matched the poll author: a terminate from someone else's
    // number/UUID never finds the message and is dropped, like the official clients.
    if (!m_convs.terminatePoll(key, targetTs, resolvedAuthors(authors))) return false;
    persist(Records::pollTerminate(key, m));
    if (key == m_current) showConversation(true);
    return true;
}

// ------------------------------------------------------ Pinned messages

// JSON-RPC commands sendPinMessage / sendUnpinMessage; corvus-cli needs a matching
// update before the backend accepts them (see docs).
void MainWindow::sendPin(int idx, qint64 durationSeconds)
{
    if (!m_convs.contains(m_current) || idx < 0 || idx >= m_convs.value(m_current).msgs.size()) return;
    const Conversation c = m_convs.value(m_current);
    const Message m = c.msgs[idx];
    if (m.deleted || m.viewOnce) return;
    const QString author = effectiveAuthor(c, m);

    QJsonObject p{{QStringLiteral("targetAuthor"), backendLocalId(author)},
                  {QStringLiteral("targetTimestamp"), QJsonValue(static_cast<qint64>(m.latestTs()))},
                  {QStringLiteral("pinDuration"), QJsonValue(durationSeconds)}};
    addRecipient(p, c);

    const QString key = c.key;
    const qint64 ts = m.latestTs();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    cliForChat(key).call(QStringLiteral("sendPinMessage"), p, [this, key, ts, author, durationSeconds, now](const QJsonValue &,
                                                                                                   const QString &err) {
        if (!err.isEmpty()) {
            return;
        }
        applyPin(key, ts, {author}, selfKeyForChat(key), durationSeconds, now);
    });
}

void MainWindow::sendUnpin(int idx)
{
    if (!m_convs.contains(m_current) || idx < 0 || idx >= m_convs.value(m_current).msgs.size()) return;
    const Conversation c = m_convs.value(m_current);
    const Message m = c.msgs[idx];
    PinInfo pin;
    pin.ts = m.latestTs();
    pin.authorKey = effectiveAuthor(c, m);
    sendUnpinFor(pin);
}

void MainWindow::sendUnpinFor(const PinInfo &pin)
{
    if (!m_convs.contains(m_current)) return;
    const Conversation c = m_convs.value(m_current);

    QJsonObject p{{QStringLiteral("targetAuthor"), backendLocalId(pin.authorKey)},
                  {QStringLiteral("targetTimestamp"), QJsonValue(static_cast<qint64>(pin.ts))}};
    addRecipient(p, c);

    const QString key = c.key;
    cliForChat(key).call(QStringLiteral("sendUnpinMessage"), p, [this, key, pin](const QJsonValue &, const QString &err) {
        if (!err.isEmpty()) {
            return;
        }
        applyUnpin(key, pin.ts, {pin.authorKey});
    });
}

QList<PinInfo> MainWindow::activePins(const QString &key) const
{
    // Which pins are still alive is the core's rule (a duration counts from the
    // moment the pin arrived).
    return m_convs.activePins(key, QDateTime::currentMSecsSinceEpoch());
}

void MainWindow::pruneExpiredPins()
{
    // The core drops the pins whose duration ran out and names the chats it changed.
    const QStringList changed = m_convs.prunePins(QDateTime::currentMSecsSinceEpoch());
    // No persist() here: allRecords() is rebuilt from c.pins, so expired pins vanish
    // with the next rewrite, and a crash only resurrects a pin that expires again.
    if (changed.contains(m_current)) showConversation(true);
}

// Options menu of the banner "…" button / right-click: show or unpin one of the pins.
void MainWindow::showPinBannerMenu(const QPoint &globalPos)
{
    if (!m_convs.contains(m_current)) return;
    const Conversation c = m_convs.value(m_current);
    const QList<PinInfo> pins = activePins(m_current);
    if (pins.isEmpty()) return;

    QMenu menu(this);
    for (const PinInfo &pin : pins) {
        const int i = findMessage(c, pin.ts, {pin.authorKey});
        const QString what = i >= 0 ? m_view->pinSnippet(i) : tr("Message not available");
        const QString who = !pin.by.isEmpty() ? displayName(resolveKey(pin.by)) : QString();
        const QString label = who.isEmpty() ? what : QStringLiteral("%1 · %2").arg(who, what);
        QMenu *sub = menu.addMenu(label);
        if (i >= 0)
            sub->addAction(tr("Show message"), this, [this, i] { m_view->scrollToMessage(i); });
        sub->addAction(tr("Unpin"), this, [this, pin] { sendUnpinFor(pin); });
    }
    menu.exec(globalPos);
}

// ----------------------------------------------------------- Attachments

void MainWindow::enqueueThumbCall(const QString &key, const QString &method, const QJsonObject &params,
                                  SignalCli::Callback cb)
{
    ThumbJob job{key, method, params, std::move(cb)};
    if (key == m_current) m_thumbQueue.prepend(std::move(job)); // what the person looks at comes first
    else m_thumbQueue.append(std::move(job));
    pumpThumbQueue();
}

void MainWindow::pumpThumbQueue()
{
    // Each answer is one big base64 line on the backend's single stdout pipe. A few at a time keep
    // the pipe busy; hundreds at once (the photos of a backlog) would delay the messages
    // behind them and pile up their decoded images in memory.
    constexpr int kMaxThumbParallel = 6;
    bool anyRunning = m_cli.isRunning() || m_matrixCli.isRunning() || m_ircCli.isRunning() ||
                      m_xmppCli.isRunning() || m_telegramCli.isRunning(); // the jobs wait for the next connection
    for (AccountSession *s : sessions()) if (s && s->cli && s->cli->isRunning()) anyRunning = true;
    if (!anyRunning) return;
    while (m_thumbInFlight < kMaxThumbParallel && !m_thumbQueue.isEmpty()) {
        // During the catch-up only the open chat is served; the rest follows in endCatchUp().
        int index = -1;
        for (int i = 0; i < m_thumbQueue.size(); ++i) {
            if (!m_catchingUp || m_thumbQueue.at(i).key == m_current) {
                index = i;
                break;
            }
        }
        if (index < 0) return;
        ThumbJob job = m_thumbQueue.takeAt(index);
        ++m_thumbInFlight;
        const int gen = m_thumbGen;
        const QString jobKey = job.key;
        cliForChat(jobKey).call(job.method, job.params,
                   [this, gen, cb = std::move(job.cb)](const QJsonValue &res, const QString &err) {
                       if (gen == m_thumbGen && m_thumbInFlight > 0) --m_thumbInFlight;
                       if (cb) cb(res, err);
                       QTimer::singleShot(0, this, &MainWindow::pumpThumbQueue);
                   });
    }
}

void MainWindow::decodeThumbnailAsync(const QString &encoded, std::function<void(const DecodedThumb &)> done)
{
    QPointer<MainWindow> self(this);
    QThreadPool::globalInstance()->start([self, encoded, done = std::move(done)]() mutable {
        DecodedThumb d;
        const QByteArray data = QByteArray::fromBase64(encoded.toLatin1());
        const QImage img = AttachmentUtil::imageFromData(data);
        if (!img.isNull()) {
            d.ok = true;
            d.size = img.size();
            d.thumb = AttachmentUtil::makeThumbnail(img);
            if (d.thumb.isEmpty()) d.raw = data;
        }
        QMetaObject::invokeMethod(
            qApp, [self, d = std::move(d), done = std::move(done)] {
                if (self) done(d); // the window may be gone when the worker finishes at shutdown
            },
            Qt::QueuedConnection);
    });
}

void MainWindow::fetchThumbnails(const QString &key, qint64 ts, const QString &author, int attempt)
{
    auto it = m_convs.find(key);
    if (it == m_convs.end()) return;
    const Conversation &c = it.value();
    const int mi = findMessage(c, ts, QStringList{author});
    if (mi < 0) return;
    const Message &m = c.msgs[mi];
    if (m.viewOnce) return; // fetching a thumbnail would consume/cache one-time media prematurely
    fetchLinkPreviewThumbnail(key, ts, author, attempt);
    fetchContactAvatar(key, ts, author, attempt);

    for (int a = 0; a < m.attachments.size(); ++a) {
        const Attachment &att = m.attachments[a];
        if (!att.isImage() || !att.thumb.isEmpty() || att.size > kMaxThumbSource) continue;
        // A sticker is fetched by attachment id (corvus-cli 1.6 reports it, F5) or, when the
        // backend reports none, by its pack reference — something fetchable must exist.
        if (att.id.isEmpty() && (!att.isSticker() || att.stickerPackId().isEmpty() || att.stickerId() < 0)) continue;
        const QString token = QStringLiteral("%1|%2|%3|%4").arg(key).arg(ts).arg(author).arg(a);
        if (m_thumbPending.contains(token)) continue;
        m_thumbPending.insert(token);

        QJsonObject p;
        QJsonObject packFallback; // getSticker params, when an installed pack can serve instead
        QString method;
        if (att.isSticker() && att.id.isEmpty()) {
            p = QJsonObject{{QStringLiteral("packId"), att.stickerPackId()},
                            {QStringLiteral("stickerId"), att.stickerId()}};
            method = QStringLiteral("getSticker");
        } else {
            p = QJsonObject{{QStringLiteral("id"), att.id}};
            addRecipient(p, c);
            method = QStringLiteral("getAttachment");
            if (att.isSticker() && !att.stickerPackId().isEmpty() && att.stickerId() >= 0) {
                packFallback = QJsonObject{{QStringLiteral("packId"), att.stickerPackId()},
                                           {QStringLiteral("stickerId"), att.stickerId()}};
            }
        }
        auto apply = [this, key, ts, author, a](const QJsonValue &res) {
            const QJsonObject object = res.toObject();
            QString encoded = object.value(QStringLiteral("data")).toString();
            if (encoded.isEmpty()) encoded = object.value(QStringLiteral("base64")).toString();
            if (encoded.isEmpty() && res.isString()) encoded = res.toString();
            // Decoding and scaling a photo takes tens of milliseconds: not on the GUI thread.
            decodeThumbnailAsync(encoded, [this, key, ts, author, a](const DecodedThumb &d) {
            if (!d.ok || !m_convs.contains(key)) return;
            const Conversation conversation = m_convs.value(key);
            const int i = findMessage(conversation, ts, QStringList{author});
            if (i < 0 || a >= conversation.msgs[i].attachments.size()) return;
            Message mm = conversation.msgs[i];
            if (key != m_current) m_view->invalidateConversation(key);
            Attachment &at = mm.attachments[a];
            at.width = d.size.width();
            at.height = d.size.height();
            // Never fall back to the raw attachment here: a record storing it
            // (up to 30 MB) would exceed the history store's 16 MiB record
            // limit and make the whole history file fail to open. A missing
            // thumbnail only means no preview until the image is opened.
            at.thumb = d.thumb;
            if (!m_convs.replaceMessage(key, ts, QStringList{author}, mm)) return;
            persist(Records::attachmentsUpdate(key, mm));
            if (key == m_current) scheduleConversationRefresh(key);
            });
        };
        enqueueThumbCall(key, method, p,
                   [this, key, ts, author, a, attempt, token, method, id = att.id, packFallback, apply](const QJsonValue &res, const QString &err) {
                       m_thumbPending.remove(token);
                       if (!err.isEmpty()) {
                           if (attempt == 0 && method == QLatin1String("getAttachment")) {
                               // The backend may have parked the file (F4: a sender it does
                               // not count as accepted): ask it to download it. When that
                               // fails too (a sticker sent from another device has no
                               // pointer here), an installed pack serves it.
                               downloadParkedAttachment(key, id,
                                   [this, key, packFallback, apply](const QJsonValue &res2, const QString &err2) {
                                       if (err2.isEmpty()) {
                                           apply(res2);
                                           return;
                                       }
                                       if (packFallback.isEmpty()) return;
                                       cliForChat(key).call(QStringLiteral("getSticker"), packFallback,
                                                  [apply](const QJsonValue &res3, const QString &err3) {
                                                      if (err3.isEmpty()) apply(res3);
                                                  });
                                   });
                           }
                           // the backend may still be downloading the image: retry a few times
                           if (attempt < 3)
                               QTimer::singleShot(2000 * (attempt + 1), this,
                                                  [this, key, ts, author, attempt] { fetchThumbnails(key, ts, author, attempt + 1); });
                           return;
                       }
                       apply(res);
                   });
    }
}

// The backend downloaded an attachment in its background worker (F4): the thumbnails that
// gave up on it can try again — the file is there now, and getAttachment serves it.
void MainWindow::onAttachmentDownloaded(const QString &id)
{
    if (id.isEmpty()) return;
    // The backend reports every attachment it finishes (photos and videos of the backlog:
    // hundreds in a row). Searching the whole history for each one made the catch-up crawl, so
    // the ids are collected and the history is searched once per interval for all of them.
    m_downloadedIds.insert(id);
    if (!m_downloadedScanTimer.isActive()) m_downloadedScanTimer.start(500);
}

void MainWindow::scanDownloadedAttachments()
{
    const QSet<QString> ids = std::exchange(m_downloadedIds, QSet<QString>());
    if (ids.isEmpty()) return;
    struct Target {
        QString key;
        qint64 ts;
        QString author;
    };
    QList<Target> targets;
    for (auto it = m_convs.constBegin(); it != m_convs.constEnd(); ++it) {
        const Conversation &c = it.value();
        for (const Message &m : c.msgs) {
            if (m.attachments.isEmpty()) continue;
            for (const Attachment &att : m.attachments) {
                if (att.isImage() && att.thumb.isEmpty() && ids.contains(att.id)) {
                    targets.append({it.key(), m.ts(), effectiveAuthor(c, m)});
                    break;
                }
            }
        }
    }
    for (const Target &t : std::as_const(targets)) fetchThumbnails(t.key, t.ts, t.author);
}

// A message request's attachments were parked on the backend (F4): nothing was downloaded
// for a sender the user had not accepted. Now that the request is accepted, they are fetched
// for real; downloadAttachment picks up the pointers the backend kept for exactly this.
void MainWindow::fetchRequestAttachments(const QString &key)
{
    const auto it = m_convs.constFind(key);
    if (it == m_convs.constEnd()) return;
    const Conversation &c = it.value();
    for (const Message &m : c.msgs) {
        for (const Attachment &att : m.attachments) {
            if (att.id.isEmpty() || !att.isImage() || !att.thumb.isEmpty()) continue;
            const QString author = effectiveAuthor(c, m);
            const qint64 ts = m.ts();
            cliForChat(key).call(QStringLiteral("downloadAttachment"), QJsonObject{{QStringLiteral("id"), att.id}},
                       [this, key, ts, author](const QJsonValue &, const QString &err) {
                           if (!err.isEmpty()) return; // a missing pointer keeps the placeholder
                           fetchThumbnails(key, ts, author);
                       });
        }
    }
}

// The backend's stored copy of an attachment is removed (F1): expired, deleted for me,
// view-once opened, chat deleted. Fire-and-forget — a failure only means the file stays,
// like the local copies the client used to remove best-effort before.
void MainWindow::deleteAttachmentFiles(const QList<Attachment> &attachments, const QString &key)
{
    for (const Attachment &att : attachments) {
        if (att.id.isEmpty()) continue;
        cliForChat(key.isEmpty() ? m_current : key).call(QStringLiteral("deleteAttachment"), QJsonObject{{QStringLiteral("id"), att.id}},
                   [this](const QJsonValue &, const QString &err) {
                       if (!err.isEmpty()) qWarning() << "Could not delete an attachment:" << err;
                   });
    }
}

void MainWindow::loadAnimatedAttachment(int messageIndex, int attachmentIndex)
{
    if (!m_convs.contains(m_current) || messageIndex < 0 || messageIndex >= m_convs.value(m_current).msgs.size()) return;
    const Conversation &conversation = m_convs.value(m_current);
    const Message &message = conversation.msgs[messageIndex];
    if (attachmentIndex < 0 || attachmentIndex >= message.attachments.size()) return;
    const Attachment attachment = message.attachments[attachmentIndex];
    // GIFs and stickers (animated WebP) play in the chat; everything else stays static.
    if ((!attachment.isGif() && !attachment.isSticker()) || attachment.size > kMaxThumbSource) return;

    const QString key = conversation.key;
    const QString author = effectiveAuthor(conversation, message);
    const qint64 timestamp = message.ts();
    const QString token = QStringLiteral("%1|%2|%3|%4").arg(key).arg(timestamp).arg(author).arg(attachmentIndex);
    if (m_gifPending.contains(token) || m_view->hasAnimatedAttachment(messageIndex, attachmentIndex)) return;
    m_gifPending.insert(token);

    fetchAttachmentData(key, attachment, [this, key, author, timestamp, attachmentIndex, token]
                        (const QByteArray &data, const QString &error) {
        m_gifPending.remove(token);
        if (!error.isEmpty() || data.isEmpty()) return;
        QTimer::singleShot(0, this, [this, key, author, timestamp, attachmentIndex, data] {
            if (m_current != key || !m_convs.contains(key)) return;
            const int index = findMessage(m_convs.value(key), timestamp, {author});
            if (index >= 0) m_view->setAnimatedAttachment(index, attachmentIndex, data);
        });
    });
}

void MainWindow::fetchAttachmentData(const QString &key, const Attachment &att,
                                     std::function<void(const QByteArray &, const QString &)> cb)
{
    if (!att.path.isEmpty() && QFileInfo::exists(att.path)) {
        QFile f(att.path);
        if (f.open(QIODevice::ReadOnly)) {
            cb(f.readAll(), QString());
            return;
        }
    }
    auto decode = [cb](const QJsonValue &res) {
        const QJsonObject object = res.toObject();
        QString encoded = object.value(QStringLiteral("data")).toString();
        if (encoded.isEmpty()) encoded = object.value(QStringLiteral("base64")).toString();
        if (encoded.isEmpty() && res.isString()) encoded = res.toString();
        cb(QByteArray::fromBase64(encoded.toLatin1()), QString());
    };
    // A received sticker with an attachment id (corvus-cli 1.6, F5) is fetched like any other
    // attachment: getAttachment serves exactly the image the sender sent. getSticker only
    // knows installed packs; it stays the path for backends that report no id.
    if (att.isSticker() && att.id.isEmpty()) {
        if (att.stickerPackId().isEmpty() || att.stickerId() < 0) {
            cb({}, tr("This sticker reference is invalid."));
            return;
        }
        QJsonObject p{{QStringLiteral("packId"), att.stickerPackId()},
                      {QStringLiteral("stickerId"), att.stickerId()}};
        cliForChat(key).call(QStringLiteral("getSticker"), p, [decode, cb](const QJsonValue &res, const QString &err) {
            if (!err.isEmpty()) {
                cb({}, err);
                return;
            }
            decode(res);
        });
        return;
    }
    if (att.id.isEmpty() || !m_convs.contains(key)) {
        cb({}, tr("The attachment is no longer available."));
        return;
    }
    QJsonObject p{{QStringLiteral("id"), att.id}};
    addRecipient(p, m_convs.value(key));
    // The image may not be stored under the id (a sticker sent from another device has no
    // local copy, or it was swept): an installed pack serves it instead.
    QJsonObject packFallback;
    if (att.isSticker() && !att.stickerPackId().isEmpty() && att.stickerId() >= 0) {
        packFallback = QJsonObject{{QStringLiteral("packId"), att.stickerPackId()},
                                   {QStringLiteral("stickerId"), att.stickerId()}};
    }
    cliForChat(key).call(QStringLiteral("getAttachment"), p,
               [this, key, id = att.id, decode, cb, packFallback](const QJsonValue &res, const QString &err) {
        if (!err.isEmpty()) {
            // The backend may have parked the file (F4): ask it to download it first.
            downloadParkedAttachment(key, id,
                [this, key, err, decode, cb, packFallback](const QJsonValue &res2, const QString &err2) {
                    if (err2.isEmpty()) {
                        decode(res2);
                        return;
                    }
                    if (!packFallback.isEmpty()) {
                        cliForChat(key).call(QStringLiteral("getSticker"), packFallback,
                                   [decode, cb](const QJsonValue &res3, const QString &err3) {
                                       if (err3.isEmpty()) decode(res3);
                                       else cb({}, err3);
                                   });
                        return;
                    }
                    cb({}, err);
                });
            return;
        }
        decode(res);
    });
}

// The backend parks the attachments (and sticker images) of senders it does not count as
// accepted (F4), and its contact sets can miss long-standing chat partners: in an established
// chat nothing else would ever fetch those pointers. An open message request is left alone —
// accepting it fetches its attachments (fetchRequestAttachments).
void MainWindow::downloadParkedAttachment(const QString &key, const QString &id,
                                          std::function<void(const QJsonValue &, const QString &)> cb)
{
    if (id.isEmpty() || m_hiddenContacts.contains(key)) {
        cb({}, tr("The attachment is no longer available."));
        return;
    }
    cliForChat(key).call(QStringLiteral("downloadAttachment"), QJsonObject{{QStringLiteral("id"), id}}, cb);
}

void MainWindow::consumeViewOnce(const QString &key, qint64 timestamp, const QString &author, bool expired)
{
    if (!m_convs.contains(key)) return;
    const Conversation conversation = m_convs.value(key);
    const int index = findMessage(conversation, timestamp, QStringList{author});
    if (index < 0) return;
    Message message = conversation.msgs.at(index);
    if (!message.viewOnce || message.viewOnceViewed || message.viewOnceExpired) return;
    if (key != m_current) m_view->invalidateConversation(key);

    // Remove signal-cli's downloaded copy as best-effort, then persist only the consumed state.
    for (const Attachment &attachment : std::as_const(message.attachments)) {
        if (!attachment.path.isEmpty()) QFile::remove(attachment.path);
    }
    deleteAttachmentFiles(message.attachments, conversation.key); // the backend's stored copy goes too (F1)
    message.viewOnceViewed = !expired;
    message.viewOnceExpired = expired;
    message.attachments.clear();
    message.text.clear();
    message.textStyles.clear();
    message.mentions.clear();
    message.quote = Quote();
    if (!m_convs.replaceMessage(key, timestamp, QStringList{author}, message)) return;
    persist(Records::viewOnceUpdate(key, message));

    if (!expired) {
        QJsonObject receipt{{QStringLiteral("recipient"), backendLocalId(author)},
                            {QStringLiteral("targetTimestamps"), QJsonArray{QJsonValue(static_cast<qint64>(timestamp))}},
                            {QStringLiteral("type"), QStringLiteral("viewed")}};
        cliForChat(key).call(QStringLiteral("sendReceipt"), receipt, [this](const QJsonValue &, const QString &err) {
            if (!err.isEmpty()) qWarning() << "Could not send View Once viewed receipt:" << err;
        });
    }
    if (m_current == key) showConversation(true);
    refreshList();
}

void MainWindow::openAttachment(int msgIdx, int attIdx)
{
    if (!m_convs.contains(m_current)) return;
    const Conversation &c = m_convs.value(m_current);
    if (msgIdx < 0 || msgIdx >= c.msgs.size() || attIdx < 0 || attIdx >= c.msgs[msgIdx].attachments.size()) return;
    const Message selectedMessage = c.msgs[msgIdx];
    const Attachment att = selectedMessage.attachments[attIdx];
    const QString viewerName = selectedMessage.viewOnce ? tr("View Once photo")
                                                        : AttachmentUtil::displayFileName(att, selectedMessage.time);
    const QString key = m_current;

    if (selectedMessage.viewOnce) {
        if (selectedMessage.outgoing || selectedMessage.viewOnceViewed || selectedMessage.viewOnceExpired || attIdx != 0)
            return;
        const QString author = effectiveAuthor(c, selectedMessage);
        const qint64 timestamp = selectedMessage.ts();
        const QString token = QStringLiteral("%1|%2|%3").arg(key).arg(timestamp).arg(author);
        if (m_viewOnceOpening.contains(token)) return;
        m_viewOnceOpening.insert(token);
        fetchAttachmentData(key, att, [this, key, author, timestamp, token, viewerName, att]
                            (const QByteArray &data, const QString &error) {
            m_viewOnceOpening.remove(token);
            if (m_current != key || !m_convs.contains(key)) return;
            if (!error.isEmpty() || data.isEmpty() || QImage::fromData(data).isNull()) {
                return;
            }
            auto *viewer = new ImageViewer(data, viewerName, this, false);
            if (!viewer->isValid()) {
                delete viewer;
                return;
            }
            viewer->setAttribute(Qt::WA_DeleteOnClose);
            consumeViewOnce(key, timestamp, author, false);
            viewer->show();
            viewer->raise();
            viewer->activateWindow();
        });
        return;
    }

    if (att.isAudio()) {
        toggleAudioAttachment(msgIdx, attIdx);
        return;
    }

    if (att.isVideo()) {
        if (m_view->isVideoLoading(msgIdx, attIdx)) return;
        const Message message = c.msgs[msgIdx];
        const QString author = effectiveAuthor(c, message);
        const qint64 timestamp = message.ts();
        m_view->setVideoLoading(msgIdx, attIdx, true);
        fetchAttachmentData(key, att, [this, key, author, timestamp, attIdx, att]
                            (const QByteArray &data, const QString &error) {
            if (m_current != key || !m_convs.contains(key)) return;
            const int index = findMessage(m_convs.value(key), timestamp, {author});
            if (index < 0 || attIdx >= m_convs.value(key).msgs[index].attachments.size()) return;
            m_view->setVideoLoading(index, attIdx, false);
            if (!error.isEmpty() || data.isEmpty()) {
                return;
            }
            if (!m_tmp.isValid()) {
                return;
            }
            QString suffix = QFileInfo(att.filename).suffix();
            if (suffix.isEmpty()) suffix = QMimeDatabase().mimeTypeForName(att.contentType).preferredSuffix();
            // The decoder needs a real extension; fall back to the container the
            // attachment was classified as.
            if (suffix.isEmpty()) suffix = QStringLiteral("webm");
            const QString path = m_tmp.path() + QStringLiteral("/video-") +
                                 QUuid::createUuid().toString(QUuid::WithoutBraces) +
                                 (suffix.isEmpty() ? QString() : QStringLiteral(".") + suffix);
            QFile file(path);
            if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) {
                return;
            }
            file.close();
            m_view->openVideoAttachment(index, attIdx, path);
        });
        return;
    }

    // Allowlist, whatever the sender claims the content type to be: an executable
    // disguised as "image/png" must not pass because of the claimed type.
    if (!AttachmentUtil::isSafeToOpen(att)) {
        saveAttachment(msgIdx, attIdx);
        return;
    }

    fetchAttachmentData(key, att, [this, att, viewerName](const QByteArray &data, const QString &err) {
        if (!err.isEmpty()) {
            if (att.isImage() && !att.thumb.isEmpty()) { // fall back to the stored preview
                auto *viewer = new ImageViewer(att.thumb, viewerName, this);
                connect(viewer, &ImageViewer::saved, this, &MainWindow::showSavedToast);
                viewer->setAttribute(Qt::WA_DeleteOnClose);
                viewer->show();
                viewer->raise();
                viewer->activateWindow();
            } else {
                QMessageBox::warning(this, tr("Attachment"), err);
            }
            return;
        }
        if (att.isImage()) {
            auto *viewer = new ImageViewer(data, viewerName, this);
            connect(viewer, &ImageViewer::saved, this, &MainWindow::showSavedToast);
            if (viewer->isValid()) {
                viewer->setAttribute(Qt::WA_DeleteOnClose);
                viewer->show();
                viewer->raise();
                viewer->activateWindow();
                return;
            }
            delete viewer;
            // A file the sender claimed is an image but that no decoder accepts must
            // never fall through to the system "open" handler: it can be an executable
            // in disguise, and the OS would run its default handler for the name.
            QMessageBox::warning(this, tr("Attachment"),
                                 tr("“%1” cannot be displayed as an image. Use “Save …” from the message menu to store it.")
                                     .arg(viewerName.toHtmlEscaped()));
            return;
        }
        if (!AttachmentUtil::isSafeToOpen(att, true)) return;
        if (!m_tmp.isValid()) {
            QMessageBox::warning(this, tr("Attachment"), tr("No temporary directory available."));
            return;
        }
        static int counter = 0;
        // Normalized: no NTFS stream separator, trailing dots/spaces or bidi controls.
        QString name = AttachmentUtil::normalizedFileName(att.filename);
        if (name.isEmpty()) name = QStringLiteral("attachment") + QLatin1Char('.') + QMimeDatabase().mimeTypeForName(att.contentType).preferredSuffix();
        const QString dir = m_tmp.path() + QLatin1Char('/') + QString::number(++counter);
        QDir().mkpath(dir);
        const QString path = dir + QLatin1Char('/') + name;
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size()) {
            QMessageBox::warning(this, tr("Attachment"), tr("The file could not be written."));
            return;
        }
        f.close();
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    });
}

void MainWindow::toggleAudioAttachment(int msgIdx, int attIdx)
{
    if (!m_convs.contains(m_current)) return;
    const Conversation &conversation = m_convs.value(m_current);
    if (msgIdx < 0 || msgIdx >= conversation.msgs.size() || attIdx < 0 ||
        attIdx >= conversation.msgs[msgIdx].attachments.size()) return;
    const Message &message = conversation.msgs[msgIdx];
    const Attachment attachment = message.attachments[attIdx];
    if (!attachment.isAudio()) return;

    const bool sameClip = m_audioKey == conversation.key && m_audioMessageTs == message.ts() &&
                          m_audioAttachmentIndex == attIdx;
    if (sameClip && m_audioLoading) return;
    if (sameClip && m_audioPlayer->source().isValid()) {
        if (m_audioPlayer->playbackState() == QMediaPlayer::PlayingState) {
            m_audioPlayer->pause();
        } else {
            if (m_audioDurationMs > 0 && m_audioPositionMs >= m_audioDurationMs)
                m_audioPlayer->setPosition(0);
            m_audioPlayer->play();
        }
        return;
    }

    m_audioPlayer->stop();
    m_audioPlayer->setSource(QUrl());
    m_audioKey = conversation.key;
    m_audioMessageTs = message.ts();
    m_audioAttachmentIndex = attIdx;
    m_audioPositionMs = 0;
    m_audioDurationMs = 0;
    m_audioLoading = true;
    updateAudioPlaybackView();

    fetchAttachmentData(conversation.key, attachment,
                        [this, key = conversation.key, timestamp = message.ts(), attIdx, attachment]
                        (const QByteArray &data, const QString &error) {
        if (m_audioKey != key || m_audioMessageTs != timestamp || m_audioAttachmentIndex != attIdx) return;
        if (!error.isEmpty() || data.isEmpty()) {
            m_audioLoading = false;
            updateAudioPlaybackView();
            return;
        }

        QString suffix = QFileInfo(attachment.filename).suffix();
        if (suffix.isEmpty()) suffix = QMimeDatabase().mimeTypeForName(attachment.contentType).preferredSuffix();
        // The decoder needs a real extension; voice clips are opus in an ogg container.
        if (suffix.isEmpty()) suffix = QStringLiteral("ogg");
        const QString path = m_tmp.path() + QStringLiteral("/audio-") +
                             QUuid::createUuid().toString(QUuid::WithoutBraces) +
                             (suffix.isEmpty() ? QString() : QStringLiteral(".") + suffix);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) {
            m_audioLoading = false;
            updateAudioPlaybackView();
            return;
        }
        file.close();
        m_audioLoading = false;
        m_audioPositionMs = 0;
        m_audioDurationMs = 0;
        // A missing audio service should not block startup or history unlock.
        if (!m_audioOutput) {
            m_audioOutput = new QAudioOutput(this);
            m_audioPlayer->setAudioOutput(m_audioOutput);
        }
        m_audioPlayer->setSource(QUrl::fromLocalFile(path));
        m_audioPlayer->play();
        updateAudioPlaybackView();
    });
}

void MainWindow::updateAudioPlaybackView()
{
    if (!m_view || !m_convs.contains(m_current) || m_audioKey != m_current || m_audioMessageTs <= 0 ||
        m_audioAttachmentIndex < 0) {
        if (m_view) m_view->setAudioPlayback(-1, -1, false, false, 0, 0);
        return;
    }
    const int index = findMessage(m_convs.value(m_current), m_audioMessageTs, {});
    if (index < 0 || m_audioAttachmentIndex >= m_convs.value(m_current).msgs[index].attachments.size()) {
        m_view->setAudioPlayback(-1, -1, false, false, 0, 0);
        return;
    }
    m_view->setAudioPlayback(index, m_audioAttachmentIndex, m_audioLoading,
                             m_audioPlayer->playbackState() == QMediaPlayer::PlayingState,
                             m_audioPositionMs, m_audioDurationMs);
}

void MainWindow::saveAttachment(int msgIdx, int attIdx)
{
    if (!m_convs.contains(m_current)) return;
    const Conversation &c = m_convs.value(m_current);
    if (msgIdx < 0 || msgIdx >= c.msgs.size() || attIdx < 0 || attIdx >= c.msgs[msgIdx].attachments.size()) return;
    if (c.msgs[msgIdx].viewOnce) return;
    const Attachment att = c.msgs[msgIdx].attachments[attIdx];
    const QString suggestedName = AttachmentUtil::displayFileName(att, c.msgs[msgIdx].time);

    fetchAttachmentData(m_current, att, [this, att, suggestedName](const QByteArray &data, const QString &err) {
        if (!err.isEmpty()) {
            QMessageBox::warning(this, tr("Attachment"), err);
            return;
        }
        const QString path = QFileDialog::getSaveFileName(this, tr("Save attachment"), suggestedName);
        if (path.isEmpty()) return;
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size()) {
            QMessageBox::warning(this, tr("Attachment"), tr("The file could not be written."));
            return;
        }
        f.close();
        showSavedToast(path);
    });
}

// --------------------------------------------------- Updating the backend (corvus-cli)

// --- Accounts menu -------------------------------------------------------------------

// Rebuilds the Accounts menu from what is installed and switched on. Called on
// every change, so a backend that is missing or off is not listed at all.
void MainWindow::openAccountsDialog()
{
    if (!m_accountsDialog) {
        m_accountsDialog = new AccountsDialog(this);
        m_accountsDialog->setAttribute(Qt::WA_DeleteOnClose);
        // Queued: the dialog rebuilds its rows from refreshAccountsMenu(), which clears
        // the tree; doing that inside the itemChanged signal would delete the emitting item.
        connect(m_accountsDialog, &AccountsDialog::enabledChanged, this,
                [this](const QString &key, bool enabled) { enableAccount(key, enabled); },
                Qt::QueuedConnection);
        connect(m_accountsDialog, &AccountsDialog::removeRequested, this,
                [this](const QString &key) { removeAccountKey(key); });
        connect(m_accountsDialog, &AccountsDialog::addRequested, this,
                [this](const QString &backend) {
                    addAccountForBackend(backendKind(backend));
                });
    }
    QList<AccountsDialog::Row> rows;
    for (AccountSession *s : sessions()) {
        const auto kind = backendKind(s->backend);
        AccountsDialog::Row row;
        row.key = s->key;
        row.backend = s->backend;
        row.accountId = s->accountId;
        row.enabled = s->enabled;
        row.available = !Backends::resolve(kind).isEmpty();
        row.status = s->statusText;
        rows.append(row);
    }
    m_accountsDialog->setRows(rows);
    m_accountsDialog->show();
    m_accountsDialog->raise();
    m_accountsDialog->activateWindow();
}

void MainWindow::refreshAccountsMenu()
{
    if (!m_accountsMenu) return;
    m_accountsMenu->clear();
    m_accountsMenu->addAction(tr("Accounts overview …"), this, &MainWindow::openAccountsDialog);
    m_accountsMenu->addSeparator();

    for (const Backends::Kind kind : Backends::all()) {
        const QString path = Backends::resolve(kind);
        if (path.isEmpty()) continue;
        const QString backend = Backends::id(kind);
        const bool on = Backends::enabled(kind);
        const QList<Accounts::Entry> entries = Accounts::forBackend(backend);

        const QString title = !on ? tr("%1 — turned off").arg(Backends::name(kind))
                                  : entries.isEmpty()
                                        ? tr("%1 — no account").arg(Backends::name(kind))
                                        : tr("%1 — %2 account(s)").arg(Backends::name(kind)).arg(entries.size());
        QMenu *sub = m_accountsMenu->addMenu(title);
        sub->setObjectName(QStringLiteral("accountsMenu-") + backend);

        QAction *use = sub->addAction(tr("Use this backend"));
        use->setObjectName(QStringLiteral("useBackend-") + backend);
        use->setCheckable(true);
        use->setChecked(on);
        connect(use, &QAction::triggered, this,
                [this, kind](bool checked) { setBackendEnabled(kind, checked); });

        if (!on) {
            QAction *hidden = sub->addAction(tr("Its chats stay hidden until it is on"));
            hidden->setEnabled(false);
        } else {
            const QString primary = primaryAccountKey(kind);
            if (kind == Backends::Kind::Matrix) {
                QAction *verify = sub->addAction(tr("Verify this device …"));
                verify->setObjectName(QStringLiteral("verifyDevice-") + backend);
                verify->setEnabled(!primary.isEmpty());
                connect(verify, &QAction::triggered, this, &MainWindow::verifyMatrixDevice);
            }
            for (const Accounts::Entry &entry : entries) {
                AccountSession *s = session(entry.key);
                const QString status = s ? s->statusText : tr("Off");
                QMenu *accountMenu = sub->addMenu(
                    tr("%1  [%2]%3").arg(SignalCli::maskNumbers(entry.accountId), status,
                                         entry.enabled ? QString() : tr(" — off")));
                accountMenu->setObjectName(QStringLiteral("account-") + entry.key);
                accountMenu->setEnabled(!path.isEmpty());
                QAction *toggle = accountMenu->addAction(tr("Enabled"));
                toggle->setObjectName(QStringLiteral("accountEnabled-") + entry.key);
                toggle->setCheckable(true);
                toggle->setChecked(entry.enabled);
                // Queued: enableAccount() rebuilds this menu, which would delete the
                // action while its own triggered signal is still being delivered.
                connect(toggle, &QAction::triggered, this,
                        [this, key = entry.key](bool checked) { enableAccount(key, checked); },
                        Qt::QueuedConnection);
                QAction *accountProfile = accountMenu->addAction(tr("Profile …"), this,
                                                                   [this, kind, key = entry.key] { openProfile(kind, key); });
                accountProfile->setObjectName(QStringLiteral("profile-") + entry.key);
                if (kind == Backends::Kind::Xmpp) {
                    QAction *noPlaintext = accountMenu->addAction(tr("Never send unencrypted"));
                    noPlaintext->setObjectName(QStringLiteral("accountPlaintext-") + entry.key);
                    noPlaintext->setCheckable(true);
                    noPlaintext->setChecked(QSettings().value(xmppPlaintextBlockedKey(entry.accountId), false).toBool());
                    connect(noPlaintext, &QAction::triggered, this,
                            [accountId = entry.accountId](bool checked) {
                        QSettings().setValue(xmppPlaintextBlockedKey(accountId), checked);
                    }, Qt::QueuedConnection);
                }
                QAction *connectNow = accountMenu->addAction(tr("Connect"));
                connectNow->setEnabled(entry.enabled && on);
                connect(connectNow, &QAction::triggered, this, [this, key = entry.key] {
                    if (AccountSession *target = session(key)) connectSession(target);
                });
                QAction *remove = accountMenu->addAction(tr("Remove account …"));
                remove->setObjectName(QStringLiteral("removeAccount-") + entry.key);
                connect(remove, &QAction::triggered, this,
                        [this, key = entry.key] { removeAccountKey(key); });
            }
            sub->addSeparator();
            sub->addAction(tr("Add account …"), this,
                           [this, kind] { addAccountForBackend(kind); })->setObjectName(QStringLiteral("addAccount-") + backend);
            QAction *remove = sub->addAction(tr("Remove account …"));
            remove->setObjectName(QStringLiteral("removeAccount-") + backend);
            remove->setEnabled(!primary.isEmpty());
            connect(remove, &QAction::triggered, this,
                    [this, kind] { removeBackendAccount(static_cast<int>(kind)); });
        }
        sub->addSeparator();
        sub->addAction(tr("Choose program …"), this, [this, kind] { chooseBackend(kind); });
    }

    m_accountsMenu->addSeparator();
    m_accountsMenu->addAction(tr("Backend settings …"), this,
                              [this] { openSettings(int(SettingsDialog::Advanced)); });

    if (m_accountFilter) {
        const QString selected = m_accountFilter->currentData().toString();
        QSignalBlocker blocker(m_accountFilter);
        m_accountFilter->clear();
        m_accountFilter->addItem(tr("All accounts"), QString());
        for (AccountSession *s : sessions()) {
            const auto kind = backendKind(s->backend);
            const QString label = tr("%1 — %2").arg(Backends::name(kind), SignalCli::maskNumbers(s->accountId));
            m_accountFilter->addItem(label, s->key);
        }
        const int index = m_accountFilter->findData(selected);
        m_accountFilter->setCurrentIndex(index >= 0 ? index : 0);
    }
    if (m_accountsDialog) {
        QList<AccountsDialog::Row> rows;
        for (AccountSession *s : sessions()) {
            const auto kind = backendKind(s->backend);
            AccountsDialog::Row row;
            row.key = s->key;
            row.backend = s->backend;
            row.accountId = s->accountId;
            row.enabled = s->enabled;
            row.available = !Backends::resolve(kind).isEmpty();
            row.status = s->statusText;
            rows.append(row);
        }
        m_accountsDialog->setRows(rows);
    }
    updateChatMenuActions();
}

void MainWindow::turnOffBackend(Backends::Kind which)
{
    const QString backend = Backends::id(which);
    for (AccountSession *s : sessions()) {
        if (!s || s->backend != backend) continue;
        if (s->cli) s->cli->stop();
        s->connected = false;
        s->status = QStringLiteral("off");
        s->statusText = tr("Backend turned off");
    }
    if (which == Backends::Kind::Matrix) m_matrixAccount.clear();
    if (which == Backends::Kind::Irc) m_ircAccount.clear();
    if (which == Backends::Kind::Xmpp) m_xmppAccount.clear();
    if (which == Backends::Kind::Telegram) m_telegramAccount.clear();
    if (Backends::kindOfConversation(m_current) == which) {
        m_current.clear();
        m_input->clear();
        m_replyQuote = Quote();
        m_pendingFiles.clear();
        m_pendingGifAnalyticsUrl.clear();
        updateReplyBar();
        updateAttachBar();
    }
    if (m_backend == which) {
        for (const Backends::Kind other : Backends::all()) {
            if (other == which || !Backends::enabled(other)) continue;
            if (primaryAccountKey(other).isEmpty()) continue;
            m_backend = other;
            Backends::setActive(other);
            break;
        }
        setConnected(!primaryAccountKey(m_backend).isEmpty() &&
                     session(activeAccountKey()) && session(activeAccountKey())->connected);
    }
    refreshList();
    showConversation();
    refreshAccountsMenu();
}

void MainWindow::setBackendEnabled(Backends::Kind which, bool on)
{
    if (on == Backends::enabled(which)) return;
    Backends::setEnabled(which, on);
    if (!on) {
        turnOffBackend(which);
    } else {
        connectBackend(which);
    }
    refreshList();
    refreshAccountsMenu();
    updateChatMenuActions();
    syncSettingsDialog();
}

void MainWindow::enableAccount(const QString &accountKey, bool on)
{
    AccountSession *s = session(accountKey);
    Accounts::setEnabled(accountKey, on);
    if (!s) return;
    s->enabled = on;
    if (!on) {
        if (s->cli) s->cli->stop();
        ++s->connectGen;
        s->connected = false;
        refreshSessionStatus(s);
        if (activeAccountKey() == accountKey) {
            setConnected(false);
            for (const QString &key : m_sessionOrder) {
                AccountSession *next = session(key);
                if (next && next != s && next->enabled && next->connected) {
                    m_activeAccountKey = key;
                    setConnected(true);
                    m_view->setSelfKey(selfKeyForChat(Accounts::chatKey(key, next->accountId)));
                    break;
                }
            }
        }
    } else {
        refreshSessionStatus(s);
        connectSession(s);
    }
    refreshAccountsMenu();
    refreshList();
    syncSettingsDialog();
}

void MainWindow::removeAccountKey(const QString &accountKey)
{
    AccountSession *s = session(accountKey);
    if (!s || !s->cli || s->removing || m_wiping) return;
    const auto kind = backendKind(s->backend);
    const QString account = s->accountId;
    const QString program = Backends::resolve(kind);
    if (QSettings().value(QStringLiteral("accounts/pendingCleanup/") + accountKey).toBool()) {
        if (QMessageBox::question(this, tr("Remove account"), tr("Retry deleting this account's local history?"),
                                  QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes)
            finishAccountRemoval(kind, account);
        return;
    }
    if (program.isEmpty()) {
        const auto answer = QMessageBox::warning(
            this, tr("Remove %1 account").arg(Backends::name(kind)),
            tr("The %1 program was not found. Remove %2 from the list anyway? This deletes its chat history. Backend credentials and attachments may remain on this computer.")
                .arg(Backends::name(kind), SignalCli::maskNumbers(account)),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer == QMessageBox::Yes) finishAccountRemoval(kind, account);
        return;
    }
    const bool matrix = kind == Backends::Kind::Matrix;
    const bool irc = kind == Backends::Kind::Irc;
    const bool xmpp = kind == Backends::Kind::Xmpp;
    const bool telegram = kind == Backends::Kind::Telegram;
    const QString question =
        matrix ? tr("Remove %1 from Corvus?\n\nThe session and the local data of this account are deleted, "
                    "and its chats are removed from this computer. The messages stay in the %2 account.")
                     .arg(SignalCli::maskNumbers(account), Backends::name(kind))
        : (irc || xmpp || telegram) ? tr("Remove %1 from Corvus?\n\nThe local session and its chats are removed from this "
                    "computer. The %2 account itself stays on the server. You can add it again later.")
                     .arg(SignalCli::maskNumbers(account), Backends::name(kind))
               : tr("Remove %1 from Corvus?\n\nThe chats of this account are removed from this computer. "
                    "The Signal account itself stays: unlink the device on your phone if you want it gone "
                    "there too. You can add the account again later.")
                     .arg(SignalCli::maskNumbers(account));
    const auto answer = QMessageBox::warning(this, tr("Remove %1 account").arg(Backends::name(kind)), question,
                                            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (answer != QMessageBox::Yes) return;

    if (session(accountKey) != s || s->removing || m_wiping) return;
    flushStaged();
    s->removing = true;
    ++s->connectGen;
    s->cli->stop();
    s->cli->setExecutable(program);
    s->cli->setSecret(m_historySecret);
    s->cli->setPreviousSecret(m_pendingRekey.contains(accountKey) ? m_prevCliSecret : QString());
    const QString method = (matrix || irc || xmpp || telegram) ? QStringLiteral("logout") : QStringLiteral("removeAccount");
    s->cli->runAsync({method, QStringLiteral("-a"), account}, 60000,
                     [this, kind, accountKey, account](const SignalCli::Result &result) {
        AccountSession *current = session(accountKey);
        if (!current || !current->removing || m_wiping) return;
        current->removing = false;
        if (!result.ok) {
            QMessageBox::warning(this, tr("Account removal failed"),
                                 tr("The backend did not confirm removal. Your local history and account entry "
                                    "were kept. Check the backend and retry."));
            if (session(accountKey) == current && !m_wiping) connectSession(current);
            return;
        }
        finishAccountRemoval(kind, account);
    });
}

void MainWindow::addBackendAccount(int kindValue)
{
    addAccountForBackend(static_cast<Backends::Kind>(kindValue));
}

// A turned off backend keeps no entries in the Chat menu: nothing there could work.
void MainWindow::updateChatMenuActions()
{
    const bool signal = Backends::enabled(Backends::Kind::Signal) &&
                        !Backends::resolve(Backends::Kind::Signal).isEmpty();
    const bool matrix = Backends::enabled(Backends::Kind::Matrix) &&
                        !Backends::resolve(Backends::Kind::Matrix).isEmpty();
    const bool irc = Backends::enabled(Backends::Kind::Irc) &&
                     !Backends::resolve(Backends::Kind::Irc).isEmpty();
    const bool xmpp = Backends::enabled(Backends::Kind::Xmpp) &&
                      !Backends::resolve(Backends::Kind::Xmpp).isEmpty();
    const bool telegram = Backends::enabled(Backends::Kind::Telegram) &&
                          !Backends::resolve(Backends::Kind::Telegram).isEmpty();
    // Invitations are a Signal group feature: the entry goes with that backend.
    if (m_invitesAction) m_invitesAction->setVisible(signal);
    if (m_newConversationMenu) m_newConversationMenu->menuAction()->setVisible(signal || matrix || irc || xmpp || telegram);
    if (m_newGroupMenu) m_newGroupMenu->menuAction()->setVisible(signal || matrix || xmpp || telegram);
    if (m_joinGroupMenu) m_joinGroupMenu->menuAction()->setVisible(signal || matrix || irc || xmpp || telegram);
    rebuildChatAccountMenus();
}

// Chat > New conversation / New group / Join group: one submenu per backend, one entry
// per account there, like the Accounts menu. The entries are rebuilt whenever accounts
// or their status change, so a removed or turned off account does not stay behind.
void MainWindow::rebuildChatAccountMenus()
{
    struct Target {
        QMenu *menu;
        const char *name;
    };
    const Target targets[] = {
        {m_newConversationMenu, "newConversation"},
        {m_newGroupMenu, "newGroup"},
        {m_joinGroupMenu, "joinGroup"},
    };
    for (const Target &target : targets) {
        QMenu *menu = target.menu;
        if (!menu) continue;
        menu->clear();
        bool shortcutAssigned = false;
        for (const Backends::Kind kind : Backends::all()) {
            if (!Backends::enabled(kind) || Backends::resolve(kind).isEmpty()) continue;
            // IRC has channels, but no notion of creating a group here.
            if (kind == Backends::Kind::Irc && target.menu == m_newGroupMenu)
                continue;
            const QString backend = Backends::id(kind);
            QMenu *backendMenu = menu->addMenu(Backends::name(kind));
            backendMenu->setObjectName(QString::fromLatin1(target.name) + QLatin1Char('-') + backend);
            const QList<Accounts::Entry> entries = Accounts::forBackend(backend);
            if (entries.isEmpty()) {
                QAction *none = backendMenu->addAction(tr("No account"));
                none->setEnabled(false);
                continue;
            }
            for (const Accounts::Entry &entry : entries) {
                AccountSession *s = session(entry.key);
                const QString status = s ? s->statusText : tr("Off");
                const QString label = tr("%1  [%2]%3").arg(SignalCli::maskNumbers(entry.accountId), status,
                                                           entry.enabled ? QString() : tr(" — off"));
                QAction *action = backendMenu->addAction(label);
                action->setObjectName(QString::fromLatin1(target.name) + QLatin1Char('-') + entry.key);
                action->setEnabled(entry.enabled);
                const QString accountKey = entry.key;
                if (target.menu == m_newConversationMenu) {
                    if (kind == Backends::Kind::Signal)
                        connect(action, &QAction::triggered, this, [this, accountKey] { newConversation(accountKey); });
                    else if (kind == Backends::Kind::Matrix)
                        connect(action, &QAction::triggered, this, [this, accountKey] { newMatrixConversation(accountKey); });
                    else if (kind == Backends::Kind::Xmpp)
                        connect(action, &QAction::triggered, this, [this, accountKey] { newXmppConversation(accountKey); });
                    else if (kind == Backends::Kind::Telegram)
                        connect(action, &QAction::triggered, this, [this, accountKey] { newTelegramConversation(accountKey); });
                    else
                        connect(action, &QAction::triggered, this, [this, accountKey] { newIrcConversation(accountKey); });
                } else if (target.menu == m_newGroupMenu) {
                    if (kind == Backends::Kind::Signal)
                        connect(action, &QAction::triggered, this, [this, accountKey] { newGroup(accountKey); });
                    else if (kind == Backends::Kind::Matrix)
                        connect(action, &QAction::triggered, this, [this, accountKey] { newMatrixGroup(accountKey); });
                    else if (kind == Backends::Kind::Xmpp)
                        connect(action, &QAction::triggered, this, [this, accountKey] { newXmppGroup(accountKey); });
                    else if (kind == Backends::Kind::Telegram)
                        connect(action, &QAction::triggered, this, [this, accountKey] { newTelegramGroup(accountKey); });
                } else {
                    if (kind == Backends::Kind::Signal)
                        connect(action, &QAction::triggered, this, [this, accountKey] { joinGroupByLink(accountKey); });
                    else if (kind == Backends::Kind::Matrix)
                        connect(action, &QAction::triggered, this, [this, accountKey] { joinMatrixGroup(accountKey); });
                    else if (kind == Backends::Kind::Xmpp)
                        connect(action, &QAction::triggered, this, [this, accountKey] { joinXmppRoom(accountKey); });
                    else if (kind == Backends::Kind::Telegram)
                        connect(action, &QAction::triggered, this, [this, accountKey] { joinTelegramRoom(accountKey); });
                    else
                        connect(action, &QAction::triggered, this, [this, accountKey] { joinIrcChannel(accountKey); });
                }
                if (kind == Backends::Kind::Signal && entry.enabled && !shortcutAssigned) {
                    shortcutAssigned = true;
                    if (target.menu == m_newConversationMenu)
                        action->setShortcut(QKeySequence::New);
                    else if (target.menu == m_newGroupMenu)
                        action->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N));
                }
            }
        }
    }
}

void MainWindow::addAccountForBackend(Backends::Kind kind)
{
    QSettings().remove(Backends::removedAccountsKey(kind));
    if (kind == Backends::Kind::Signal) {
        if (Backends::resolve(kind).isEmpty()) {
            QMessageBox::information(this, tr("Signal not installed"),
                                     tr("corvus-cli was not found on this computer.\n\nChoose the program first."));
            chooseBackend(kind);
            return;
        }
        m_backend = kind;
        Backends::setActive(kind);
        linkDevice();
        return;
    }
    if (kind == Backends::Kind::Irc) {
        if (Backends::resolve(kind).isEmpty()) {
            QMessageBox::information(this, tr("IRC not installed"),
                                     tr("corvus-irc was not found on this computer.\n\nChoose the program first."));
            chooseBackend(kind);
            return;
        }
        IrcAccountDialog dlg(this);
        if (dlg.exec() != QDialog::Accepted) return;
        runIrcLogin(dlg.server(), dlg.port(), dlg.tls(), dlg.nick(), dlg.saslPassword(),
                    dlg.serverPassword(), dlg.channels());
        return;
    }
    if (kind == Backends::Kind::Xmpp) {
        if (Backends::resolve(kind).isEmpty()) {
            QMessageBox::information(this, tr("XMPP not installed"),
                                     tr("corvus-xmpp was not found on this computer.\n\nChoose the program first."));
            chooseBackend(kind);
            return;
        }
        XmppAccountDialog dlg(this);
        if (dlg.exec() != QDialog::Accepted) return;
        runXmppLogin(dlg.jid(), dlg.server(), dlg.password());
        return;
    }
    if (kind == Backends::Kind::Telegram) {
        if (Backends::resolve(kind).isEmpty()) {
            QMessageBox::information(this, tr("Telegram not installed"),
                                     tr("corvus-gram was not found on this computer.\n\nChoose the program first."));
            chooseBackend(kind);
            return;
        }
        runTelegramLogin();
        return;
    }
    if (Backends::resolve(kind).isEmpty()) {
        QMessageBox::information(this, tr("Matrix not installed"),
                                 tr("corvus-matrix was not found on this computer.\n\nChoose the program first."));
        chooseBackend(kind);
        return;
    }
    MatrixAccountDialog dlg(this);
    if (dlg.exec() != QDialog::Accepted) return;
    runBackendLogin(kind, dlg.homeserver(), dlg.userId(), dlg.password(), dlg.recoveryKey());
}

void MainWindow::removeBackendAccount(int kindValue)
{
    const auto kind = static_cast<Backends::Kind>(kindValue);
    const QString key = primaryAccountKey(kind);
    if (!key.isEmpty()) {
        removeAccountKey(key);
        return;
    }
    const QString account = QSettings().value(Backends::accountKey(kind)).toString();
    if (!account.isEmpty()) finishAccountRemoval(kind, account);
}

void MainWindow::activateBackend(int kindValue)
{
    const auto kind = static_cast<Backends::Kind>(kindValue);
    const QString key = primaryAccountKey(kind);
    if (key.isEmpty() || !session(key) || !session(key)->enabled) {
        if (Backends::enabled(kind)) addAccountForBackend(kind);
        return;
    }
    m_backend = kind;
    Backends::setActive(kind);
    m_activeAccountKey = key;
    AccountSession *s = session(key);
    if (!s->connected && s->cli && !s->cli->isRunning()) connectSession(s);
    setConnected(s->connected);
    m_view->setSelfKey(selfKeyForChat(Accounts::chatKey(key, s->accountId)));
    refreshList();
    refreshAccountsMenu();
}

// Removes one account's local chats, attachments, history file and registry entry.
void MainWindow::finishAccountRemoval(Backends::Kind kind, const QString &account)
{
    const QString backend = Backends::id(kind);
    const QString key = Accounts::accountKey(backend, account);
    AccountSession *current = session(key);
    if (!current || m_wiping) return;
    ++current->connectGen;
    if (current->cli) current->cli->stop();
    if (current->store) current->store->close();
    QSettings s;
    const QString pending = QStringLiteral("accounts/pendingCleanup/") + key;
    s.setValue(pending, true);
    s.sync();
    corvus::core::WipeCore cleanup;
    if (!cleanup.remove_history(Accounts::historyDir(), Accounts::historyFileName(key))) {
        current->enabled = false;
        Accounts::setEnabled(key, false);
        refreshSessionStatus(current);
        refreshAccountsMenu();
        QMessageBox::warning(this, tr("Account removal incomplete"),
                             tr("The history could not be deleted. The account is disabled. "
                                "Check file permissions and retry removal."));
        return;
    }
    s.remove(pending);
    QStringList mine;
    for (const QString &chat : m_convs.keys())
        if (Accounts::chatAccountKey(chat) == key) mine << chat;
    if (mine.contains(m_editKey)) cancelEdit();
    for (const QString &chat : mine) {
        // Successful logout owns backend attachment cleanup. Its RPC process is already stopped.
        m_safetyChanged.remove(chat);
        m_convs.remove(chat);
        m_drafts.remove(chat);
        m_groupInfos.remove(chat);
        m_groupMembers.remove(chat);
        m_contacts.remove(chat);
        m_hiddenContacts.remove(chat);
        m_declined.remove(chat);
    }
    if (mine.contains(m_current)) {
        m_current.clear();
        m_input->clear();
        m_replyQuote = Quote();
        m_pendingFiles.clear();
        m_pendingGifAnalyticsUrl.clear();
        updateReplyBar();
        updateAttachBar();
    }
    deleteSession(key);
    m_telegramHistoryLoaded.remove(key);
    m_telegramFullyImported.remove(key);
    Accounts::remove(key);
    backendRotationComplete(key);
    if (kind == Backends::Kind::Signal) {
        s.remove(QStringLiteral("knownSafetyNumbers/") + key);
        s.remove(QStringLiteral("knownSafetyNumbers/") + account);
        if (m_knownSafetyAccount == key) {
            m_knownSafety.clear();
            m_knownSafetyAccount.clear();
        }
    }
    if (kind == Backends::Kind::Signal || kind == Backends::Kind::Irc || kind == Backends::Kind::Xmpp ||
        kind == Backends::Kind::Telegram) {
        QStringList gone = s.value(Backends::removedAccountsKey(kind)).toStringList();
        if (!gone.contains(account)) gone << account;
        s.setValue(Backends::removedAccountsKey(kind), gone);
        if (kind == Backends::Kind::Signal) {
            s.remove(QStringLiteral("account"));
            if (m_account == account) m_account.clear();
        } else if (kind == Backends::Kind::Irc) {
            s.remove(QStringLiteral("backend/irc/account"));
            if (m_ircAccount == account) m_ircAccount.clear();
        } else if (kind == Backends::Kind::Telegram) {
            s.remove(QStringLiteral("backend/telegram/account"));
            if (m_telegramAccount == account) m_telegramAccount.clear();
        } else {
            s.remove(QStringLiteral("backend/xmpp/account"));
            if (m_xmppAccount == account) m_xmppAccount.clear();
        }
    } else {
        s.remove(QStringLiteral("backend/matrix/account"));
        if (m_matrixAccount == account) m_matrixAccount.clear();
    }
    if (m_activeAccountKey == key) m_activeAccountKey.clear();
    if (sessions().isEmpty()) {
        m_view->setSelfKey(QString());
        setConnected(false);
    } else if (kind == m_backend) {
        const QString next = primaryAccountKey(m_backend);
        if (next.isEmpty()) {
            for (const Backends::Kind other : Backends::all()) {
                if (!primaryAccountKey(other).isEmpty()) {
                    m_backend = other;
                    Backends::setActive(other);
                    break;
                }
            }
        }
        const QString active = activeAccountKey();
        if (AccountSession *a = session(active)) {
            m_view->setSelfKey(selfKeyForChat(Accounts::chatKey(a->key, a->accountId)));
            setConnected(a->connected);
        } else {
            setConnected(false);
        }
    }
    refreshAccountsMenu();
    refreshList();
    showConversation();
    if (kind == m_backend && !sessions().isEmpty()) connectBackend(kind);
}

void MainWindow::forgetBackendHistory(Backends::Kind kind)
{
    const QString backend = Backends::id(kind);
    QStringList keys;
    for (const QString &key : m_convs.keys())
        if (Accounts::backendOfAccount(Accounts::chatAccountKey(key)) == backend
            || (Accounts::chatAccountKey(key).isEmpty() && Backends::kindOfConversation(key) == kind))
            keys << key;
    if (keys.isEmpty()) return;
    if (keys.contains(m_editKey)) cancelEdit();
    for (const QString &key : keys) {
        for (const Message &m : m_convs.value(key).msgs) deleteAttachmentFiles(m.attachments, key);
        m_convs.remove(key);
        m_drafts.remove(key);
        m_groupInfos.remove(key);
        m_groupMembers.remove(key);
        m_contacts.remove(key);
    }
    if (kind == Backends::Kind::Matrix) m_matrixInvites.clear();
    if (keys.contains(m_current)) {
        m_current.clear();
        m_input->clear();
        m_replyQuote = Quote();
        m_pendingFiles.clear();
        m_pendingGifAnalyticsUrl.clear();
        updateReplyBar();
        updateAttachBar();
    }
    refreshList();
    showConversation();
}

// Runs `corvus-matrix login` and reports what it said. The password travels in the
// environment, not on the command line, so it does not show up in the process list.
void MainWindow::runBackendLogin(Backends::Kind kind, const QString &homeserver, const QString &user,
                                 const QString &password, const QString &recoveryKey)
{
    const QString program = Backends::resolve(kind);
    auto *p = new QProcess(this);
    p->setProgram(program);
    p->setArguments({QStringLiteral("login"), QStringLiteral("--homeserver"), homeserver, QStringLiteral("--user"),
                     user});
    QProcessEnvironment env = SignalCli::environmentWithSecret(m_historySecret);
    env.insert(QStringLiteral("CORVUS_MATRIX_PASSWORD"), password);
    // The recovery key is as sensitive as the password and opens the older history.
    if (!recoveryKey.isEmpty()) env.insert(QStringLiteral("CORVUS_MATRIX_RECOVERY_KEY"), recoveryKey);
    p->setProcessEnvironment(env);

    connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, p, program, kind, user](int code, QProcess::ExitStatus status) {
                const QString out = QString::fromUtf8(p->readAllStandardOutput()).trimmed();
                const QString err = QString::fromUtf8(p->readAllStandardError()).trimmed();
                p->deleteLater();
                if (status == QProcess::NormalExit && code == 0) {
                    // Remember the account even before it was connected once, so the
                    // Accounts menu shows which account is waiting there.
                    QSettings().setValue(Backends::accountKey(kind), user);
                    QMessageBox::information(this, tr("Matrix"),
                                             out.isEmpty() ? tr("The account is ready.") : out.toHtmlEscaped());
                    // Both backends and several accounts can run at once: add the new
                    // account and connect it without touching the others.
                    const QString key = Accounts::add(QStringLiteral("matrix"), user, true);
                    AccountSession *added = ensureSession(Accounts::Entry{key, QStringLiteral("matrix"), user, true});
                    if (added) {
                        ensureSessionHistory(added);
                        m_backend = kind;
                        Backends::setActive(kind);
                        m_activeAccountKey = key;
                        connectSession(added);
                    }
                    refreshAccountsMenu();
                    return;
                }
                QMessageBox::warning(this, tr("Matrix sign-in failed"),
                                     tr("%1 could not sign in.\n\n%2")
                                         .arg(program.toHtmlEscaped(),
                                              (err.isEmpty() ? out : err).toHtmlEscaped()));
            });
    connect(p, &QProcess::errorOccurred, this, [this, p, program](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        p->deleteLater();
        QMessageBox::warning(this, tr("Matrix sign-in failed"),
                             tr("%1 could not be started.").arg(program));
    });
    p->start();
}

// Runs `corvus-irc login` and reports what it said. The passwords travel in the
// environment, not on the command line, so they do not show up in the process list.
void MainWindow::runIrcLogin(const QString &server, int port, bool tls, const QString &nick,
                             const QString &saslPassword, const QString &serverPassword,
                             const QStringList &channels)
{
    const QString program = Backends::resolve(Backends::Kind::Irc);
    auto *p = new QProcess(this);
    p->setProgram(program);
    QStringList arguments{QStringLiteral("login"), QStringLiteral("--server"), server,
                          QStringLiteral("--port"), QString::number(port), QStringLiteral("--nick"), nick,
                          tls ? QStringLiteral("--tls") : QStringLiteral("--no-tls")};
    if (!channels.isEmpty()) arguments << QStringLiteral("--channels") << channels.join(QLatin1Char(','));
    p->setArguments(arguments);
    QProcessEnvironment env = SignalCli::environmentWithSecret(m_historySecret);
    if (!saslPassword.isEmpty()) env.insert(QStringLiteral("CORVUS_IRC_SASL_PASSWORD"), saslPassword);
    if (!serverPassword.isEmpty()) env.insert(QStringLiteral("CORVUS_IRC_SERVER_PASSWORD"), serverPassword);
    p->setProcessEnvironment(env);

    connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, p, program](int code, QProcess::ExitStatus status) {
                const QString out = QString::fromUtf8(p->readAllStandardOutput()).trimmed();
                const QString err = QString::fromUtf8(p->readAllStandardError()).trimmed();
                p->deleteLater();
                const QStringList lines = out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                const QString accountId = lines.isEmpty() ? QString() : lines.last().trimmed();
                if (status == QProcess::NormalExit && code == 0 && !accountId.isEmpty()) {
                    const auto kind = Backends::Kind::Irc;
                    QSettings().setValue(Backends::accountKey(kind), accountId);
                    QMessageBox::information(this, tr("IRC"), tr("The account is ready."));
                    const QString key = Accounts::add(QStringLiteral("irc"), accountId, true);
                    AccountSession *added = ensureSession(Accounts::Entry{key, QStringLiteral("irc"), accountId, true});
                    if (added) {
                        ensureSessionHistory(added);
                        m_backend = kind;
                        Backends::setActive(kind);
                        m_activeAccountKey = key;
                        m_ircAccount = accountId;
                        connectSession(added);
                    }
                    refreshAccountsMenu();
                    updateChatMenuActions();
                    return;
                }
                QMessageBox::warning(this, tr("IRC sign-in failed"),
                                     tr("%1 could not sign in.\n\n%2")
                                         .arg(program.toHtmlEscaped(),
                                              (err.isEmpty() ? out : err).toHtmlEscaped()));
            });
    connect(p, &QProcess::errorOccurred, this, [this, p, program](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        p->deleteLater();
        QMessageBox::warning(this, tr("IRC sign-in failed"),
                             tr("%1 could not be started.").arg(program));
    });
    p->start();
}

// Runs `corvus-xmpp login` and reports what it said. The password travels in the
// environment, not on the command line, so it does not show up in the process list.
void MainWindow::runXmppLogin(const QString &jid, const QString &server, const QString &password)
{
    const QString program = Backends::resolve(Backends::Kind::Xmpp);
    auto *p = new QProcess(this);
    p->setProgram(program);
    QStringList arguments{QStringLiteral("login"), QStringLiteral("--jid"), jid};
    if (!server.isEmpty()) arguments << QStringLiteral("--server") << server;
    p->setArguments(arguments);
    QProcessEnvironment env = SignalCli::environmentWithSecret(m_historySecret);
    env.insert(QStringLiteral("CORVUS_XMPP_PASSWORD"), password);
    p->setProcessEnvironment(env);

    connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, p, program](int code, QProcess::ExitStatus status) {
                const QString out = QString::fromUtf8(p->readAllStandardOutput()).trimmed();
                const QString err = QString::fromUtf8(p->readAllStandardError()).trimmed();
                p->deleteLater();
                const QStringList lines = out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                const QString accountId = lines.isEmpty() ? QString() : lines.last().trimmed();
                if (status == QProcess::NormalExit && code == 0 && !accountId.isEmpty()) {
                    const auto kind = Backends::Kind::Xmpp;
                    QSettings().setValue(Backends::accountKey(kind), accountId);
                    QMessageBox::information(this, tr("XMPP"), tr("The account is ready."));
                    const QString key = Accounts::add(QStringLiteral("xmpp"), accountId, true);
                    AccountSession *added = ensureSession(Accounts::Entry{key, QStringLiteral("xmpp"), accountId, true});
                    if (added) {
                        ensureSessionHistory(added);
                        m_backend = kind;
                        Backends::setActive(kind);
                        m_activeAccountKey = key;
                        m_xmppAccount = accountId;
                        connectSession(added);
                    }
                    refreshAccountsMenu();
                    updateChatMenuActions();
                    return;
                }
                QMessageBox::warning(this, tr("XMPP sign-in failed"),
                                     tr("%1 could not sign in.\n\n%2")
                                         .arg(program.toHtmlEscaped(),
                                              (err.isEmpty() ? out : err).toHtmlEscaped()));
            });
    connect(p, &QProcess::errorOccurred, this, [this, p, program](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        p->deleteLater();
        QMessageBox::warning(this, tr("XMPP sign-in failed"),
                             tr("%1 could not be started.").arg(program));
    });
    p->start();
}

// Runs the interactive Telegram login dialog (QR code or phone number/code/2FA)
// and adds the account once the backend reported it as authorized.
void MainWindow::runTelegramLogin()
{
    const QString program = Backends::resolve(Backends::Kind::Telegram);
    TelegramAccountDialog dlg(program, SignalCli::environmentWithSecret(m_historySecret), this);
    if (dlg.exec() != QDialog::Accepted) return;
    finishTelegramLogin(dlg.accountId());
}

void MainWindow::finishTelegramLogin(const QString &accountId)
{
    if (accountId.isEmpty()) return;
    const auto kind = Backends::Kind::Telegram;
    QSettings().setValue(Backends::accountKey(kind), accountId);
    const QString key = Accounts::add(QStringLiteral("telegram"), accountId, true);
    if (key.isEmpty()) return;
    AccountSession *added = ensureSession(Accounts::Entry{key, QStringLiteral("telegram"), accountId, true});
    if (added) {
        ensureSessionHistory(added);
        m_backend = kind;
        Backends::setActive(kind);
        m_activeAccountKey = key;
        m_telegramAccount = accountId;
        connectSession(added);
    }
    refreshAccountsMenu();
    updateChatMenuActions();
}

// corvus-cli publishes one release per commit (tag "commit-<sha>"), so it is compared by commit:
// the installed build reports its commit in --version, and GitHub's compare API says whether the
// latest build is ahead of it.
void MainWindow::checkForUpdates()
{
    const QString name = QStringLiteral("corvus-cli");
    const QString repo = QStringLiteral("ada-h00k/corvus-cli");
    const QString installedBuild = m_backendBuild;

    auto github = [this](const QString &path) {
        QNetworkRequest req(QUrl(QStringLiteral("https://api.github.com/repos/") + path));
        req.setRawHeader("User-Agent", "corvus");
        req.setRawHeader("Accept", "application/vnd.github+json");
        return m_nam.get(req);
    };

    // Shows the result. `unknown`: the installed build cannot tell which build it is.
    auto openReleasePage = [](const QString &url) {
        const QUrl u(url);
        if (u.isValid() && u.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0 &&
            !u.host().isEmpty())
            QDesktopServices::openUrl(u);
    };

    auto show = [this, name, openReleasePage](bool newer, bool unknown, const QString &latest,
                                              const QString &url, const QString &installed) {
        if (newer) {
            QMessageBox box(this);
            box.setWindowTitle(tr("Update available"));
            const QString how =
                tr("Update corvus-cli the way you installed it: the Flatpak and the Windows builds bring a "
                   "new corvus-cli with the next Corvus update; otherwise download it from the release page. "
                   "Afterwards choose “File → Reconnect”.");
            box.setText(tr("Installed: %1\nLatest version: %2 %3\n\n%4").arg(installed, name, latest, how));
            QPushButton *open = box.addButton(tr("Open release page"), QMessageBox::AcceptRole);
            box.addButton(QMessageBox::Close);
            box.exec();
            if (box.clickedButton() == open) openReleasePage(url);
        } else if (unknown) {
            QMessageBox box(this);
            box.setWindowTitle(tr("Update check"));
            box.setText(tr("Installed: %1\nLatest build: %2 %3\n\nThis corvus-cli does not report which build it is, so "
                           "Corvus cannot tell whether it is up to date. Builds that do report it are compared "
                           "automatically.")
                            .arg(installed, name, latest));
            QPushButton *open = box.addButton(tr("Open release page"), QMessageBox::AcceptRole);
            box.addButton(QMessageBox::Close);
            box.exec();
            if (box.clickedButton() == open) openReleasePage(url);
        } else {
            QMessageBox::information(this, tr("Update check"), tr("%1 is up to date.").arg(installed));
        }
    };

    auto fail = [this](const QString &why) {
        QMessageBox::warning(this, tr("Update check"), tr("Could not reach GitHub:\n%1").arg(why));
    };

    QNetworkReply *rep = github(repo + QStringLiteral("/releases/latest"));
    connect(rep, &QNetworkReply::finished, this, [this, rep, installedBuild, repo, github, show, fail] {
        rep->deleteLater();
        if (rep->error() != QNetworkReply::NoError) {
            fail(rep->errorString());
            return;
        }
        const QJsonObject o = QJsonDocument::fromJson(rep->readAll()).object();
        QString latest = o.value(QStringLiteral("tag_name")).toString();
        const QString url = o.value(QStringLiteral("html_url")).toString();

        // tag "commit-<sha>"
        if (latest.startsWith(QLatin1String("commit-"))) latest.remove(0, 7);
        latest = latest.toLower();
        const QString installed = backendDescription();
        const QString latestShort = QStringLiteral("(%1)").arg(latest.left(7));
        if (installedBuild.isEmpty()) {
            show(false, true, latestShort, url, installed);
            return;
        }
        if (latest.startsWith(installedBuild) || installedBuild.startsWith(latest)) {
            show(false, false, latestShort, url, installed);
            return;
        }
        // Is the latest build ahead of the installed one? (It may also be older or on another branch.)
        const QString compareBase = QString::fromLatin1(QUrl::toPercentEncoding(installedBuild));
        const QString compareHead = QString::fromLatin1(QUrl::toPercentEncoding(latest));
        QNetworkReply *cmp = github(repo + QStringLiteral("/compare/") + compareBase + QStringLiteral("...") + compareHead);
        connect(cmp, &QNetworkReply::finished, this, [cmp, latestShort, url, installed, show, fail] {
            cmp->deleteLater();
            if (cmp->error() != QNetworkReply::NoError) {
                fail(cmp->errorString());
                return;
            }
            const QString status =
                QJsonDocument::fromJson(cmp->readAll()).object().value(QStringLiteral("status")).toString();
            show(status == QLatin1String("ahead"), false, latestShort, url, installed);
        });
    });
}

void MainWindow::showAbout()
{
    QStringList backends;
    QStringList paths;
    for (const Backends::Kind kind : Backends::all()) {
        const QString path = Backends::resolve(kind);
        if (path.isEmpty()) continue;
        const QString name = Backends::name(kind);
        backends << (Backends::enabled(kind) ? name : tr("%1 (turned off)").arg(name));
        paths << tr("%1: %2").arg(name, path.toHtmlEscaped());
    }
    if (backends.isEmpty()) backends << tr("none found");
    if (paths.isEmpty()) paths << tr("not installed");
    QStringList histories;
    for (const Accounts::Entry &entry : Accounts::load()) {
        const QString backend = Backends::name(backendKind(entry.backend));
        histories << tr("%1 — %2: %3").arg(backend, SignalCli::maskNumbers(entry.accountId),
                                           Accounts::historyPathFor(entry.key).toHtmlEscaped());
    }
    if (histories.isEmpty())
        histories << historyPath().toHtmlEscaped();
    QMessageBox::about(this, tr("About Corvus"),
                       tr("<b>Corvus</b> %1<br><br>"
                          "Graphical front end for several messengers. Each backend is "
                          "a separate program: "
                          "<a href=\"https://github.com/ada-h00k/corvus-cli\">corvus-cli</a> for Signal, "
                          "corvus-matrix for Matrix, corvus-irc for IRC, corvus-xmpp for XMPP and corvus-gram for Telegram.<br><br>"
                          "Backends: %2<br>Paths:<br>%3<br><br>"
                          "Chat history (encrypted, one file per account):<br>%4")
                           .arg(QStringLiteral(APP_VERSION), backends.join(QStringLiteral(", ")).toHtmlEscaped(),
                                paths.join(QStringLiteral("<br>")),
                                histories.join(QStringLiteral("<br>"))));
}

void MainWindow::applyAppearance(const Appearance &appearance)
{
    if (appearance == m_appearance) return;
    const bool previewsWereEnabled = m_appearance.generateLinkPreviews;
    m_appearance = appearance;
    if (m_spell) m_spell->setLanguage(m_appearance.spellLanguage);
    if (m_input) m_input->setSpellCheckEnabled(m_appearance.spellCheck);
    if (previewsWereEnabled && !m_appearance.generateLinkPreviews) {
        ++m_linkPreviewGeneration;
        if (m_linkPreviewReply) { m_linkPreviewReply->abort(); m_linkPreviewReply = nullptr; }
        if (m_linkPreviewImageReply) { m_linkPreviewImageReply->abort(); m_linkPreviewImageReply = nullptr; }
        m_linkPreviewLoading = false;
        m_draftLinkPreview = LinkPreview();
        refreshLinkPreviewBar();
        finishPendingLinkPreviewSend();
    } else if (!previewsWereEnabled && m_appearance.generateLinkPreviews) {
        m_dismissedPreviewUrl.clear();
        updateDraftLinkPreview();
    }
    m_appearance.save(palette());
    m_view->setAppearance(m_appearance);
    updateSendButton();
    AppIcon::setMode(iconMode(m_appearance));
    refreshIcons();
    refreshList(); // shows or hides the avatars (and fetches them if needed), re-sorts the list
}

// ------------------------------------------------------------- App lock

void MainWindow::armAutoLock()
{
    if (!m_appLock.enabled || m_locked || m_wiping) return;
    // "Never" only turns off the automatic lock: startup and Shift+Esc still ask for a password.
    if (m_appLock.timeoutSeconds == AppLockSettings::Never) {
        m_lockTimer.stop();
        return;
    }
    if (m_appLock.timeoutSeconds == AppLockSettings::OnMinimize) {
        m_locked = true;
        closeTransientDialogs(this);
        return;
    }
    m_lockTimer.start(qMax(1, m_appLock.timeoutSeconds) * 1000);
}

void MainWindow::lockOnEscape()
{
    if (!m_appLock.enabled || m_locked || m_wiping) return;
    // Deferred: the lock prompt must not open inside the key event that asked for the lock.
    QTimer::singleShot(0, this, &MainWindow::lockNow);
}

void MainWindow::lockNow()
{
    if (!m_appLock.enabled || m_locked || m_wiping) return;
    m_locked = true;
    m_lockTimer.stop();
    closeTransientDialogs(this);
    if (isVisible() && !isMinimized()) {
        hide();
        if (promptUnlock()) showAndActivate();
    }
}

bool MainWindow::promptUnlock()
{
    if (!m_appLock.enabled) {
        m_locked = false;
        return true;
    }
    if (!m_locked) return true;
    if (m_lockPromptOpen) {
        if (QWidget *modal = QApplication::activeModalWidget()) {
            modal->raise();
            modal->activateWindow();
        }
        return false;
    }

    m_lockPromptOpen = true;
    const bool quitOnLastWindow = QApplication::quitOnLastWindowClosed();
    QApplication::setQuitOnLastWindowClosed(false);
    closeTransientDialogs(this);
    if (isVisible()) hide();

    LockDialog dialog(this);
    bool unlocked = false;
    int failed = 0;
    for (;;) {
        if (dialog.exec() != QDialog::Accepted) break;
        const QString entered = dialog.password();
        if (m_appLock.checkDuressPassword(entered)) {
            m_lockPromptOpen = false;
            performDuressWipe();
            return false;
        }
        if (m_appLock.checkPassword(entered)) {
            unlocked = true;
            break;
        }
        // Slow repeated guesses down: each wrong password adds a growing pause.
        ++failed;
        const int delaySeconds = qMin(30, 1 << qMin(failed - 1, 5));
        dialog.setError(tr("Wrong password. Try again in %1 seconds.").arg(delaySeconds));
        dialog.clearPassword();
        dialog.setBusy(true);
        QTimer::singleShot(delaySeconds * 1000, &dialog, [&dialog] {
            dialog.setBusy(false);
            dialog.setError(QString());
            dialog.clearPassword();
        });
    }

    m_lockPromptOpen = false;
    QApplication::setQuitOnLastWindowClosed(quitOnLastWindow);
    if (!unlocked) {
        quitApplication();
        return false;
    }
    m_locked = false;
    m_lockTimer.stop();
    if (m_initialisePending) QTimer::singleShot(0, this, &MainWindow::initialise);
    return true;
}

bool MainWindow::confirmLockPassword()
{
    if (!m_appLock.hasPassword()) return false;
    QWidget *parent = m_settings ? static_cast<QWidget *>(m_settings.data()) : this;
    QInputDialog prompt(parent);
    prompt.setWindowTitle(tr("Confirm app lock password"));
    prompt.setLabelText(tr("Enter your current app lock password to change this setting."));
    prompt.setTextEchoMode(QLineEdit::Password);
    if (prompt.exec() != QDialog::Accepted || m_locked || m_wiping) return false;
    if (m_appLock.checkPassword(prompt.textValue())) return true;
    QMessageBox::warning(parent, tr("App lock"), tr("The current password is wrong."));
    return false;
}

void MainWindow::setAppLockEnabled(bool enabled)
{
    if (enabled == m_appLock.enabled) return;
    if (!enabled && !confirmLockPassword()) {
        syncSettingsDialog();
        return;
    }
    if (enabled && !m_appLock.hasPassword()) {
        // Turning the lock on always starts with a password; cancelling leaves it off.
        changeAppLockPassword();
        if (!m_appLock.hasPassword()) {
            syncSettingsDialog();
            return;
        }
    }
    m_appLock.enabled = enabled;
    m_appLock.save();
    if (!enabled) {
        m_locked = false;
        m_lockTimer.stop();
    }
    syncSettingsDialog();
}

void MainWindow::setAppLockTimeout(int seconds)
{
    if (seconds == m_appLock.timeoutSeconds) return;
    if (m_appLock.enabled && !confirmLockPassword()) {
        syncSettingsDialog();
        return;
    }
    m_appLock.timeoutSeconds = seconds;
    m_appLock.save();
    if (m_locked) return;
    if (!isVisible() || isMinimized()) armAutoLock();
    else m_lockTimer.stop();
    syncSettingsDialog();
}

void MainWindow::changeAppLockPassword()
{
    QWidget *parent = m_settings ? static_cast<QWidget *>(m_settings.data()) : this;
    const AppLockPasswordDialog::Mode mode =
        m_appLock.hasPassword() ? AppLockPasswordDialog::Change : AppLockPasswordDialog::Create;
    AppLockPasswordDialog dialog(mode, parent);
    for (;;) {
        if (dialog.exec() != QDialog::Accepted) return;
        if (mode == AppLockPasswordDialog::Change && !m_appLock.checkPassword(dialog.currentPassword())) {
            dialog.setError(tr("The current password is wrong."));
            continue;
        }
        const QString password = dialog.password();
        if (m_appLock.checkDuressPassword(password)) {
            dialog.setError(tr("The app lock password must differ from the duress password."));
            continue;
        }
        m_appLock.setPassword(password);
        m_appLock.save();
        syncSettingsDialog();
        return;
    }
}

void MainWindow::setDuressPassword()
{
    if (!m_appLock.enabled || !confirmLockPassword()) return;
    QWidget *parent = m_settings ? static_cast<QWidget *>(m_settings.data()) : this;
    AppLockPasswordDialog dialog(AppLockPasswordDialog::Duress, parent);
    for (;;) {
        if (dialog.exec() != QDialog::Accepted) return;
        const QString password = dialog.password();
        if (m_appLock.checkPassword(password)) {
            dialog.setError(tr("The duress password must differ from the app lock password."));
            continue;
        }
        m_appLock.setDuressPassword(password);
        m_appLock.save();
        syncSettingsDialog();
        return;
    }
}

void MainWindow::removeDuressPassword()
{
    if (!m_appLock.hasDuressPassword() || !confirmLockPassword()) return;
    QWidget *parent = m_settings ? static_cast<QWidget *>(m_settings.data()) : this;
    if (QMessageBox::question(parent, tr("Duress password"),
                              tr("Remove the duress password? Entering it will then be treated like "
                                 "any other wrong password."))
        != QMessageBox::Yes)
        return;
    m_appLock.clearDuressPassword();
    m_appLock.save();
    syncSettingsDialog();
}

void MainWindow::performDuressWipe()
{
    if (m_wiping) return;
    m_wiping = true;
    m_lockTimer.stop();
    m_locked = true;

    corvus::core::WipeCore wipeCore;

    // Do not replay staged envelopes (or flush the backend) while quitting: the store is
    // closed below and an error while handling one of them would open a message box.
    disconnect(qApp, &QCoreApplication::aboutToQuit, this, nullptr);
    m_stagedMessages.clear();
    m_stagedOther.clear();
    m_stageTimer.stop();
    m_stageRunning = false;

    // Stop the backends before their data is removed; stop() waits for the
    // process to end.
    m_cli.stop();
    m_matrixCli.stop();
    m_ircCli.stop();
    m_xmppCli.stop();
    m_telegramCli.stop();
    for (AccountSession *s : sessions()) {
        if (s->cli) s->cli->stop();
        if (s->store) s->store->close();
    }
    m_matrixAccount.clear();
    m_ircAccount.clear();
    m_xmppAccount.clear();
    m_telegramAccount.clear();
    setConnected(false);
    if (m_recorder && m_recorder->isRecording()) stopVoiceRecording(false);

    m_store.close();
    wipeCore.remove_history(Accounts::historyDir(), QString());

    // Remove the key that opens the backend data, and retry so a single transient
    // keychain error does not leave the key behind.
    QString error;
    bool keyCleared = false;
    for (int attempt = 0; attempt < 3 && !keyCleared; ++attempt) keyCleared = HistoryKeychain::clear(error);
    if (!keyCleared) qWarning() << "[corvus] duress wipe: could not remove the history key from the keychain";

    // Also remove the GIPHY key; it is not part of the chat data but belongs to
    // the installed app.
    bool giphyCleared = false;
    for (int attempt = 0; attempt < 3 && !giphyCleared; ++attempt) giphyCleared = GiphyApiKeyStore::clear(error);
    if (!giphyCleared) qWarning() << "[corvus] duress wipe: could not remove the GIPHY key from the keychain";

    // Accounts, sessions, contacts and attachments of every backend live in their
    // own data directories. Remove those together with the keys that open them.
    wipeCore.wipe_backend_data();

    // Leave no account or lock state behind: the next start looks like a fresh installation.
    QSettings settings;
    settings.remove(QStringLiteral("account"));
    settings.remove(QStringLiteral("accounts"));
    settings.remove(QStringLiteral("backend"));
    settings.remove(QStringLiteral("executable"));
    settings.remove(QStringLiteral("knownSafetyNumbers"));
    settings.remove(QStringLiteral("historyProtectionMode"));
    settings.remove(QStringLiteral("historyRotation"));
    settings.remove(QStringLiteral("pendingRekey"));
    settings.remove(QStringLiteral("retireKeychain"));
    settings.remove(QStringLiteral("historyKeyProviders"));
    settings.remove(QStringLiteral("appLock"));
    settings.remove(QStringLiteral("giphyApiKey"));
    settings.sync();
    m_historySecret.clear();
    m_prevCliSecret.clear();
    m_appLock = AppLockSettings();

    if (m_tray) m_tray->hide();
    m_quitting = true;
    QApplication::setQuitOnLastWindowClosed(true);
    QCoreApplication::quit();
    // The first unlock happens before main() enters the event loop. quit() has no
    // effect then, so ask for it again once the loop is actually running.
    QTimer::singleShot(0, qApp, [] { QCoreApplication::quit(); });
}

// ----------------------------------------- Tray, notifications, sound

void MainWindow::applyNotificationSettings()
{
    m_tray->setVisible(m_notify.trayIcon && QSystemTrayIcon::isSystemTrayAvailable());
    m_trayUnread = -1; // force an icon refresh
    updateTray();
}

void MainWindow::refreshIcons()
{
    QApplication::setWindowIcon(AppIcon::app());
    setWindowIcon(AppIcon::app());
    if (m_tray) m_tray->setIcon(AppIcon::tray(qMax(m_trayUnread, 0)));
}

void MainWindow::applyTheme()
{
    refreshIcons(); // with "Follow theme" the icon variant changes along

    // Default chat colours derive from the palette; colours the user picked stay as they are.
    // A theme switch arrives both as colorSchemeChanged and as a palette change, so only
    // re-layout the chat when something actually differs.
    if (!m_view) return;
    const Appearance ap = Appearance::load(palette());
    if (ap != m_appearance) {
        m_appearance = ap;
        m_view->setAppearance(m_appearance);
        updateSendButton();
    }
}

void MainWindow::updateTray()
{
    if (!m_tray) return;
    int unread = 0;
    for (const Conversation &c : m_convs.all())
        if (!isHiddenChat(c)) unread += c.unread;
    if (unread != m_trayUnread) {
        m_trayUnread = unread;
        m_tray->setIcon(AppIcon::tray(unread));
        setWindowTitle(unread > 0 ? QStringLiteral("(%1) Corvus").arg(unread) : QStringLiteral("Corvus"));
    }
    m_tray->setToolTip(unread > 0 ? tr("Corvus – %n unread message(s)", nullptr, unread) : tr("Corvus"));
}

void MainWindow::beginCatchUp()
{
    m_catchingUp = true;
    m_connectedAtMs = QDateTime::currentMSecsSinceEpoch();
    m_catchUpAlerts = 0;
    m_arrivalClock = 0;
    // The backend needs a moment to reach the server before the first envelope of the backlog
    // arrives (slow networks: several seconds). After that, a short pause means it is through.
    m_catchUpTimer.start(kCatchUpFirstMs);
}

void MainWindow::endCatchUp()
{
    if (!m_catchingUp) return;
    m_catchingUp = false;
    m_catchUpTimer.stop();

    // The first few messages were announced one by one; one notification covers all the others.
    const int alerts = std::exchange(m_catchUpAlerts, 0);
    if (alerts > kCatchUpInlineAlerts) {
        const int more = alerts - kCatchUpInlineAlerts;
        if (m_notify.notifications)
            m_notifier->notify(QString(), tr("Corvus"), tr("%n more new message(s)", nullptr, more));
        if (m_notify.sound) m_sound->play(m_notify);
    }

    m_refreshListTimer.stop();
    refreshList();
    pumpThumbQueue(); // the thumbnails of the other chats may start now
}

void MainWindow::alertIncoming(const QString &key, const Message &m)
{
    if (!m_catchingUp) {
        alertIncomingNow(key, m);
        return;
    }
    // Same early exits as alertIncomingNow: only what would really have been announced counts.
    const auto it = m_convs.constFind(key);
    if (it == m_convs.constEnd() || it->muted) return;
    if (key == m_current && userIsLooking()) return;
    // A few messages right after the start are normal live messages: announce them as usual.
    // Everything beyond that is backlog and is only counted.
    if (m_catchUpAlerts++ < kCatchUpInlineAlerts) alertIncomingNow(key, m);
}

void MainWindow::alertIncomingNow(const QString &key, const Message &m)
{
    // A lock screen must not be undermined by a notification that shows the message text.
    if (m_locked || m_wiping) return;
    const auto it = m_convs.constFind(key);
    if (it == m_convs.constEnd() || it->muted) return;
    // Nothing to announce while the user is looking at this very conversation.
    if (key == m_current && userIsLooking()) return;

    // Notification and sound are independent switches.
    if (m_notify.notifications) {
        QString preview = m.viewOnce ? (m.viewOnceExpired ? tr("[View Once expired]") : tr("[View Once photo]"))
                                     : m.hasPoll ? tr("Poll: %1").arg(m.poll.question)
                                                 : m.text.simplified();
        if (preview.size() > 240) preview = preview.left(240) + QStringLiteral("…");
        if (!m.viewOnce && !m.hasPoll && preview.isEmpty() && !m.attachments.isEmpty()) {
            const Attachment &a = m.attachments.first();
            preview = a.isImage() ? tr("[Image]") : tr("[File] %1").arg(a.filename);
        }
        QString title = it->title, body;
        switch (m_notify.content) {
        case NotificationSettings::Hidden:
            title = tr("Corvus");
            body = tr("New message");
            break;
        case NotificationSettings::NameOnly:
            body = tr("New message");
            break;
        default:
            body = (it->isGroup && !m.sender.isEmpty()) ? m.sender + QStringLiteral(": ") + preview : preview;
            break;
        }
        // The sender's picture (or the letter placeholder) instead of a generic icon; not when the
        // notification is meant to hide who wrote.
        const QPixmap icon = m_notify.content == NotificationSettings::Hidden ? QPixmap() : avatarPixmap(*it);
        m_notifier->notify(key, title, body, icon);
    }
    if (m_notify.sound) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - m_lastSoundMs >= 700) { // a burst of messages should not become a burst of noise
            m_lastSoundMs = now;
            m_sound->play(m_notify);
        }
    }
}

void MainWindow::activateConversation(const QString &key)
{
    if (key.isEmpty()) { // the summary notification of a catch-up: just bring the window forward
        showNormal();
        raise();
        activateWindow();
        return;
    }
    if (!m_convs.contains(key)) return;
    showNormal();
    raise();
    activateWindow();
    m_showArchived = m_convs.value(key).archived;
    openConversation(key);
}

// "All media" of a conversation (images/videos, audio, links, files), like Signal Desktop.
void MainWindow::openMediaGallery(const QString &key)
{
    if (!m_convs.contains(key)) return;
    if (m_gallery) {
        if (m_galleryKey == key) {
            m_gallery->reload();
            m_gallery->show();
            m_gallery->raise();
            m_gallery->activateWindow();
            return;
        }
        m_gallery->close();
    }

    MediaGalleryHost host;
    host.messages = [this, key] { return m_convs.value(key).msgs; };
    host.fetch = [this, key](const Attachment &att, std::function<void(const QByteArray &, const QString &)> cb) {
        fetchAttachmentData(key, att, std::move(cb));
    };
    host.tempDir = [this] { return m_tmp.isValid() ? m_tmp.path() : QString(); };
    host.saved = [this](const QString &path) { showSavedToast(path); };
    host.showInChat = [this, key](qint64 ts) {
        activateConversation(key);
        // Let the chat finish loading before scrolling to the message.
        QTimer::singleShot(0, this, [this, key, ts] {
            if (m_current != key || !m_convs.contains(key)) return;
            const int index = findMessage(m_convs.value(key), ts, {});
            if (index >= 0) m_view->scrollToMessage(index);
        });
    };

    m_galleryKey = key;
    m_gallery = new MediaGalleryDialog(m_convs.value(key).title, host, this);
    m_gallery->show();
    m_gallery->raise();
    m_gallery->activateWindow();
}

void MainWindow::setMuted(const QString &key, bool muted)
{
    if (!m_convs.contains(key) || m_convs.value(key).muted == muted) return;
    m_convs.setField(key, QStringLiteral("muted"), muted);
    persist(Records::mute(key, muted));
    refreshList();
}

// Contact management -------------------------------------------------------

// Block / unblock through signal-cli ("block" / "unblock"): no more incoming messages, the
// state is synced to the phone. The local state is only kept after signal-cli confirmed it.
void MainWindow::setBlocked(const QString &key, bool blocked)
{
    if (isNoteToSelf(key)) return; // Note to Self cannot be blocked (like the official client)
    const auto it = m_convs.constFind(key);
    if (it == m_convs.constEnd() || it->blocked == blocked) return;
    const QString recipient = resolveKey(key);
    cliForChat(key).call(blocked ? QStringLiteral("block") : QStringLiteral("unblock"),
               QJsonObject{{QStringLiteral("recipient"), QJsonArray{backendLocalId(recipient)}}},
               [this, key, blocked](const QJsonValue &, const QString &err) {
        if (!err.isEmpty()) {
            return;
        }
        if (!m_convs.contains(key) || m_convs.value(key).blocked == blocked) return;
        m_convs.setField(key, QStringLiteral("blocked"), blocked);
        persist(Records::blocked(key, blocked));
        refreshList();
    });
}

void MainWindow::blockContact(const QString &key)
{
    const auto it = m_convs.constFind(key);
    if (it == m_convs.constEnd() || it->isGroup || it->blocked) return;
    if (QMessageBox::question(this, tr("Block contact"),
                              tr("Block %1? You will no longer receive messages or calls from this contact.")
                                  .arg(it->title))
        != QMessageBox::Yes)
        return;
    setBlocked(key, true);
}

// The "Message requests (N)" row of the chat list: hidden contacts that sent us a message.
void MainWindow::openMessageRequests()
{
    MessageRequestsDialog::RequestList requests;
    for (auto it = m_hiddenContacts.constBegin(); it != m_hiddenContacts.constEnd(); ++it) {
        if (m_declined.contains(it.key())) continue;
        const auto convIt = m_convs.constFind(it.key());
        if (convIt != m_convs.constEnd() && convIt->blocked) continue;
        QString title = convIt != m_convs.constEnd() && !convIt->title.isEmpty() ? convIt->title : it.value();
        if (title.isEmpty()) title = it.key();
        requests.append({it.key(), title});
    }
    if (requests.isEmpty()) return;

    auto acceptRequest = [this](const QString &key,
                                const std::function<void(const QString &)> &done) {
        const bool xmpp = Backends::kindOfConversation(key) == Backends::Kind::Xmpp;
        cliForChat(key).call(xmpp ? QStringLiteral("acceptContact") : QStringLiteral("removeContact"),
                             QJsonObject{{QStringLiteral("recipient"), backendLocalId(key)}},
                             [done](const QJsonValue &, const QString &err) { done(err); });
    };
    auto declineRequest = [this](const QString &key,
                                 const std::function<void(const QString &)> &done) {
        if (Backends::kindOfConversation(key) != Backends::Kind::Xmpp) {
            done(QString());
            return;
        }
        cliForChat(key).call(QStringLiteral("declineContact"),
                             QJsonObject{{QStringLiteral("recipient"), backendLocalId(key)}},
                             [done](const QJsonValue &, const QString &err) { done(err); });
    };
    auto blockRequest = [this](const QString &key,
                               const std::function<void(const QString &)> &done) {
        cliForChat(key).call(QStringLiteral("block"),
                             QJsonObject{{QStringLiteral("recipient"), QJsonArray{backendLocalId(key)}}},
                             [done](const QJsonValue &, const QString &err) { done(err); });
    };
    auto blockable = [](const QString &key) {
        return Backends::kindOfConversation(key) == Backends::Kind::Signal;
    };
    MessageRequestsDialog dlg(requests, acceptRequest, declineRequest, blockRequest, blockable, this);
    connect(&dlg, &MessageRequestsDialog::accepted, this, [this](const QString &key) {
        m_hiddenContacts.remove(key);
        m_declined.remove(key);
        // drop a stored "declined" record, if any
        rewriteHistoryAsync(Accounts::chatAccountKey(key), [this](int rc) {
            if (rc != SC_OK) handleHistoryWriteError(rc);
        });
        // The request's attachments were parked on the backend (F4); now that the sender is
        // accepted, they are fetched for real.
        fetchRequestAttachments(key);
        if (m_convs.contains(key)) {
            m_showArchived = false;
            switchConversation(key);
            m_convs.setField(key, QStringLiteral("unread"), 0);
            showConversation();
            focusComposer();
        }
        refreshList();
    });
    connect(&dlg, &MessageRequestsDialog::declined, this, [this](const QString &key) {
        m_declined.insert(key);
        persist(Records::requestDeclined(key));
        refreshList();
    });
    connect(&dlg, &MessageRequestsDialog::blockedContact, this, [this](const QString &key) {
        m_hiddenContacts.remove(key);
        m_declined.insert(key);
        persist(Records::requestDeclined(key));
        if (m_convs.contains(key)) {
            m_convs.setField(key, QStringLiteral("blocked"), true);
            persist(Records::blocked(key, true));
        }
        refreshList();
    });
    dlg.exec();
}

void MainWindow::applyNotifications(const NotificationSettings &notify)
{
    if (notify == m_notify) return;
    const bool typingWasEnabled = m_notify.typingIndicators;
    m_notify = notify;
    m_notify.save();
    applyNotificationSettings();
    if (!m_notify.typingIndicators) {
        stopLocalTyping();
        m_typingUntil.clear();
        updateTypingIndicator();
    } else if (!typingWasEnabled) {
        // Wait for the next real edit; restoring an existing draft must not start typing.
        m_localTypingTimer.stop();
    }
    if (!m_notify.readReceipts) {
        m_pendingReadReceipts.clear();
        m_pendingReadSyncs.clear();
        m_pendingReadSyncCount = 0;
        m_readSyncTimer.stop();
        m_readSyncScheduledKey.clear();
    }
    if (m_view) {
        m_view->setReadReceiptsEnabled(m_notify.readReceipts);
        m_view->setDeliveryStatusVisible(m_notify.showDeliveryStatus);
    }
}

// One window for everything (Settings → Configure Corvus …). General, Appearance and Notifications
// are applied through OK / Apply; the buttons of the other pages act at once and are wired here.
// The profile of an account is not here: it lives under Accounts → <protocol> → <account> → Profile … (openProfile).
void MainWindow::openSettings(int page)
{
    if (m_settings) { // already open: just bring it to the front
        m_settings->showPage(SettingsDialog::Page(page));
        m_settings->raise();
        m_settings->activateWindow();
        return;
    }
    SettingsDialog dlg(m_appearance, m_notify, m_sound, m_notifier, QSystemTrayIcon::isSystemTrayAvailable(), this);
    m_settings = &dlg;

    connect(&dlg, &SettingsDialog::applied, this, [this](const Appearance &ap, const NotificationSettings &ns) {
        applyAppearance(ap);
        applyNotifications(ns);
    });

    // Privacy, Advanced
    connect(dlg.privacyPage(), &PrivacyPage::changeProtectionRequested, this, [this] {
        changeHistoryProtection();
        syncSettingsDialog();
    });
    connect(dlg.privacyPage(), &PrivacyPage::appLockEnabledChanged, this, &MainWindow::setAppLockEnabled);
    connect(dlg.privacyPage(), &PrivacyPage::appLockTimeoutChanged, this, &MainWindow::setAppLockTimeout);
    connect(dlg.privacyPage(), &PrivacyPage::appLockPasswordRequested, this, &MainWindow::changeAppLockPassword);
    connect(dlg.privacyPage(), &PrivacyPage::duressPasswordRequested, this, &MainWindow::setDuressPassword);
    connect(dlg.privacyPage(), &PrivacyPage::duressPasswordRemoveRequested, this, &MainWindow::removeDuressPassword);
    AdvancedPage *adv = dlg.advancedPage();
    connect(adv, &AdvancedPage::chooseBackendRequested, this, [this](int kind) {
        chooseBackend(static_cast<Backends::Kind>(kind));
        syncSettingsDialog();
    });
    connect(adv, &AdvancedPage::addAccountRequested, this, [this](int kind) {
        addBackendAccount(kind);
        syncSettingsDialog();
    });
    connect(adv, &AdvancedPage::backendEnabledChanged, this, [this](int kind, bool on) {
        setBackendEnabled(static_cast<Backends::Kind>(kind), on);
    });
    connect(adv, &AdvancedPage::checkForUpdateRequested, this, [this] { checkForUpdates(); });
    connect(adv, &AdvancedPage::reconnectRequested, this, [this] {
        reconnect();
        syncSettingsDialog();
    });
    connect(adv, &AdvancedPage::giphyKeyRequested, this, [this] {
        configureGiphyApiKey();
        syncSettingsDialog();
    });

    syncSettingsDialog();
    dlg.showPage(SettingsDialog::Page(page));
    dlg.exec();
    m_settings = nullptr;
}

// Brings the pages that show state of the application (connection, paths, key) up to date.
void MainWindow::syncSettingsDialog()
{
    if (!m_settings) return;
    const QString histKey = activeAccountKey();
    HistoryStore *store = histKey.isEmpty() ? &m_store : storeFor(histKey);
    m_settings->privacyPage()->setHistory(historyPath(histKey), m_historyProtectionMode, store && store->isOpen());
    m_settings->privacyPage()->setAppLock(m_appLock);
    for (const Backends::Kind kind : Backends::all()) {
        const bool isActive = kind == m_backend;
        m_settings->advancedPage()->setBackend(static_cast<int>(kind), Backends::resolve(kind),
                                               isActive ? backendDescription() : QString(),
                                               Backends::enabled(kind));
    }
    QString key, error;
    const bool known = GiphyApiKeyStore::load(key, error);
    m_settings->advancedPage()->setGiphyKeyState(known, !key.isEmpty());
}

void MainWindow::reportProfileStatus(const QString &message, bool error)
{
    if (m_profilePage) m_profilePage->setStatus(message, error);
}

void MainWindow::loadSignalUsername()
{
    const QString profileKey = m_profileAccountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Signal) : m_profileAccountKey;
    AccountSession *ps = session(profileKey);
    SignalCli *client = ps && ps->cli ? ps->cli : &cliFor(Backends::Kind::Signal);
    const QString ownAccount = ps ? ps->accountId : accountOf(Backends::Kind::Signal);
    client->call(QStringLiteral("listContacts"),
               {{QStringLiteral("recipients"), QJsonArray{ownAccount}}},
               [this, ownAccount](const QJsonValue &res, const QString &err) {
        if (!m_profilePage) return;
        if (!err.isEmpty()) {
            m_profilePage->setCurrentUsername(tr("unavailable"));
            reportProfileStatus(tr("Could not read your Signal username: %1").arg(err), true);
            return;
        }

        bool accountFound = false;
        QString currentUsername;
        QString currentName;
        for (const QJsonValue &value : res.toArray()) {
            const QJsonObject account = value.toObject();
            if (account.value(QStringLiteral("number")).toString() == ownAccount ||
                account.value(QStringLiteral("uuid")).toString() == ownAccount) {
                accountFound = true;
                currentUsername = account.value(QStringLiteral("username")).toString();
                // The display name is the profile's given + family name (signal-cli also has a
                // plain "name" for contacts; it is the fallback).
                const QJsonObject profile = account.value(QStringLiteral("profile")).toObject();
                QString given = profile.value(QStringLiteral("givenName")).toString();
                QString family = profile.value(QStringLiteral("familyName")).toString();
                if (given.isEmpty() && family.isEmpty()) {
                    given = account.value(QStringLiteral("givenName")).toString();
                    family = account.value(QStringLiteral("familyName")).toString();
                }
                currentName = (given + QLatin1Char(' ') + family).trimmed();
                if (currentName.isEmpty()) currentName = account.value(QStringLiteral("name")).toString();
                break;
            }
        }
        m_profilePage->setCurrentUsername(!accountFound ? tr("unavailable")
                                            : currentUsername.isEmpty() ? tr("not set") : currentUsername);
        if (accountFound) m_profilePage->setCurrentDisplayName(currentName);
        loadOwnAvatar();
    });
}

// The avatar of this account: first the profile picture, then (as the other avatars do) the address book.
void MainWindow::loadOwnAvatar()
{
    const QString profileKey = m_profileAccountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Signal) : m_profileAccountKey;
    AccountSession *ps = session(profileKey);
    SignalCli *client = ps && ps->cli ? ps->cli : &cliFor(Backends::Kind::Signal);
    const QString ownAccount = ps ? ps->accountId : accountOf(Backends::Kind::Signal);
    if (!m_profilePage || ownAccount.isEmpty() || !client->isRunning()) return;
    auto show = [this](const QByteArray &data) {
        if (!m_profilePage) return;
        const QImage img = data.isEmpty() ? QImage() : AttachmentUtil::imageFromData(data);
        m_profilePage->setAvatar(img.isNull() ? QPixmap() : roundAvatar(img, 80));
    };
    auto dataOf = [](const QJsonValue &res) {
        return QByteArray::fromBase64(res.toObject().value(QStringLiteral("data")).toString().toLatin1());
    };
    client->call(QStringLiteral("getAvatar"), {{QStringLiteral("profile"), ownAccount}},
               [this, client, ownAccount, show, dataOf](const QJsonValue &res, const QString &err) {
                   const QByteArray data = err.isEmpty() ? dataOf(res) : QByteArray();
                   if (!data.isEmpty()) {
                       show(data);
                       return;
                   }
                   client->call(QStringLiteral("getAvatar"), {{QStringLiteral("contact"), ownAccount}},
                              [show, dataOf](const QJsonValue &res2, const QString &err2) {
                                  show(err2.isEmpty() ? dataOf(res2) : QByteArray());
                              });
               });
}

void MainWindow::applySignalUsername(const QString &username)
{
    const QString profileKey = m_profileAccountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Signal) : m_profileAccountKey;
    AccountSession *ps = session(profileKey);
    SignalCli *client = ps && ps->cli ? ps->cli : &cliFor(Backends::Kind::Signal);
    const QString ownAccount = ps ? ps->accountId : accountOf(Backends::Kind::Signal);
    if (ownAccount.isEmpty() || !client->isRunning()) {
        reportProfileStatus(tr("Connect to corvus-cli before editing your profile."), true);
        return;
    }
    client->call(QStringLiteral("updateAccount"),
               {{QStringLiteral("username"), username}, {QStringLiteral("deleteUsername"), false}},
               [this](const QJsonValue &result, const QString &updateError) {
        if (!updateError.isEmpty()) {
            reportProfileStatus(tr("Could not change your Signal username: %1").arg(updateError), true);
            return;
        }
        const QString updatedUsername = result.toObject().value(QStringLiteral("username")).toString();
        if (m_profilePage && !updatedUsername.isEmpty()) m_profilePage->setCurrentUsername(updatedUsername);
        reportProfileStatus(updatedUsername.isEmpty() ? tr("Signal username updated.")
                                                      : tr("Signal username: %1").arg(updatedUsername),
                            false);
    });
}

// XEP-0084 publishes PNG avatars. Scale the chosen picture to at most 96 px and store
// it as PNG in the temporary directory; an empty result means it could not be read.
static QString prepareXmppAvatar(const QString &path, const QString &dir)
{
    const QImage source(path);
    if (source.isNull()) return {};
    const QImage prepared = source.width() > 96 || source.height() > 96
                                ? source.scaled(96, 96, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                                : source;
    const QString out = dir + QStringLiteral("/avatar-") +
                        QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".png");
    return prepared.save(out, "PNG") ? out : QString();
}

// Accounts → <protocol> → <account> → Profile …: the profile of one account in its own window.
// Signal has a username, Matrix has a display name and an avatar; XMPP shows the
// Jabber ID and lets the user change the avatar only.
void MainWindow::openProfile(Backends::Kind kind, const QString &accountKey)
{
    const QString requestedKey = accountKey.isEmpty() ? primaryAccountKey(kind) : accountKey;
    if (m_profilePage) { // one window at a time: bring it to the front
        if (QWidget *w = m_profilePage->window()) {
            w->raise();
            w->activateWindow();
        }
        return;
    }
    m_profileAccountKey = requestedKey;

    const bool signal = kind == Backends::Kind::Signal;
    const bool irc = kind == Backends::Kind::Irc;
    const bool xmpp = kind == Backends::Kind::Xmpp;
    const bool telegram = kind == Backends::Kind::Telegram;
    AccountSession *profileSession = session(m_profileAccountKey);
    SignalCli *profileClient = profileSession && profileSession->cli ? profileSession->cli : &cliFor(kind);
    const QString account = profileSession ? profileSession->accountId : accountOf(kind);
    auto *page = new ProfilePage;
    page->setUsernameSectionVisible(signal);
    page->setEditable(!irc && !xmpp);
    page->setAvatarEditable(!irc);
    page->setDisplayNameHint(signal ? tr("Name shown to your Signal contacts:")
                                    : irc ? tr("Nickname on this IRC server:")
                                    : xmpp ? tr("Jabber ID on this XMPP server:")
                                    : telegram ? tr("Name shown to your Telegram contacts:")
                                               : tr("Name shown to your Matrix contacts:"));
    if (irc) page->setOfflineText(tr("Connect to corvus-irc to view your IRC profile."));
    if (xmpp) page->setOfflineText(tr("Connect to corvus-xmpp to edit your XMPP profile."));
    if (telegram) page->setOfflineText(tr("Connect to corvus-gram to edit your Telegram profile."));
    // The account id is not a phone number in Matrix, so it is shown as it is.
    page->setAccountLabel(account.isEmpty() ? tr("no account")
                          : signal             ? SignalCli::maskNumbers(account)
                                               : account);
    page->setConnected(!account.isEmpty() && profileClient->isRunning());
    m_profilePage = page;

    ProfileDialog dlg(tr("%1 profile").arg(Backends::name(kind)), page, this);
    if (signal) {
        connect(page, &ProfilePage::usernameChosen, this, &MainWindow::applySignalUsername);
        connect(page, &ProfilePage::displayNameChosen, this, [this](const QString &name) {
            sendProfileUpdate({{QStringLiteral("givenName"), name},
                               {QStringLiteral("familyName"), QString()},
                               {QStringLiteral("removeAvatar"), false}},
                              tr("Signal display name updated."), [this, name] {
                                  if (m_profilePage) m_profilePage->setCurrentDisplayName(name);
                              });
        });
        connect(page, &ProfilePage::avatarChosen, this, [this](const QString &path) {
            const QString staged = SignalCli::stageFiles({path}, m_tmp.path() + QStringLiteral("/avatar-") +
                                                                  QUuid::createUuid().toString(QUuid::WithoutBraces)).first();
            sendProfileUpdate({{QStringLiteral("avatar"), staged}, {QStringLiteral("removeAvatar"), false}},
                              tr("Signal avatar updated."), [this, staged] {
                                  if (!m_profilePage) return;
                                  const QImage img(staged);
                                  m_profilePage->setAvatar(img.isNull() ? QPixmap() : roundAvatar(img, 80));
                              });
        });
        connect(page, &ProfilePage::avatarRemoveRequested, this, [this] {
            sendProfileUpdate({{QStringLiteral("removeAvatar"), true}}, tr("Signal avatar removed."), [this] {
                if (m_profilePage) m_profilePage->setAvatar(QPixmap());
            });
        });
        // Only a running backend can answer; the page says why when it cannot.
        if (!account.isEmpty() && profileClient->isRunning()) loadSignalUsername();
    } else if (irc) {
        if (!account.isEmpty() && profileClient->isRunning()) {
            profileClient->call(QStringLiteral("getProfile"), {}, [this](const QJsonValue &res, const QString &err) {
                if (!m_profilePage || !err.isEmpty()) return;
                m_profilePage->setCurrentDisplayName(res.toObject().value(QStringLiteral("name")).toString());
            });
        }
    } else {
        // Matrix has a display name and an avatar; XMPP only the avatar.
        if (!xmpp) {
            connect(page, &ProfilePage::displayNameChosen, this, [this, kind](const QString &name) {
                sendBackendProfileUpdate(kind, {{QStringLiteral("displayName"), name}},
                                         tr("%1 display name updated.").arg(Backends::name(kind)),
                                         [this, name] {
                                             if (m_profilePage) m_profilePage->setCurrentDisplayName(name);
                                         });
            });
            connect(page, &ProfilePage::avatarChosen, this, [this, kind](const QString &path) {
                // The backend reads the file; the copy in the temporary directory survives
                // until Corvus quits.
                const QString staged = SignalCli::stageFiles({path}, m_tmp.path() + QStringLiteral("/avatar-") +
                                                                      QUuid::createUuid().toString(QUuid::WithoutBraces)).first();
                sendBackendProfileUpdate(kind, {{QStringLiteral("avatar"), staged}},
                                         tr("%1 avatar updated.").arg(Backends::name(kind)),
                                         [this, kind] { loadBackendProfile(kind); });
            });
        } else {
            connect(page, &ProfilePage::avatarChosen, this, [this, kind](const QString &path) {
                const QString staged = prepareXmppAvatar(path, m_tmp.path());
                if (staged.isEmpty()) {
                    reportProfileStatus(tr("Could not read the chosen image."), true);
                    return;
                }
                sendBackendProfileUpdate(kind, {{QStringLiteral("avatar"), staged},
                                                {QStringLiteral("removeAvatar"), false}},
                                         tr("XMPP avatar updated."), [this, staged] {
                                             if (!m_profilePage) return;
                                             const QImage img(staged);
                                             m_profilePage->setAvatar(img.isNull() ? QPixmap() : roundAvatar(img, 80));
                                         });
            });
        }
        connect(page, &ProfilePage::avatarRemoveRequested, this, [this, kind, xmpp] {
            sendBackendProfileUpdate(kind, {{QStringLiteral("removeAvatar"), true}},
                                     tr("%1 avatar removed.").arg(Backends::name(kind)),
                                     [this] {
                                         if (m_profilePage) m_profilePage->setAvatar(QPixmap());
                                     });
        });
        loadBackendProfile(kind);
    }

    dlg.exec();
    m_profilePage = nullptr;
    m_profileAccountKey.clear();
}

// Display name and avatar of a Matrix or XMPP account, as the backend keeps them.
void MainWindow::loadBackendProfile(Backends::Kind kind)
{
    const QString profileKey = m_profileAccountKey.isEmpty() ? primaryAccountKey(kind) : m_profileAccountKey;
    AccountSession *ps = session(profileKey);
    SignalCli *client = ps && ps->cli ? ps->cli : &cliFor(kind);
    const QString account = ps ? ps->accountId : accountOf(kind);
    if (!m_profilePage) return;
    if (account.isEmpty() || !client->isRunning()) {
        reportProfileStatus(tr("Connect to %1 before editing your profile.").arg(Backends::program(kind)), true);
        return;
    }
    client->call(QStringLiteral("getProfile"), {}, [this, kind](const QJsonValue &res, const QString &err) {
        if (!m_profilePage) return;
        if (!err.isEmpty()) {
            reportProfileStatus(tr("Could not read your %1 profile: %2").arg(Backends::name(kind), err), true);
            return;
        }
        const QJsonObject profile = res.toObject();
        QString name = profile.value(QStringLiteral("displayName")).toString();
        if (name.isEmpty()) name = profile.value(QStringLiteral("name")).toString();
        m_profilePage->setCurrentDisplayName(name);
        const QByteArray data =
            QByteArray::fromBase64(profile.value(QStringLiteral("avatar")).toString().toLatin1());
        const QImage img = data.isEmpty() ? QImage() : AttachmentUtil::imageFromData(data);
        m_profilePage->setAvatar(img.isNull() ? QPixmap() : roundAvatar(img, 80));
    });
}

void MainWindow::sendBackendProfileUpdate(Backends::Kind kind, const QJsonObject &params,
                                          const QString &successMessage,
                                          const std::function<void()> &onSuccess)
{
    if (!m_profilePage) return;
    const QString profileKey = m_profileAccountKey.isEmpty() ? primaryAccountKey(kind) : m_profileAccountKey;
    AccountSession *ps = session(profileKey);
    SignalCli *client = ps && ps->cli ? ps->cli : &cliFor(kind);
    if (!client->isRunning()) {
        reportProfileStatus(tr("Connect to %1 before editing your profile.").arg(Backends::program(kind)), true);
        return;
    }
    client->call(QStringLiteral("updateProfile"), params,
                 [this, kind, successMessage, onSuccess](const QJsonValue &, const QString &err) {
                     if (err.isEmpty() && onSuccess) onSuccess();
                     reportProfileStatus(err.isEmpty()
                                             ? successMessage
                                             : tr("Could not update your %1 profile: %2")
                                                   .arg(Backends::name(kind), err),
                                         !err.isEmpty());
                 });
}

void MainWindow::sendProfileUpdate(const QJsonObject &params, const QString &successMessage,
                                   const std::function<void()> &onSuccess)
{
    const QString profileKey = m_profileAccountKey.isEmpty() ? primaryAccountKey(Backends::Kind::Signal) : m_profileAccountKey;
    AccountSession *ps = session(profileKey);
    SignalCli *client = ps && ps->cli ? ps->cli : &cliFor(Backends::Kind::Signal);
    const QString ownAccount = ps ? ps->accountId : accountOf(Backends::Kind::Signal);
    if (ownAccount.isEmpty() || !client->isRunning()) {
        reportProfileStatus(tr("Connect to corvus-cli before editing your profile."), true);
        return;
    }
    client->call(QStringLiteral("updateProfile"), params,
                                       [this, successMessage, onSuccess](const QJsonValue &, const QString &err) {
        if (err.isEmpty() && onSuccess) onSuccess();
        reportProfileStatus(err.isEmpty() ? successMessage
                                          : tr("Could not update your Signal profile: %1").arg(err),
                            !err.isEmpty());
    });
}

void MainWindow::configureGiphyApiKey()
{
    QString currentKey;
    QString error;
    if (!GiphyApiKeyStore::load(currentKey, error)) {
        QMessageBox::warning(this, tr("GIPHY API key"), error);
        return;
    }
    bool accepted = false;
    const QString apiKey = QInputDialog::getText(
        this, tr("GIPHY API key"),
        tr("Enter your GIPHY API key. Create one at developers.giphy.com/dashboard."),
        QLineEdit::Password, currentKey, &accepted).trimmed();
    if (!accepted) return;
    const bool stored = apiKey.isEmpty()
        ? GiphyApiKeyStore::clear(error)
        : GiphyApiKeyStore::save(apiKey, error);
    if (!stored) QMessageBox::warning(this, tr("GIPHY API key"), error);
}

// Emoji / GIF popup above the message field.
void MainWindow::showComposerPicker()
{
    m_pickAction = [this](const QString &e) {
        m_input->insertPlainText(e);
        m_input->setFocus();
    };
    const Backends::Kind pickerKind = Backends::kindOfConversation(m_current);
    // Stickers are a Signal feature.
    m_picker->setGifsAvailable(supportsGifs(pickerKind));
    m_picker->setStickersAvailable(pickerKind == Backends::Kind::Signal);
    m_picker->popup(m_emojiBtn->mapToGlobal(QPoint(0, -m_picker->height() - 4)));
}

void MainWindow::sendSticker(const QString &packId, int stickerId, const QByteArray &imageData)
{
    if (packId.isEmpty() || stickerId < 0 || imageData.isEmpty() || !m_convs.contains(m_current)) return;
    const Conversation c = m_convs.value(m_current);
    if (m_editKey.size() > 0) return;

    const Quote quote = m_replyQuote;
    // Send stickers as a standalone Signal sticker message. Do not include an
    // explicit (even empty) message body alongside the sticker reference.
    QJsonObject params{{QStringLiteral("sticker"),
                        packId + QLatin1Char(':') + QString::number(stickerId)}};
    if (quote.valid && !quote.authorKey.isEmpty()) {
        params[QStringLiteral("quoteTimestamp")] = QJsonValue(static_cast<qint64>(quote.id));
        params[QStringLiteral("quoteAuthor")] = backendLocalId(quote.authorKey);
        params[QStringLiteral("quoteMessage")] = quote.text;
    }
    addRecipient(params, c);

    Attachment attachment;
    attachment.contentType = QStringLiteral("image/webp");
    attachment.filename = QStringLiteral("signal-sticker:%1:%2.webp").arg(packId).arg(stickerId);
    const QImage image = AttachmentUtil::imageFromData(imageData);
    if (!image.isNull()) {
        attachment.width = image.width();
        attachment.height = image.height();
        attachment.thumb = AttachmentUtil::makeThumbnail(image);
    } else {
        attachment.thumb = imageData;
    }

    Message preview;
    preview.time = QDateTime::currentDateTime();
    preview.outgoing = true;
    preview.authorKey = accountOfChat(c.key);
    preview.expiresInSeconds = c.expirationSeconds;
    preview.quote = quote;
    preview.attachments.append(attachment);
    const Conversation target = m_convs.value(m_current);
    qint64 temporaryTimestamp = preview.ts();
    while (findMessage(target, temporaryTimestamp, {}) >= 0) {
        ++temporaryTimestamp;
        preview.time = QDateTime::fromMSecsSinceEpoch(temporaryTimestamp);
    }
    preview.orderTs = std::max(preview.ts(), (target.msgs.isEmpty() ? qint64(0) : target.msgs.last().sortTs()) + 1);

    const QString key = c.key;
    const QString pendingId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    PendingSend pending;
    pending.conversationKey = key;
    pending.temporaryTimestamp = temporaryTimestamp;
    pending.message = preview;
    m_pendingSends.insert(pendingId, pending);
    m_convs.insertMessage(key, preview, preview.orderTs);
    m_replyQuote = Quote();
    updateReplyBar();
    showConversation(true);

    cliForChat(key).call(QStringLiteral("send"), params,
               [this, pendingId, key, quote](const QJsonValue &result, const QString &error) {
        auto it = m_pendingSends.find(pendingId);
        if (it == m_pendingSends.end()) return;
        if (!error.isEmpty() && !it->echoReceived) {
            const PendingSend pending = it.value();
            removePendingPreview(pending);
            m_pendingSends.erase(it);
            if (key == m_current && !m_replyQuote.valid && quote.valid) {
                m_replyQuote = quote;
                updateReplyBar();
            } else if (key != m_current && quote.valid && !m_drafts.value(key).reply.valid) {
                m_drafts[key].reply = quote;
            }
            if (SafetyNumber::isUntrustedIdentityError(error)) checkIdentities(key, true);
            return;
        }
        if (it->echoReceived) {
            m_pendingSends.erase(it);
            return;
        }
        qint64 timestamp = result.toObject().value(QStringLiteral("timestamp")).toVariant().toLongLong();
        if (timestamp <= 0) timestamp = QDateTime::currentMSecsSinceEpoch();
        finalizePendingSend(pendingId, timestamp);
        checkSendResults(result);
    });
}

void MainWindow::downloadAndSendGif(const QString &conversationKey, const QUrl &url, const QUrl &sentAnalyticsUrl)
{
    if (!m_convs.contains(conversationKey) || url.scheme() != QLatin1String("https") || !m_tmp.isValid()) {
        return;
    }
    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", "corvus");
    QNetworkReply *reply = m_nam.get(request);
    connect(reply, &QNetworkReply::metaDataChanged, this, [this, reply] {
        const qint64 length = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
        if (length > kMaxAttachment) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, sentAnalyticsUrl, conversationKey] {
        const QByteArray data = reply->readAll();
        const QString error = reply->errorString();
        const bool ok = reply->error() == QNetworkReply::NoError && !data.isEmpty() && data.size() <= kMaxAttachment;
        reply->deleteLater();
        if (m_current != conversationKey) {
            return;
        }
        if (!ok) {
            return;
        }

        QString suffix = QFileInfo(reply->url().path()).suffix().toLower();
        if (suffix != QLatin1String("gif")) suffix = QStringLiteral("gif");
        const QString path = m_tmp.path() + QStringLiteral("/giphy-") +
                             QUuid::createUuid().toString(QUuid::WithoutBraces) + QLatin1Char('.') + suffix;
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) {
            return;
        }
        file.close();
        m_pendingGifAnalyticsUrl = sentAnalyticsUrl;
        addPendingFiles({path});
        sendMessage();
    });
}

void MainWindow::registerGiphyAnalytics(const QUrl &url)
{
    if (!GiphyPicker::isGiphyAnalyticsUrl(url)) return;
    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", "corvus");
    QNetworkReply *reply = m_nam.get(request);
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
}
