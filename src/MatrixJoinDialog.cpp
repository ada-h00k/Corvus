#include "MatrixJoinDialog.h"

#include "SignalCli.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStringList>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
constexpr int kIdRole = Qt::UserRole;
constexpr int kSpaceRole = Qt::UserRole + 1;
constexpr int kJoinedRole = Qt::UserRole + 2;
constexpr int kInvitedRole = Qt::UserRole + 3;
}

MatrixJoinDialog::MatrixJoinDialog(SignalCli &cli, QWidget *parent) : QDialog(parent), m_cli(cli)
{
    setWindowTitle(tr("Join Matrix group"));
    setObjectName(QStringLiteral("matrixJoinDialog"));
    setMinimumWidth(520);
    resize(620, 460);

    auto *root = new QVBoxLayout(this);
    m_tabs = new QTabWidget;
    root->addWidget(m_tabs, 1);

    // --- Public rooms: the directory of the homeserver
    auto *publicTab = new QWidget;
    auto *play = new QVBoxLayout(publicTab);
    auto *srow = new QHBoxLayout;
    m_search = new QLineEdit;
    m_search->setObjectName(QStringLiteral("matrixPublicSearch"));
    m_search->setPlaceholderText(tr("Search public rooms and spaces …"));
    m_search->setClearButtonEnabled(true);
    m_searchButton = new QPushButton(tr("Search"));
    m_searchButton->setObjectName(QStringLiteral("matrixPublicSearchGo"));
    srow->addWidget(m_search, 1);
    srow->addWidget(m_searchButton);
    play->addLayout(srow);
    m_public = new QTreeWidget;
    m_public->setObjectName(QStringLiteral("matrixPublicRooms"));
    m_public->setRootIsDecorated(false);
    m_public->setColumnCount(3);
    m_public->setHeaderLabels({tr("Room"), tr("Members"), tr("Note")});
    m_public->header()->setStretchLastSection(false);
    m_public->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_public->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_public->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    play->addWidget(m_public, 1);
    auto *pbuttons = new QHBoxLayout;
    m_moreButton = new QPushButton(tr("More …"));
    m_moreButton->setObjectName(QStringLiteral("matrixPublicMore"));
    m_moreButton->setEnabled(false);
    pbuttons->addWidget(m_moreButton);
    pbuttons->addStretch(1);
    m_joinPublic = new QPushButton(tr("Join selected"));
    m_joinPublic->setObjectName(QStringLiteral("matrixPublicJoin"));
    m_joinPublic->setEnabled(false);
    pbuttons->addWidget(m_joinPublic);
    play->addLayout(pbuttons);
    m_tabs->addTab(publicTab, tr("Public rooms"));

    // --- Spaces: the rooms a space holds
    auto *spaceTab = new QWidget;
    auto *slay = new QVBoxLayout(spaceTab);
    auto *sprow = new QHBoxLayout;
    sprow->addWidget(new QLabel(tr("Space:")));
    m_spaces = new QComboBox;
    m_spaces->setObjectName(QStringLiteral("matrixSpaceChoice"));
    m_spaces->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    sprow->addWidget(m_spaces, 1);
    slay->addLayout(sprow);
    m_spaceRooms = new QTreeWidget;
    m_spaceRooms->setObjectName(QStringLiteral("matrixSpaceRooms"));
    m_spaceRooms->setRootIsDecorated(false);
    m_spaceRooms->setColumnCount(3);
    m_spaceRooms->setHeaderLabels({tr("Room"), tr("Members"), tr("Note")});
    m_spaceRooms->header()->setStretchLastSection(false);
    m_spaceRooms->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_spaceRooms->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_spaceRooms->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    slay->addWidget(m_spaceRooms, 1);
    auto *sbuttons = new QHBoxLayout;
    sbuttons->addStretch(1);
    m_joinSpaceRoom = new QPushButton(tr("Join selected"));
    m_joinSpaceRoom->setObjectName(QStringLiteral("matrixSpaceJoin"));
    m_joinSpaceRoom->setEnabled(false);
    sbuttons->addWidget(m_joinSpaceRoom);
    slay->addLayout(sbuttons);
    m_tabs->addTab(spaceTab, tr("Spaces"));

    // --- By id or link: the way to an invite or a room nobody lists
    auto *directRow = new QHBoxLayout;
    m_target = new QLineEdit;
    m_target->setObjectName(QStringLiteral("matrixJoinTarget"));
    m_target->setPlaceholderText(
        tr("Room id, alias or invite link (e.g. !room:server.org or https://matrix.to/#/…):"));
    m_joinTarget = new QPushButton(tr("Join"));
    m_joinTarget->setObjectName(QStringLiteral("matrixJoinTargetGo"));
    m_joinTarget->setEnabled(false);
    directRow->addWidget(m_target, 1);
    directRow->addWidget(m_joinTarget);
    root->addLayout(directRow);

    m_status = new QLabel;
    m_status->setTextFormat(Qt::PlainText); // error texts can carry remote data
    m_status->setWordWrap(true);
    root->addWidget(m_status);

    auto *bottom = new QHBoxLayout;
    bottom->addStretch(1);
    auto *close = new QPushButton(tr("Close"));
    bottom->addWidget(close);
    root->addLayout(bottom);

    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_searchButton, &QPushButton::clicked, this, &MatrixJoinDialog::searchPublicRooms);
    connect(m_search, &QLineEdit::returnPressed, this, &MatrixJoinDialog::searchPublicRooms);
    connect(m_moreButton, &QPushButton::clicked, this, [this] {
        if (m_busy || m_nextBatch.isEmpty()) return;
        setBusy(true);
        setStatus(tr("Searching …"), false);
        QPointer<MatrixJoinDialog> self(this);
        m_cli.call(QStringLiteral("listPublicRooms"),
                   {{QStringLiteral("query"), m_search->text().trimmed()},
                    {QStringLiteral("since"), m_nextBatch}},
                   [self](const QJsonValue &res, const QString &err) {
                       if (!self) return;
                       self->setBusy(false);
                       if (!err.isEmpty()) {
                           self->setStatus(tr("Could not read the public rooms: %1").arg(err), true);
                           return;
                       }
                       self->showPublicRooms(res.toObject(), true);
                   });
    });
    connect(m_joinPublic, &QPushButton::clicked, this, [this] { joinFrom(m_public); });
    connect(m_public, &QTreeWidget::itemDoubleClicked, this, [this] { joinFrom(m_public); });
    connect(m_public, &QTreeWidget::currentItemChanged, this, [this] { updateButtons(); });
    connect(m_joinSpaceRoom, &QPushButton::clicked, this, [this] { joinFrom(m_spaceRooms); });
    connect(m_spaceRooms, &QTreeWidget::itemDoubleClicked, this, [this] { joinFrom(m_spaceRooms); });
    connect(m_spaceRooms, &QTreeWidget::currentItemChanged, this, [this] { updateButtons(); });
    connect(m_spaces, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        spaceChosen();
    });
    connect(m_target, &QLineEdit::textChanged, this, [this] { updateButtons(); });
    connect(m_target, &QLineEdit::returnPressed, this, &MatrixJoinDialog::joinTarget);
    connect(m_joinTarget, &QPushButton::clicked, this, &MatrixJoinDialog::joinTarget);

    // The directory opens with what the homeserver lists; the spaces are known
    // from the account, so they load right away as well.
    searchPublicRooms();
    loadSpaces();
}

