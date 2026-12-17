#include "IrcAccountDialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace {

bool validServer(const QString &server)
{
    if (server.isEmpty()) return false;
    for (const QChar c : server) {
        if (c.isSpace() || c.unicode() < 0x20) return false;
    }
    return !server.contains(QLatin1String("://"));
}

bool validNick(const QString &nick)
{
    if (nick.isEmpty()) return false;
    for (const QChar c : nick) {
        if (c.isSpace() || c == QLatin1Char('#') || c == QLatin1Char('&') || c == QLatin1Char(':')
            || c == QLatin1Char('!') || c == QLatin1Char('@') || c == QLatin1Char(',')
            || c.unicode() < 0x20)
            return false;
    }
    return true;
}

bool parseChannel(const QString &raw, QString *out)
{
    QString channel = raw.trimmed();
    if (channel.isEmpty()) return false;
    if (!channel.startsWith(QLatin1Char('#')) && !channel.startsWith(QLatin1Char('&')))
        channel.prepend(QLatin1Char('#'));
    if (channel.size() < 2) return false;
    for (const QChar c : channel) {
        if (c.isSpace() || c == QLatin1Char(',') || c == QLatin1Char('\x07') || c.unicode() < 0x20)
            return false;
    }
    *out = channel;
    return true;
}

} // namespace

IrcAccountDialog::IrcAccountDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Add IRC account"));
    setObjectName(QStringLiteral("ircAccountDialog"));

    auto *lay = new QVBoxLayout(this);
    auto *intro = new QLabel(tr("Corvus connects to one IRC server with one nickname. "
                                "Each server gets its own account."));
    intro->setWordWrap(true);
    lay->addWidget(intro);

    auto *form = new QFormLayout;
    m_server = new QLineEdit(QStringLiteral("irc.libera.chat"));
    m_server->setObjectName(QStringLiteral("ircServer"));
    m_server->setPlaceholderText(QStringLiteral("irc.libera.chat"));
    form->addRow(tr("Server:"), m_server);

    m_port = new QSpinBox;
    m_port->setObjectName(QStringLiteral("ircPort"));
    m_port->setRange(1, 65535);
    m_port->setValue(6697);
    form->addRow(tr("Port:"), m_port);

    m_tls = new QCheckBox(tr("Use TLS"));
    m_tls->setObjectName(QStringLiteral("ircTls"));
    m_tls->setChecked(true);
    form->addRow(QString(), m_tls);

    m_nick = new QLineEdit;
    m_nick->setObjectName(QStringLiteral("ircNick"));
    m_nick->setPlaceholderText(tr("your nickname, e.g. alice"));
    form->addRow(tr("Nickname:"), m_nick);

    m_saslPassword = new QLineEdit;
    m_saslPassword->setObjectName(QStringLiteral("ircSaslPassword"));
    m_saslPassword->setEchoMode(QLineEdit::Password);
    m_saslPassword->setPlaceholderText(tr("optional: SASL PLAIN password"));
    form->addRow(tr("SASL password:"), m_saslPassword);

    m_serverPassword = new QLineEdit;
    m_serverPassword->setObjectName(QStringLiteral("ircServerPassword"));
    m_serverPassword->setEchoMode(QLineEdit::Password);
    m_serverPassword->setPlaceholderText(tr("optional: server password (PASS)"));
    form->addRow(tr("Server password:"), m_serverPassword);

    m_channels = new QLineEdit;
    m_channels->setObjectName(QStringLiteral("ircChannels"));
    m_channels->setPlaceholderText(tr("optional: #corvus, #another-channel"));
    form->addRow(tr("Channels:"), m_channels);
    lay->addLayout(form);

    auto *channelHint = new QLabel(tr("Channels are joined after signing in. Separate several "
                                       "channels with commas. A leading # can be left out."));
    channelHint->setWordWrap(true);
    lay->addWidget(channelHint);

    m_hint = new QLabel;
    m_hint->setObjectName(QStringLiteral("ircHint"));
    m_hint->setTextFormat(Qt::PlainText);
    m_hint->setWordWrap(true);
    lay->addWidget(m_hint);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Sign in"));
    lay->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &IrcAccountDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    connect(m_server, &QLineEdit::textChanged, this, &IrcAccountDialog::refreshOk);
    connect(m_nick, &QLineEdit::textChanged, this, &IrcAccountDialog::refreshOk);
    connect(m_channels, &QLineEdit::textChanged, this, &IrcAccountDialog::refreshOk);
    connect(m_port, &QSpinBox::valueChanged, this, &IrcAccountDialog::refreshOk);
    connect(m_tls, &QCheckBox::toggled, this, &IrcAccountDialog::tlsToggled);
    refreshOk();
}

QString IrcAccountDialog::server() const
{
    return m_server->text().trimmed();
}

int IrcAccountDialog::port() const
{
    return m_port->value();
}

bool IrcAccountDialog::tls() const
{
    return m_tls->isChecked();
}

QString IrcAccountDialog::nick() const
{
    return m_nick->text().trimmed();
}

QString IrcAccountDialog::saslPassword() const
{
    return m_saslPassword->text();
}

QString IrcAccountDialog::serverPassword() const
{
    return m_serverPassword->text();
}

QStringList IrcAccountDialog::channels() const
{
    QStringList result;
    const QStringList parts = m_channels->text().split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        QString channel;
        if (parseChannel(part, &channel) && !result.contains(channel)) result << channel;
    }
    return result;
}

void IrcAccountDialog::tlsToggled(bool on)
{
    // Follow the usual default ports while the user has not chosen anything else.
    if (on && m_port->value() == 6667) m_port->setValue(6697);
    else if (!on && m_port->value() == 6697) m_port->setValue(6667);
    refreshOk();
}

void IrcAccountDialog::accept()
{
    refreshOk();
    const QStringList parts = m_channels->text().split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        QString channel;
        if (!parseChannel(part, &channel)) return;
    }
    if (server().isEmpty() || !validServer(server()) || !validNick(nick())) return;
    QDialog::accept();
}

void IrcAccountDialog::refreshOk()
{
    const bool serverOk = validServer(server());
    const bool nickOk = validNick(nick());
    bool channelsOk = true;
    const QStringList parts = m_channels->text().split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        QString channel;
        if (!parseChannel(part, &channel)) {
            channelsOk = false;
            break;
        }
    }
    const bool ready = serverOk && nickOk && channelsOk;
    if (auto *buttons = findChild<QDialogButtonBox *>()) {
        if (auto *ok = buttons->button(QDialogButtonBox::Ok)) ok->setEnabled(ready);
    }
    if (!serverOk) {
        m_hint->setText(tr("Enter the server host name without a scheme, e.g. irc.libera.chat."));
        return;
    }
    if (!nickOk) {
        m_hint->setText(tr("Enter a nickname without spaces or # & : ! @ ,"));
        return;
    }
    if (!channelsOk) {
        m_hint->setText(tr("Enter channel names without spaces, separated by commas."));
        return;
    }
    m_hint->setText(tr("Signs in as %1 on %2:%3%4.")
                        .arg(nick(), server(), QString::number(port()),
                             tls() ? QString() : tr(" without TLS")));
}
