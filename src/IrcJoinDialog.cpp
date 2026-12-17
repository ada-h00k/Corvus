#include "IrcJoinDialog.h"

#include "SignalCli.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QStringList>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
constexpr int kNameRole = Qt::UserRole;
}

IrcJoinDialog::IrcJoinDialog(SignalCli &cli, QWidget *parent) : QDialog(parent), m_cli(cli)
{
    setWindowTitle(tr("Join IRC channel"));
    setObjectName(QStringLiteral("ircJoinDialog"));
    setMinimumWidth(520);
    resize(640, 480);

    auto *root = new QVBoxLayout(this);

    auto *searchRow = new QHBoxLayout;
    m_search = new QLineEdit;
    m_search->setObjectName(QStringLiteral("ircChannelSearch"));
    m_search->setPlaceholderText(tr("Filter channels …"));
    m_search->setClearButtonEnabled(true);
    m_refresh = new QPushButton(tr("Refresh"));
    m_refresh->setObjectName(QStringLiteral("ircChannelRefresh"));
    searchRow->addWidget(m_search, 1);
    searchRow->addWidget(m_refresh);
    root->addLayout(searchRow);

    m_channels = new QTreeWidget;
    m_channels->setObjectName(QStringLiteral("ircChannelList"));
    m_channels->setRootIsDecorated(false);
    m_channels->setColumnCount(3);
    m_channels->setHeaderLabels({tr("Channel"), tr("Users"), tr("Topic")});
    m_channels->header()->setStretchLastSection(false);
    m_channels->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_channels->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_channels->header()->setSectionResizeMode(2, QHeaderView::Stretch);
    root->addWidget(m_channels, 1);

    auto *listButtons = new QHBoxLayout;
    listButtons->addStretch(1);
    m_joinSelected = new QPushButton(tr("Join selected"));
    m_joinSelected->setObjectName(QStringLiteral("ircChannelJoin"));
    listButtons->addWidget(m_joinSelected);
    root->addLayout(listButtons);

    auto *directRow = new QHBoxLayout;
    directRow->addWidget(new QLabel(tr("Or join:")));
    m_target = new QLineEdit;
    m_target->setObjectName(QStringLiteral("ircChannelTarget"));
    m_target->setPlaceholderText(tr("#channel or #channel key"));
    directRow->addWidget(m_target, 1);
    m_joinTarget = new QPushButton(tr("Join"));
    m_joinTarget->setObjectName(QStringLiteral("ircChannelJoinTarget"));
    directRow->addWidget(m_joinTarget);
    root->addLayout(directRow);

    m_status = new QLabel;
    m_status->setObjectName(QStringLiteral("ircChannelStatus"));
    m_status->setTextFormat(Qt::PlainText); // error texts can carry remote data
    m_status->setWordWrap(true);
    root->addWidget(m_status);

    auto *bottom = new QHBoxLayout;
    bottom->addStretch(1);
    auto *close = new QPushButton(tr("Close"));
    bottom->addWidget(close);
    root->addLayout(bottom);

    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_refresh, &QPushButton::clicked, this, &IrcJoinDialog::loadChannels);
    connect(m_search, &QLineEdit::textChanged, this, &IrcJoinDialog::applyFilter);
    connect(m_joinSelected, &QPushButton::clicked, this, &IrcJoinDialog::joinFromList);
    connect(m_channels, &QTreeWidget::itemDoubleClicked, this, [this] { joinFromList(); });
    connect(m_channels, &QTreeWidget::currentItemChanged, this, [this] { updateButtons(); });
    connect(m_target, &QLineEdit::textChanged, this, [this] { updateButtons(); });
    connect(m_target, &QLineEdit::returnPressed, this, &IrcJoinDialog::joinTarget);
    connect(m_joinTarget, &QPushButton::clicked, this, &IrcJoinDialog::joinTarget);

    loadChannels();
}

void IrcJoinDialog::setStatus(const QString &text, bool error)
{
    m_status->setText(text);
    m_status->setStyleSheet(error ? QStringLiteral("color: #c0392b;") : QString());
}

