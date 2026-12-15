#include "MatrixGroupSettingsDialog.h"

#include "InviteMembersDialog.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

namespace {
constexpr int kIdRole = Qt::UserRole;
}

MatrixGroupSettingsDialog::MatrixGroupSettingsDialog(SignalCli &cli, const QString &key, bool isGroup,
                                                     const QList<Contact> &contacts, QWidget *parent)
    : QDialog(parent), m_cli(cli), m_key(key), m_isGroup(isGroup), m_contacts(contacts)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Group settings"));
    setObjectName(QStringLiteral("matrixGroupSettings"));
    setMinimumWidth(480);

    auto *root = new QVBoxLayout(this);
    m_tabs = new QTabWidget;
    root->addWidget(m_tabs, 1);

    // --- Details: the name and the topic of the room
    auto *details = new QWidget;
    auto *form = new QFormLayout(details);
    m_roomLabel = new QLabel;
    m_roomLabel->setObjectName(QStringLiteral("matrixRoomId"));
    m_roomLabel->setTextFormat(Qt::PlainText); // room ids come from the server
    m_roomLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_roomLabel->setWordWrap(true);
    m_roomLabel->setEnabled(false); // muted colour: it is there to copy, not to edit
    form->addRow(tr("Room:"), m_roomLabel);
    m_nameEdit = new QLineEdit;
    m_nameEdit->setObjectName(QStringLiteral("matrixGroupName"));
    m_nameEdit->setPlaceholderText(tr("Group name"));
    form->addRow(tr("Name:"), m_nameEdit);
    m_topicEdit = new QPlainTextEdit;
    m_topicEdit->setObjectName(QStringLiteral("matrixGroupTopic"));
    m_topicEdit->setPlaceholderText(tr("What is the group about? (optional)"));
    m_topicEdit->setMaximumHeight(90);
    form->addRow(tr("Topic:"), m_topicEdit);
    m_tabs->addTab(details, tr("Details"));

    // --- Members: who is in the room, and the way to invite more people
    auto *members = new QWidget;
    auto *mlay = new QVBoxLayout(members);
    m_members = new QListWidget;
    m_members->setObjectName(QStringLiteral("matrixGroupMembers"));
    mlay->addWidget(m_members, 1);
    m_inviteButton = new QPushButton(tr("Invite …"));
    m_inviteButton->setObjectName(QStringLiteral("matrixGroupInvite"));
    auto *row = new QHBoxLayout;
    row->addWidget(m_inviteButton);
    row->addStretch(1);
    mlay->addLayout(row);
    m_tabs->addTab(members, tr("Members"));

    m_status = new QLabel;
    m_status->setTextFormat(Qt::PlainText); // error texts can carry remote data
    m_status->setWordWrap(true);
    root->addWidget(m_status);

    auto *bottom = new QHBoxLayout;
    m_leaveButton = new QPushButton(m_isGroup ? tr("Leave group …") : tr("Leave chat …"));
    m_leaveButton->setObjectName(QStringLiteral("matrixGroupLeave"));
    bottom->addWidget(m_leaveButton);
    bottom->addStretch(1);
    m_saveButton = new QPushButton(tr("Save changes"));
    m_saveButton->setObjectName(QStringLiteral("matrixGroupSave"));
    m_saveButton->setEnabled(false);
    auto *close = new QPushButton(tr("Close"));
    bottom->addWidget(m_saveButton);
    bottom->addWidget(close);
    root->addLayout(bottom);

    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_saveButton, &QPushButton::clicked, this, &MatrixGroupSettingsDialog::save);
    connect(m_leaveButton, &QPushButton::clicked, this, &MatrixGroupSettingsDialog::leave);
    connect(m_inviteButton, &QPushButton::clicked, this, &MatrixGroupSettingsDialog::invite);
    auto edited = [this] {
        if (!m_showing) updateSaveState();
    };
    connect(m_nameEdit, &QLineEdit::textChanged, this, edited);
    connect(m_topicEdit, &QPlainTextEdit::textChanged, this, edited);
    // Inviting people into a direct chat would turn it into a group; that is
    // started from the Chat menu, not from here.
    m_inviteButton->setVisible(m_isGroup);

    setBusy(true);
    setStatus(tr("Loading …"), false);
    reload();
}