void MatrixJoinDialog::setStatus(const QString &text, bool error)
{
    m_status->setText(text);
    m_status->setStyleSheet(error ? QStringLiteral("color: #c0392b;") : QString());
}

void MatrixJoinDialog::setBusy(bool busy)
{
    m_busy = busy;
    m_tabs->setEnabled(!busy);
    m_target->setEnabled(!busy);
    updateButtons();
}

void MatrixJoinDialog::updateButtons()
{
    const bool ready = !m_busy;
    m_searchButton->setEnabled(ready);
    m_moreButton->setEnabled(ready && !m_nextBatch.isEmpty());
    m_joinPublic->setEnabled(ready && m_public->currentItem() != nullptr);
    m_joinSpaceRoom->setEnabled(ready && m_spaceRooms->currentItem() != nullptr);
    m_joinTarget->setEnabled(ready && !m_target->text().trimmed().isEmpty());
}

// ------------------------------------------------------------ public rooms

void MatrixJoinDialog::searchPublicRooms()
{
    if (m_busy) return;
    m_nextBatch.clear();
    setBusy(true);
    setStatus(tr("Searching …"), false);
    QPointer<MatrixJoinDialog> self(this);
    m_cli.call(QStringLiteral("listPublicRooms"),
               {{QStringLiteral("query"), m_search->text().trimmed()}},
               [self](const QJsonValue &res, const QString &err) {
                   if (!self) return;
                   self->setBusy(false);
                   if (!err.isEmpty()) {
                       self->setStatus(tr("Could not read the public rooms: %1").arg(err), true);
                       return;
                   }
                   self->showPublicRooms(res.toObject(), false);
               });
}

