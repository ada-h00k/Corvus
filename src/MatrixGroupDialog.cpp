#include "MatrixGroupDialog.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>

MatrixGroupDialog::MatrixGroupDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("New Matrix group"));
    setObjectName(QStringLiteral("matrixGroupDialog"));

    m_name = new QLineEdit(this);
    m_name->setPlaceholderText(tr("Group name"));
    m_topic = new QLineEdit(this);
    m_topic->setPlaceholderText(tr("What is the group about? (optional)"));
    m_invite = new QLineEdit(this);
    m_invite->setPlaceholderText(tr("@name:server.org, @other:server.org"));
    m_invite->setToolTip(tr("Matrix user ids, separated by commas or spaces."));

    auto *form = new QFormLayout;
    form->addRow(tr("Name:"), m_name);
    form->addRow(tr("Topic:"), m_topic);
    form->addRow(tr("Invite:"), m_invite);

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

QString MatrixGroupDialog::groupName() const
{
    return m_name->text().trimmed();
}

QString MatrixGroupDialog::topic() const
{
    return m_topic->text().trimmed();
}

QStringList MatrixGroupDialog::invitees() const
{
    // A pasted list often has commas and newlines: split on every separator.
    QStringList ids;
    static const QRegularExpression separators(QStringLiteral("[\\s,;]+"));
    for (const QString &id : m_invite->text().split(separators, Qt::SkipEmptyParts)) {
        const QString trimmed = id.trimmed();
        if (!trimmed.isEmpty() && !ids.contains(trimmed)) ids << trimmed;
    }
    return ids;
}

// Matrix refuses a room without a name, so the button waits for one.
void MatrixGroupDialog::updateCreateButton()
{
    m_create->setEnabled(!groupName().isEmpty());
}
