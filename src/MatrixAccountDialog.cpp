#include "MatrixAccountDialog.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

MatrixAccountDialog::MatrixAccountDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Add Matrix account"));
    setObjectName(QStringLiteral("matrixAccountDialog"));

    auto *lay = new QVBoxLayout(this);
    auto *intro = new QLabel(tr("Corvus signs in to your Matrix account and keeps the session on this "
                                "computer."));
    intro->setWordWrap(true);
    lay->addWidget(intro);

    auto *form = new QFormLayout;
    m_homeserver = new QLineEdit(QStringLiteral("https://matrix.org"));
    m_homeserver->setObjectName(QStringLiteral("matrixHomeserver"));
    m_homeserver->setPlaceholderText(QStringLiteral("https://matrix.example.org"));
    form->addRow(tr("Homeserver:"), m_homeserver);

    m_user = new QLineEdit;
    m_user->setObjectName(QStringLiteral("matrixUser"));
    m_user->setPlaceholderText(QStringLiteral("@you:example.org"));
    form->addRow(tr("User id:"), m_user);

    m_password = new QLineEdit;
    m_password->setObjectName(QStringLiteral("matrixPassword"));
    m_password->setEchoMode(QLineEdit::Password);
    form->addRow(tr("Password:"), m_password);
    lay->addLayout(form);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Sign in"));
    lay->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // A sign-in without a user id and a password cannot work, so the button
    // stays off until both are there.
    connect(m_user, &QLineEdit::textChanged, this, &MatrixAccountDialog::refreshOk);
    connect(m_password, &QLineEdit::textChanged, this, &MatrixAccountDialog::refreshOk);
    refreshOk();
}

void MatrixAccountDialog::refreshOk()
{
    auto *ok = findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
    if (ok)
        ok->setEnabled(!userId().isEmpty() && !password().isEmpty());
}

QString MatrixAccountDialog::homeserver() const
{
    const QString text = m_homeserver->text().trimmed();
    return text.isEmpty() ? QStringLiteral("https://matrix.org") : text;
}

QString MatrixAccountDialog::userId() const
{
    return m_user->text().trimmed();
}

QString MatrixAccountDialog::password() const
{
    return m_password->text();
}
