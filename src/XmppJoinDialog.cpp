#include "XmppJoinDialog.h"

#include "SignalCli.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
constexpr int kRoomRole = Qt::UserRole;
constexpr int kNameRole = Qt::UserRole + 1;
}

XmppJoinDialog::XmppJoinDialog(SignalCli &cli, QWidget *parent) : QDialog(parent), m_cli(cli)
{
    setWindowTitle(tr("Join XMPP group"));
    setObjectName(QStringLiteral("xmppJoinDialog"));
    setMinimumWidth(520);
    resize(640, 480);

    auto *root = new QVBoxLayout(this);

    auto *searchRow = new QHBoxLayout;
    m_search = new QLineEdit;
    m_search->setObjectName(QStringLiteral("xmppRoomSearch"));
    m_search->setPlaceholderText(tr("Filter groups …"));
    m_search->setClearButtonEnabled(true);
    m_refresh = new QPushButton(tr("Refresh"));
    m_refresh->setObjectName(QStringLiteral("xmppRoomRefresh"));
    searchRow->addWidget(m_search, 1);
    searchRow->addWidget(m_refresh);
    root->addLayout(searchRow);

    m_rooms = new QTreeWidget;
    m_rooms->setObjectName(QStringLiteral("xmppRoomList"));
    m_rooms->setRootIsDecorated(false);
    m_rooms->setColumnCount(3);
    m_rooms->setHeaderLabels({tr("Group"), tr("Address"), tr("Status")});
    m_rooms->header()->setStretchLastSection(false);
    m_rooms->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_rooms->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_rooms->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    root->addWidget(m_rooms, 1);

    auto *listButtons = new QHBoxLayout;
    listButtons->addStretch(1);
    m_joinSelected = new QPushButton(tr("Join selected"));
    m_joinSelected->setObjectName(QStringLiteral("xmppRoomJoin"));
    listButtons->addWidget(m_joinSelected);
    root->addLayout(listButtons);

    auto *directRow = new QHBoxLayout;
    directRow->addWidget(new QLabel(tr("Or join:")));
    m_target = new QLineEdit;
    m_target->setObjectName(QStringLiteral("xmppRoomTarget"));
    m_target->setPlaceholderText(tr("room@conference.example.org"));
    directRow->addWidget(m_target, 1);
    m_joinTarget = new QPushButton(tr("Join"));
    m_joinTarget->setObjectName(QStringLiteral("xmppRoomJoinTarget"));
    directRow->addWidget(m_joinTarget);
    root->addLayout(directRow);

    m_status = new QLabel;
    m_status->setObjectName(QStringLiteral("xmppRoomStatus"));
    m_status->setTextFormat(Qt::PlainText); // error texts can carry remote data
    m_status->setWordWrap(true);
    root->addWidget(m_status);

    auto *bottom = new QHBoxLayout;
    bottom->addStretch(1);
    auto *close = new QPushButton(tr("Close"));
    bottom->addWidget(close);
    root->addLayout(bottom);

    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_refresh, &QPushButton::clicked, this, &XmppJoinDialog::loadRooms);
    connect(m_search, &QLineEdit::textChanged, this, &XmppJoinDialog::applyFilter);
    connect(m_joinSelected, &QPushButton::clicked, this, &XmppJoinDialog::joinFromList);
    connect(m_rooms, &QTreeWidget::itemDoubleClicked, this, [this] { joinFromList(); });
    connect(m_rooms, &QTreeWidget::currentItemChanged, this, [this] { updateButtons(); });
    connect(m_target, &QLineEdit::textChanged, this, [this] { updateButtons(); });
    connect(m_target, &QLineEdit::returnPressed, this, &XmppJoinDialog::joinTarget);
    connect(m_joinTarget, &QPushButton::clicked, this, &XmppJoinDialog::joinTarget);

    loadRooms();
}

void XmppJoinDialog::setStatus(const QString &text, bool error)
{
    m_status->setText(text);
    m_status->setStyleSheet(error ? QStringLiteral("color: #c0392b;") : QString());
}

