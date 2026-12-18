#include "XmppGroupDialog.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

XmppGroupDialog::XmppGroupDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("New XMPP group"));
    setObjectName(QStringLiteral("xmppGroupDialog"));

    m_name = new QLineEdit(this);
    m_name->setObjectName(QStringLiteral("xmppGroupName"));
    m_name->setPlaceholderText(tr("Group name"));
    m_topic = new QLineEdit(this);
    m_topic->setObjectName(QStringLiteral("xmppGroupTopic"));
    m_topic->setPlaceholderText(tr("What is the group about? (optional)"));

    auto *form = new QFormLayout;
    form->addRow(tr("Name:"), m_name);
    form->addRow(tr("Topic:"), m_topic);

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

void XmppGroupDialog::updateCreateButton()
{
    m_create->setEnabled(!groupName().isEmpty());
}
