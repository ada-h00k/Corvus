#include "LockDialog.h"

#include "AppIcon.h"

#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QShowEvent>
#include <QVBoxLayout>

LockDialog::LockDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Corvus is locked"));
    setModal(true);
    setMinimumWidth(380);

    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(28, 26, 28, 20);
    lay->setSpacing(12);

    auto *icon = new QLabel;
    icon->setPixmap(AppIcon::app().pixmap(64, 64));
    icon->setAlignment(Qt::AlignCenter);
    lay->addWidget(icon);

    auto *title = new QLabel(tr("Corvus is locked"));
    QFont titleFont = title->font();
    titleFont.setPointSize(titleFont.pointSize() + 4);
    titleFont.setBold(true);
    title->setFont(titleFont);
    title->setAlignment(Qt::AlignCenter);
    lay->addWidget(title);

    auto *intro = new QLabel(tr("Enter the app lock password to continue."));
    intro->setWordWrap(true);
    intro->setAlignment(Qt::AlignCenter);
    intro->setEnabled(false);
    lay->addWidget(intro);

    m_password = new QLineEdit;
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setPlaceholderText(tr("Password"));
    m_password->setClearButtonEnabled(false);
    lay->addWidget(m_password);

    m_error = new QLabel;
    m_error->setStyleSheet(QStringLiteral("color: #c0392b;"));
    m_error->setWordWrap(true);
    m_error->setAlignment(Qt::AlignCenter);
    lay->addWidget(m_error);

    auto *buttons = new QHBoxLayout;
    m_quit = new QPushButton(tr("Quit Corvus"));
    m_unlock = new QPushButton(tr("Unlock"));
    m_unlock->setDefault(true);
    buttons->addWidget(m_quit);
    buttons->addStretch(1);
    buttons->addWidget(m_unlock);
    lay->addLayout(buttons);

    connect(m_quit, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_unlock, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_password, &QLineEdit::returnPressed, this, [this] {
        if (m_unlock->isEnabled()) accept();
    });
    connect(m_password, &QLineEdit::textChanged, this, [this] { validate(); });
    connect(m_password, &QLineEdit::textEdited, m_error, &QLabel::clear);
    validate();
}

QString LockDialog::password() const { return m_password->text(); }

void LockDialog::clearPassword()
{
    m_password->clear();
    m_password->setFocus();
}

void LockDialog::setError(const QString &text) { m_error->setText(text); }

void LockDialog::setBusy(bool busy)
{
    m_password->setEnabled(!busy);
    m_unlock->setEnabled(!busy && !m_password->text().isEmpty());
    m_quit->setEnabled(!busy);
}

void LockDialog::validate()
{
    m_unlock->setEnabled(!m_password->text().isEmpty());
}

void LockDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    m_password->setFocus();
}