void MatrixJoinDialog::showPublicRooms(const QJsonObject &result, bool append)
{
    if (!append) m_public->clear();
    const QJsonArray rooms = result.value(QStringLiteral("rooms")).toArray();
    for (const QJsonValue &value : rooms) addRoom(m_public, value.toObject());
    m_nextBatch = result.value(QStringLiteral("nextBatch")).toString();
    updateButtons();
    if (m_public->topLevelItemCount() == 0)
        setStatus(tr("No public rooms found."), false);
    else if (m_status->text() == tr("Searching …"))
        setStatus(QString(), false);
}

// --------------------------------------------------------------- one entry

QTreeWidgetItem *MatrixJoinDialog::addRoom(QTreeWidget *list, const QJsonObject &room)
{
    const QString roomId = room.value(QStringLiteral("roomId")).toString();
    const QString alias = room.value(QStringLiteral("alias")).toString();
    const QString name = room.value(QStringLiteral("name")).toString().trimmed();
    const bool isSpace = room.value(QStringLiteral("isSpace")).toBool();
    const bool joined = room.value(QStringLiteral("joined")).toBool();
    const bool invited = room.value(QStringLiteral("invited")).toBool();
    const qint64 members = room.value(QStringLiteral("members")).toInteger();

    QString label = name;
    if (label.isEmpty()) label = alias;
    if (label.isEmpty()) label = roomId;

    QStringList notes;
    if (isSpace) notes << tr("Space");
    if (joined) notes << tr("joined");
    else if (invited) notes << tr("invited");

    auto *item = new QTreeWidgetItem(list, {label,
                                            members > 0 ? QString::number(members) : QString(),
                                            notes.join(QStringLiteral(" · "))});
    item->setData(0, kIdRole, roomId);
    item->setData(0, kSpaceRole, isSpace);
    item->setData(0, kJoinedRole, joined);
    item->setData(0, kInvitedRole, invited);

    QStringList tip;
    const QString topic = room.value(QStringLiteral("topic")).toString().trimmed();
    if (!topic.isEmpty()) tip << topic;
    if (!alias.isEmpty()) tip << alias;
    tip << roomId;
    item->setToolTip(0, tip.join(QLatin1Char('\n')));
    return item;
}

// ---------------------------------------------------------------- joining

void MatrixJoinDialog::joinFrom(QTreeWidget *list)
{
    QTreeWidgetItem *item = list->currentItem();
    if (!item) return;
    enterRoom(item->data(0, kIdRole).toString(), item->data(0, kSpaceRole).toBool(),
              item->data(0, kJoinedRole).toBool());
}

void MatrixJoinDialog::joinTarget()
{
    const QString target = m_target->text().trimmed();
    if (target.isEmpty()) return;
    joinRoom(target);
}

void MatrixJoinDialog::enterRoom(const QString &roomId, bool isSpace, bool joined)
{
    if (roomId.isEmpty()) return;
    if (joined) {
        // Already in it: a space is shown, a chat is opened straight away.
        if (isSpace) {
            m_tabs->setCurrentIndex(1);
            loadSpaces(roomId);
        } else {
            m_joinedRoomId = roomId;
            accept();
        }
        return;
    }
    joinRoom(roomId);
}