void IrcJoinDialog::setBusy(bool busy)
{
    m_busy = busy;
    m_search->setEnabled(!busy);
    m_refresh->setEnabled(!busy);
    m_channels->setEnabled(!busy);
    m_target->setEnabled(!busy);
    updateButtons();
}

void IrcJoinDialog::updateButtons()
{
    const bool ready = !m_busy;
    m_joinSelected->setEnabled(ready && m_channels->currentItem() != nullptr);
    m_joinTarget->setEnabled(ready && !m_target->text().trimmed().isEmpty());
}

void IrcJoinDialog::loadChannels()
{
    if (m_busy) return;
    setBusy(true);
    setStatus(tr("Loading channels …"), false);
    QPointer<IrcJoinDialog> self(this);
    m_cli.call(QStringLiteral("listChannels"), {}, [self](const QJsonValue &res, const QString &err) {
        if (!self) return;
        self->setBusy(false);
        if (!err.isEmpty()) {
            self->setStatus(tr("Could not read the channel list: %1").arg(err), true);
            return;
        }
        self->showChannels(res.toObject());
    });
}

void IrcJoinDialog::showChannels(const QJsonObject &result)
{
    m_channels->clear();
    const QJsonArray channels = result.value(QStringLiteral("channels")).toArray();
    for (const QJsonValue &value : channels) {
        const QJsonObject channel = value.toObject();
        const QString name = channel.value(QStringLiteral("name")).toString().trimmed();
        if (name.isEmpty()) continue;
        const qint64 users = channel.value(QStringLiteral("users")).toInteger();
        const QString topic = channel.value(QStringLiteral("topic")).toString().trimmed();
        auto *item = new QTreeWidgetItem(m_channels, {name,
                                                      users > 0 ? QString::number(users) : QStringLiteral("?"),
                                                      topic});
        item->setData(0, kNameRole, name);
        if (!topic.isEmpty()) item->setToolTip(0, topic);
    }
    applyFilter(m_search->text());
    updateButtons();
    if (m_channels->topLevelItemCount() == 0)
        setStatus(tr("No channels found."), false);
    else
        setStatus(tr("%1 channels found.").arg(m_channels->topLevelItemCount()), false);
}

void IrcJoinDialog::applyFilter(const QString &text)
{
    const QString needle = text.trimmed();
    for (int i = 0; i < m_channels->topLevelItemCount(); ++i) {
        QTreeWidgetItem *item = m_channels->topLevelItem(i);
        const bool matches = needle.isEmpty() ||
            item->text(0).contains(needle, Qt::CaseInsensitive) ||
            item->text(2).contains(needle, Qt::CaseInsensitive);
        item->setHidden(!matches);
    }
    updateButtons();
}

void IrcJoinDialog::joinFromList()
{
    QTreeWidgetItem *item = m_channels->currentItem();
    if (!item || item->isHidden()) return;
    joinChannel(item->data(0, kNameRole).toString(), QString());
}

void IrcJoinDialog::joinTarget()
{
    const QStringList parts = m_target->text().trimmed().split(QRegularExpression(QStringLiteral("\\s+")),
                                                               Qt::SkipEmptyParts);
    if (parts.isEmpty()) return;
    joinChannel(parts.first(), parts.size() > 1 ? parts.at(1) : QString());
}

void IrcJoinDialog::joinChannel(const QString &target, const QString &key)
{
    const QString channel = target.trimmed();
    if (m_busy || channel.isEmpty()) return;
    setBusy(true);
    setStatus(tr("Joining …"), false);
    QJsonObject params;
    params[QStringLiteral("roomId")] = channel;
    if (!key.trimmed().isEmpty()) params[QStringLiteral("key")] = key.trimmed();
    QPointer<IrcJoinDialog> self(this);
    m_cli.call(QStringLiteral("joinRoom"), params, [self, channel](const QJsonValue &res, const QString &err) {
        if (!self) return;
        self->setBusy(false);
        if (!err.isEmpty()) {
            self->setStatus(tr("Could not join: %1").arg(err), true);
            return;
        }
        const QString joined = res.toObject().value(QStringLiteral("roomId")).toString();
        self->m_joinedChannel = joined.isEmpty() ? channel : joined;
        self->accept();
    });
}
