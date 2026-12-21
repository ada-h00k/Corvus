#include "AppLockPasswordDialog.h"

#include "AppLockSettings.h"

#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

AppLockPasswordDialog::AppLockPasswordDialog(Mode mode, QWidget *parent) : QDialog(parent), m_mode(mode)
{
    setMinimumWidth(430);
    auto *lay = new QVBoxLayout(this);

    auto field = [this, lay](const QString &label) {
        lay->addWidget(new QLabel(label));
        auto *e = new QLineEdit;
        e->setEchoMode(QLineEdit::Password);
        lay->addWidget(e);
        connect(e, &QLineEdit::textChanged, this, [this] { validate(); });
        return e;
    };

    QString intro;
    switch (mode) {
    case Create:
        setWindowTitle(tr("Set app lock password"));
        intro = tr("Choose the password that unlocks Corvus (at least %1 characters). It is asked "
                   "for when Corvus starts and when it is opened again after the lock timeout.")
                    .arg(AppLockSettings::MinPasswordLength);
        break;
    case Change:
        setWindowTitle(tr("Change app lock password"));
        intro = tr("Enter the current password and choose a new one (at least %1 characters).")
                    .arg(AppLockSettings::MinPasswordLength);
        break;
    case Duress:
        setWindowTitle(tr("Set duress password"));
        intro = tr("If this password is entered on the lock screen, Corvus deletes the chat history "
                   "and the linked accounts stored on this computer, then closes. It must differ "
                   "from the app lock password, have at least %1 characters and cannot be recovered.")
                    .arg(AppLockSettings::MinPasswordLength);
        break;
    }
    auto *introLabel = new QLabel(intro);
    introLabel->setWordWrap(true);
    lay->addWidget(introLabel);

    if (mode == Change) m_current = field(tr("Current password:"));

    const QString passwordLabel = mode == Duress ? tr("Duress password:") : tr("Password:");
    m_pass = field(passwordLabel);
    m_confirm = field(mode == Duress ? tr("Repeat duress password:") : tr("Repeat password:"));

    m_error = new QLabel;
    m_error->setStyleSheet(QStringLiteral("color: #c0392b;"));
    m_error->setWordWrap(true);
    lay->addWidget(m_error);

    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    m_ok = box->button(QDialogButtonBox::Ok);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(box);
    validate();
}

QString AppLockPasswordDialog::password() const { return m_pass->text(); }
QString AppLockPasswordDialog::currentPassword() const { return m_current ? m_current->text() : QString(); }

void AppLockPasswordDialog::setError(const QString &text) { m_error->setText(text); }

void AppLockPasswordDialog::validate()
{
    bool ok = !m_pass->text().isEmpty();
    if (m_current && m_current->text().isEmpty()) ok = false;
    if (m_pass->text().size() < AppLockSettings::MinPasswordLength) ok = false;
    if (m_confirm->text() != m_pass->text()) {
        ok = false;
        if (!m_confirm->text().isEmpty()) m_error->setText(tr("The passwords do not match."));
    } else if (m_error->text() == tr("The passwords do not match.")) {
        m_error->clear();
    }
    m_ok->setEnabled(ok);
}