void XmppJoinDialog::setBusy(bool busy)
{
    m_busy = busy;
    m_search->setEnabled(!busy);
    m_refresh->setEnabled(!busy);
    m_rooms->setEnabled(!busy);
    m_target->setEnabled(!busy);
    updateButtons();
}

void XmppJoinDialog::updateButtons()
{
    const bool ready = !m_busy;
    m_joinSelected->setEnabled(ready && m_rooms->currentItem() != nullptr);
    m_joinTarget->setEnabled(ready && !m_target->text().trimmed().isEmpty());
}

void XmppJoinDialog::loadRooms()
{
    if (m_busy) return;
    setBusy(true);
    setStatus(tr("Loading groups …"), false);
    QPointer<XmppJoinDialog> self(this);
    m_cli.call(QStringLiteral("listPublicRooms"), {}, [self](const QJsonValue &res, const QString &err) {
        if (!self) return;
        self->setBusy(false);
        if (!err.isEmpty()) {
            self->setStatus(tr("Could not read the group list: %1").arg(err), true);
            return;
        }
        self->showRooms(res.toObject());
    });
}

void XmppJoinDialog::showRooms(const QJsonObject &result)
{
    m_rooms->clear();
    const QJsonArray rooms = result.value(QStringLiteral("rooms")).toArray();
    for (const QJsonValue &value : rooms) {
        const QJsonObject room = value.toObject();
        const QString roomId = room.value(QStringLiteral("roomId")).toString().trimmed();
        if (roomId.isEmpty()) continue;
        QString name = room.value(QStringLiteral("name")).toString().trimmed();
        if (name.isEmpty()) name = roomId;
        const bool joined = room.value(QStringLiteral("joined")).toBool();
        auto *item = new QTreeWidgetItem(m_rooms, {name, roomId, joined ? tr("joined") : QString()});
        item->setData(0, kRoomRole, roomId);
        item->setData(0, kNameRole, name);
        item->setToolTip(0, roomId);
    }
    applyFilter(m_search->text());
    updateButtons();
    if (m_rooms->topLevelItemCount() == 0)
        setStatus(tr("No groups found."), false);
    else
        setStatus(tr("%1 groups found.").arg(m_rooms->topLevelItemCount()), false);
}

void XmppJoinDialog::applyFilter(const QString &text)
{
    const QString needle = text.trimmed();
    for (int i = 0; i < m_rooms->topLevelItemCount(); ++i) {
        QTreeWidgetItem *item = m_rooms->topLevelItem(i);
        const QString roomId = item->data(0, kRoomRole).toString();
        const QString name = item->data(0, kNameRole).toString();
        item->setHidden(!needle.isEmpty() && !name.contains(needle, Qt::CaseInsensitive) &&
                        !roomId.contains(needle, Qt::CaseInsensitive));
    }
    updateButtons();
}

void XmppJoinDialog::joinFromList()
{
    QTreeWidgetItem *item = m_rooms->currentItem();
    if (!item) return;
    const QString roomId = item->data(0, kRoomRole).toString();
    const QString name = item->data(0, kNameRole).toString();
    if (!roomId.isEmpty()) joinRoom(roomId, name);
}

void XmppJoinDialog::joinTarget()
{
    const QString roomId = m_target->text().trimmed().toLower();
    if (!roomId.isEmpty()) joinRoom(roomId, QString());
}

void XmppJoinDialog::joinRoom(const QString &roomId, const QString &name)
{
    if (m_busy) return;
    setBusy(true);
    setStatus(tr("Joining …"), false);
    QJsonObject params;
    params[QStringLiteral("roomId")] = roomId;
    if (!name.isEmpty()) params[QStringLiteral("name")] = name;
    QPointer<XmppJoinDialog> self(this);
    m_cli.call(QStringLiteral("joinRoom"), params, [self, roomId](const QJsonValue &res, const QString &err) {
        if (!self) return;
        self->setBusy(false);
        if (!err.isEmpty()) {
            self->setStatus(tr("Could not join: %1").arg(err), true);
            return;
        }
        const QString joined = res.toObject().value(QStringLiteral("roomId")).toString();
        self->m_joinedRoomId = joined.isEmpty() ? roomId : joined;
        self->accept();
    });
}