QJsonObject MatrixGroupSettingsDialog::roomParams() const
{
    QJsonObject params;
    if (m_key.startsWith(QLatin1String("g:!")))
        params[QStringLiteral("roomId")] = m_key.mid(2);
    else
        params[QStringLiteral("userId")] = m_key; // a direct chat: the backend finds its room
    return params;
}

QString MatrixGroupSettingsDialog::labelFor(const QJsonObject &person) const
{
    const QString name = person.value(QStringLiteral("name")).toString().trimmed();
    const QString id = person.value(QStringLiteral("userId")).toString();
    if (name.isEmpty() || name == id) return id;
    return QStringLiteral("%1  (%2)").arg(name, id);
}

void MatrixGroupSettingsDialog::setStatus(const QString &text, bool error)
{
    m_status->setText(text);
    m_status->setStyleSheet(error ? QStringLiteral("color: #c0392b;") : QString());
}

void MatrixGroupSettingsDialog::setBusy(bool busy)
{
    m_busy = busy;
    if (m_tabs) m_tabs->setEnabled(!busy);
    if (m_leaveButton) m_leaveButton->setEnabled(!busy && m_loaded);
    if (busy) {
        if (m_saveButton) m_saveButton->setEnabled(false);
    } else {
        updateSaveState();
    }
}

void MatrixGroupSettingsDialog::reload()
{
    QPointer<MatrixGroupSettingsDialog> self(this);
    m_cli.call(QStringLiteral("roomInfo"), roomParams(),
               [self](const QJsonValue &res, const QString &err) {
                   if (!self) return;
                   if (!err.isEmpty()) {
                       self->setBusy(false);
                       self->setStatus(tr("Could not load the group: %1").arg(err), true);
                       return;
                   }
                   self->showInfo(res.toObject());
                   self->setBusy(false);
               });
}

void MatrixGroupSettingsDialog::showInfo(const QJsonObject &info)
{
    m_loaded = true;
    m_canEdit = info.value(QStringLiteral("canEdit")).toBool();
    m_canInvite = info.value(QStringLiteral("canInvite")).toBool();
    m_name = info.value(QStringLiteral("name")).toString();
    m_topic = info.value(QStringLiteral("topic")).toString();

    const QString roomId = info.value(QStringLiteral("id")).toString();
    m_showing = true;
    setWindowTitle(m_name.isEmpty() ? tr("Group settings") : tr("Group settings – %1").arg(m_name));
    m_roomLabel->setText(roomId.isEmpty() ? m_key : roomId);
    m_nameEdit->setText(m_name);
    m_topicEdit->setPlainText(m_topic);
    m_members->clear();
    m_memberIds.clear();
    // The joined members first, then the people who were invited and have not
    // accepted yet; the backend knows the names, so no lookup is needed here.
    for (const QJsonValue &value : info.value(QStringLiteral("members")).toArray()) {
        const QJsonObject person = value.toObject();
        const QString id = person.value(QStringLiteral("userId")).toString();
        if (!id.isEmpty()) m_memberIds << id;
        QString text = labelFor(person);
        if (person.value(QStringLiteral("admin")).toBool()) text += tr("  — admin");
        auto *item = new QListWidgetItem(text, m_members);
        item->setData(kIdRole, id);
    }
    for (const QJsonValue &value : info.value(QStringLiteral("invited")).toArray()) {
        const QJsonObject person = value.toObject();
        const QString id = person.value(QStringLiteral("userId")).toString();
        if (!id.isEmpty()) m_memberIds << id;
        auto *item = new QListWidgetItem(labelFor(person) + tr("  — invited"), m_members);
        item->setData(kIdRole, id);
    }
    m_showing = false;

    m_nameEdit->setEnabled(m_canEdit);
    m_topicEdit->setEnabled(m_canEdit);
    m_inviteButton->setEnabled(m_canInvite);
    if (!m_canEdit)
        setStatus(tr("This group lets only admins change its name and topic."), false);
    else if (m_status->text() == tr("Loading …"))
        setStatus(QString(), false);
    updateSaveState();
}

