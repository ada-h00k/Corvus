#include "XmppGroupDialog.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

XmppGroupDialog::XmppGroupDialog(QWidget *parent, bool telegram) : QDialog(parent)
{
    setWindowTitle(telegram ? tr("New Telegram group") : tr("New XMPP group"));
    setObjectName(telegram ? QStringLiteral("telegramGroupDialog") : QStringLiteral("xmppGroupDialog"));

    m_name = new QLineEdit(this);
    m_name->setObjectName(telegram ? QStringLiteral("telegramGroupName") : QStringLiteral("xmppGroupName"));
    m_name->setPlaceholderText(tr("Group name"));
    m_topic = new QLineEdit(this);
    m_topic->setObjectName(telegram ? QStringLiteral("telegramGroupTopic") : QStringLiteral("xmppGroupTopic"));
    m_topic->setPlaceholderText(tr("What is the group about? (optional)"));

    auto *form = new QFormLayout;
    form->addRow(tr("Name:"), m_name);
    form->addRow(tr("Topic:"), m_topic);
    if (telegram) {
        m_members = new QLineEdit(this);
        m_members->setObjectName(QStringLiteral("telegramGroupMembers"));
        m_members->setPlaceholderText(tr("Comma-separated @usernames or phone numbers (optional)"));
        form->addRow(tr("Members:"), m_members);
    }

    auto *box = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    m_create = box->addButton(tr("Create group"), QDialogButtonBox::AcceptRole);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_create, &QPushButton::clicked, this, &QDialog::accept);

    auto *lay = new QVBoxLayout(this);
    lay->addLayout(form);
    lay->addWidget(box);

    connect(m_name, &QLineEdit::textChanged, this, [this] { updateCreateButton(); });
    updateCreateButton();
    resize(460, sizeHint().height());
}

QString XmppGroupDialog::groupName() const
{
    return m_name->text().trimmed();
}

QString XmppGroupDialog::topic() const
{
    return m_topic->text().trimmed();
}

QString XmppGroupDialog::members() const
{
    return m_members ? m_members->text().trimmed() : QString();
}

void XmppGroupDialog::updateCreateButton()
{
    m_create->setEnabled(!groupName().isEmpty());
}
