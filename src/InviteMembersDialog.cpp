#include "InviteMembersDialog.h"

#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPushButton>
#include <QRegularExpression>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QVBoxLayout>

namespace {
// Clicking anywhere on a contact row toggles its checkbox, like the checkable
// rows in the group member picker. Clicks on the check indicator itself are
// left to the default delegate so they are not toggled twice.
class ContactList : public QListWidget
{
public:
    using QListWidget::QListWidget;

protected:
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        const QPoint pos = event->position().toPoint();
        const QModelIndex index = indexAt(pos);
        if (event->button() == Qt::LeftButton && index.isValid()) {
            QStyleOptionViewItem option;
            initViewItemOption(&option);
            option.rect = visualRect(index);
            option.features |= QStyleOptionViewItem::HasCheckIndicator;
            option.checkState = model()->data(index, Qt::CheckStateRole).value<Qt::CheckState>();
            const QRect indicator = style()->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &option, this);
            QListWidgetItem *item = itemFromIndex(index);
            if (item && item->flags().testFlag(Qt::ItemIsUserCheckable) && !indicator.contains(pos)) {
                item->setCheckState(item->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
                event->accept();
                return;
            }
        }
        QListWidget::mouseReleaseEvent(event);
    }
};
}

InviteMembersDialog::InviteMembersDialog(const QString &groupName, const QList<Contact> &contacts,
                                         QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Invite to %1").arg(groupName));
    setObjectName(QStringLiteral("inviteMembersDialog"));

    auto *peopleLabel = new QLabel(tr("Contacts:"), this);
    m_people = new ContactList(this);
    m_people->setObjectName(QStringLiteral("inviteContacts"));
    m_people->setSelectionMode(QAbstractItemView::NoSelection);
    m_people->setMinimumHeight(140);
    for (const Contact &contact : contacts) {
        auto *item = new QListWidgetItem(contact.name, m_people);
        item->setData(Qt::UserRole, contact.id);
        item->setToolTip(contact.id);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Unchecked);
    }
    if (contacts.isEmpty()) {
        auto *item = new QListWidgetItem(tr("No contacts yet: type a user name below."), m_people);
        item->setFlags(Qt::NoItemFlags);
    }

    auto *typedLabel = new QLabel(tr("User ids or user names:"), this);
    m_typed = new QLineEdit(this);
    m_typed->setObjectName(QStringLiteral("inviteTyped"));
    m_typed->setPlaceholderText(tr("@name:server.org, @other:server.org"));
    m_typed->setToolTip(tr("Separate several people with commas or spaces. A name without a server "
                           "is completed with your own server."));

    auto *box = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    m_invite = box->addButton(tr("Invite"), QDialogButtonBox::AcceptRole);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_invite, &QPushButton::clicked, this, &QDialog::accept);

    auto *lay = new QVBoxLayout(this);
    lay->addWidget(peopleLabel);
    lay->addWidget(m_people, 1);
    lay->addWidget(typedLabel);
    lay->addWidget(m_typed);
    lay->addWidget(box);

    connect(m_typed, &QLineEdit::textChanged, this, [this] { updateInviteButton(); });
    connect(m_people, &QListWidget::itemChanged, this, [this] { updateInviteButton(); });
    updateInviteButton();
    resize(460, 400);
}

QStringList InviteMembersDialog::typed() const
{
    QStringList ids;
    static const QRegularExpression separators(QStringLiteral("[\\s,;]+"));
    for (const QString &id : m_typed->text().split(separators, Qt::SkipEmptyParts)) {
        const QString trimmed = id.trimmed();
        if (!trimmed.isEmpty() && !ids.contains(trimmed)) ids << trimmed;
    }
    return ids;
}

QStringList InviteMembersDialog::invitees() const
{
    QStringList ids;
    for (int i = 0; i < m_people->count(); ++i) {
        QListWidgetItem *item = m_people->item(i);
        if (item->checkState() != Qt::Checked) continue;
        const QString id = item->data(Qt::UserRole).toString();
        if (!id.isEmpty() && !ids.contains(id)) ids << id;
    }
    for (const QString &typed : typed())
        if (!ids.contains(typed)) ids << typed;
    return ids;
}

void InviteMembersDialog::updateInviteButton()
{
    m_invite->setEnabled(!invitees().isEmpty());
}