void MatrixGroupSettingsDialog::updateSaveState()
{
    if (!m_saveButton) return;
    const bool changed = m_canEdit && !m_busy && m_loaded
                         && (m_nameEdit->text().trimmed() != m_name
                             || m_topicEdit->toPlainText().trimmed() != m_topic);
    // A group always has a name; an empty field would be refused by the backend anyway.
    m_saveButton->setEnabled(changed && !m_nameEdit->text().trimmed().isEmpty());
}

void MatrixGroupSettingsDialog::save()
{
    if (m_busy || !m_loaded || !m_canEdit) return;
    const QString name = m_nameEdit->text().trimmed();
    if (name.isEmpty()) return;
    QJsonObject params = roomParams();
    params[QStringLiteral("name")] = name;
    params[QStringLiteral("topic")] = m_topicEdit->toPlainText().trimmed();
    setBusy(true);
    setStatus(tr("Saving …"), false);
    QPointer<MatrixGroupSettingsDialog> self(this);
    m_cli.call(QStringLiteral("updateRoom"), params, [self](const QJsonValue &, const QString &err) {
        if (!self) return;
        if (!err.isEmpty()) {
            self->setBusy(false);
            self->setStatus(tr("Could not save the changes: %1").arg(err), true);
            return;
        }
        self->setStatus(tr("Saved."), false);
        emit self->roomChanged(self->m_key);
        self->setBusy(true); // the reload picks the new state up
        self->reload();
    });
}

void MatrixGroupSettingsDialog::invite()
{
    if (m_busy || !m_loaded) return;
    QList<InviteMembersDialog::Contact> contacts;
    for (const Contact &contact : m_contacts) {
        if (m_memberIds.contains(contact.id)) continue;
        contacts.append({contact.id, contact.name});
    }
    InviteMembersDialog dialog(m_name.isEmpty() ? m_key : m_name, contacts, this);
    if (dialog.exec() != QDialog::Accepted) return;
    const QStringList ids = dialog.invitees();
    if (ids.isEmpty()) return;

    setBusy(true);
    setStatus(tr("Inviting …"), false);
    QPointer<MatrixGroupSettingsDialog> self(this);
    QJsonObject params = roomParams();
    params[QStringLiteral("userIds")] = QJsonArray::fromStringList(ids);
    m_cli.call(QStringLiteral("invite"), params,
               [self](const QJsonValue &res, const QString &err) {
                   if (!self) return;
                   if (!err.isEmpty()) {
                       self->setBusy(false);
                       self->setStatus(tr("Could not invite: %1").arg(err), true);
                       return;
                   }
                   QStringList invited;
                   for (const QJsonValue &who : res.toObject().value(QStringLiteral("invited")).toArray())
                       invited << who.toString();
                   self->setStatus(tr("Invited: %1").arg(invited.join(QStringLiteral(", "))), false);
                   emit self->roomChanged(self->m_key);
                   self->reload();
               });
}

void MatrixGroupSettingsDialog::leave()
{
    if (m_busy || !m_loaded) return;
    const QString title = m_name.isEmpty() ? m_key : m_name;
    if (QMessageBox::question(this, m_isGroup ? tr("Leave group") : tr("Leave chat"),
                              tr("Leave “%1”? You will stop receiving its messages.").arg(title.toHtmlEscaped()))
        != QMessageBox::Yes)
        return;

    setBusy(true);
    setStatus(tr("Leaving …"), false);
    QPointer<MatrixGroupSettingsDialog> self(this);
    m_cli.call(QStringLiteral("leaveRoom"), roomParams(),
               [self](const QJsonValue &, const QString &err) {
                   if (!self) return;
                   if (!err.isEmpty()) {
                       self->setBusy(false);
                       self->setStatus(tr("Could not leave the group: %1").arg(err), true);
                       return;
                   }
                   emit self->roomLeft(self->m_key);
                   self->accept();
               });
}