void MatrixJoinDialog::joinRoom(const QString &target)
{
    if (m_busy || target.isEmpty()) return;
    setBusy(true);
    setStatus(tr("Joining …"), false);
    QPointer<MatrixJoinDialog> self(this);
    m_cli.call(QStringLiteral("joinRoom"), {{QStringLiteral("roomId"), target}},
               [self](const QJsonValue &res, const QString &err) {
                   if (!self) return;
                   self->setBusy(false);
                   if (!err.isEmpty()) {
                       self->setStatus(tr("Could not join: %1").arg(err), true);
                       return;
                   }
                   const QJsonObject o = res.toObject();
                   self->afterJoin(o.value(QStringLiteral("roomId")).toString(),
                                   o.value(QStringLiteral("isSpace")).toBool());
               });
}

void MatrixJoinDialog::afterJoin(const QString &roomId, bool isSpace)
{
    if (!isSpace) {
        m_joinedRoomId = roomId;
        accept();
        return;
    }
    // A space is no chat: stay here and show the rooms it holds.
    m_tabs->setCurrentIndex(1);
    loadSpaces(roomId);
}

// ------------------------------------------------------------------ spaces

void MatrixJoinDialog::loadSpaces(const QString &selectRoomId)
{
    QPointer<MatrixJoinDialog> self(this);
    m_cli.call(QStringLiteral("listSpaces"), {},
               [self, selectRoomId](const QJsonValue &res, const QString &err) {
                   if (!self) return;
                   if (!err.isEmpty()) {
                       self->setStatus(tr("Could not read the spaces: %1").arg(err), true);
                       return;
                   }
                   self->showSpaces(res.toArray(), selectRoomId);
               });
}

void MatrixJoinDialog::showSpaces(const QJsonArray &spaces, const QString &selectRoomId)
{
    {
        const QSignalBlocker guard(m_spaces);
        m_spaces->clear();
        for (const QJsonValue &value : spaces) {
            const QJsonObject space = value.toObject();
            const QString roomId = space.value(QStringLiteral("roomId")).toString();
            QString name = space.value(QStringLiteral("name")).toString().trimmed();
            if (name.isEmpty()) name = roomId;
            m_spaces->addItem(name, roomId);
        }
        int index = 0;
        if (!selectRoomId.isEmpty()) {
            const int found = m_spaces->findData(selectRoomId);
            if (found >= 0) index = found;
        }
        if (m_spaces->count() > 0) m_spaces->setCurrentIndex(index);
    }
    if (m_spaces->count() == 0) {
        m_currentSpace.clear();
        m_spaceRooms->clear();
        updateButtons();
        setStatus(tr("This account is not in a space yet."), false);
        return;
    }
    spaceChosen();
}

void MatrixJoinDialog::spaceChosen()
{
    const QString spaceId = m_spaces->currentData().toString();
    m_spaceRooms->clear();
    updateButtons();
    if (spaceId.isEmpty()) {
        m_currentSpace.clear();
        return;
    }
    m_currentSpace = spaceId;
    setStatus(tr("Loading the rooms of the space …"), false);
    QPointer<MatrixJoinDialog> self(this);
    m_cli.call(QStringLiteral("spaceChildren"), {{QStringLiteral("roomId"), spaceId}},
               [self, spaceId](const QJsonValue &res, const QString &err) {
                   if (!self || self->m_currentSpace != spaceId) return;
                   if (!err.isEmpty()) {
                       self->setStatus(tr("Could not read the rooms of the space: %1").arg(err), true);
                       return;
                   }
                   self->showSpaceChildren(res.toObject());
               });
}

void MatrixJoinDialog::showSpaceChildren(const QJsonObject &result)
{
    m_spaceRooms->clear();
    // The backend names the space; the list entry may only have had the room id.
    const QString spaceId = result.value(QStringLiteral("roomId")).toString();
    const QString spaceName = result.value(QStringLiteral("name")).toString().trimmed();
    if (!spaceId.isEmpty() && !spaceName.isEmpty()) {
        const int index = m_spaces->findData(spaceId);
        if (index >= 0) m_spaces->setItemText(index, spaceName);
    }
    const QJsonArray children = result.value(QStringLiteral("children")).toArray();
    for (const QJsonValue &value : children) addRoom(m_spaceRooms, value.toObject());
    updateButtons();
    if (m_spaceRooms->topLevelItemCount() == 0)
        setStatus(tr("This space has no rooms yet."), false);
    else
        setStatus(tr("Pick a room to join."), false);
}
