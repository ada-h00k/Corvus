#include "MessageRequestsDialog.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QListWidgetItem>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>

MessageRequestsDialog::MessageRequestsDialog(const RequestList &requests, Action accept, Action decline,
                                             Action block, std::function<bool(const QString &key)> blockable,
                                             QWidget *parent)
    : QDialog(parent)
    , m_accept(std::move(accept))
    , m_decline(std::move(decline))
    , m_block(std::move(block))
{
    setWindowTitle(tr("Message requests"));
    setMinimumSize(430, 260);

    auto *l = new QVBoxLayout(this);
    auto *hint = new QLabel(tr("These people sent you a message or a contact request but are not accepted yet. "
                               "Accept to chat with them, decline to hide the request, or block them."));
    hint->setWordWrap(true);
    l->addWidget(hint);

    m_list = new QListWidget(this);
    l->addWidget(m_list, 1);

    m_status = new QLabel(this);
    m_status->setStyleSheet(QStringLiteral("color: #b00020;"));
    m_status->hide();
    l->addWidget(m_status);

    auto *buttons = new QHBoxLayout();
    buttons->addStretch(1);
    auto *close = new QPushButton(tr("Close"), this);
    close->setObjectName(QStringLiteral("requestsClose"));
    buttons->addWidget(close);
    l->addLayout(buttons);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);

    for (const auto &request : requests) {
        const QString &key = request.first;
        const QString &title = request.second;

        auto *item = new QListWidgetItem(m_list);
        item->setData(Qt::UserRole, key);
        item->setSizeHint(QSize(0, 36));

        auto *row = new QWidget;
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(8, 2, 4, 2);
        auto *name = new QLabel(title, row);
        name->setTextFormat(Qt::PlainText); // a stranger's profile name: never rich text
        name->setToolTip(key);
        rowLayout->addWidget(name, 1);

        auto *acceptBtn = new QPushButton(tr("Accept"), row);
        acceptBtn->setObjectName(QStringLiteral("requestAccept"));
        acceptBtn->setToolTip(tr("Accept the request and show the conversation"));
        rowLayout->addWidget(acceptBtn);
        auto *declineBtn = new QPushButton(tr("Decline"), row);
        declineBtn->setObjectName(QStringLiteral("requestDecline"));
        declineBtn->setToolTip(tr("Keep the conversation hidden and remove the request"));
        rowLayout->addWidget(declineBtn);
        if (m_block && (!blockable || blockable(key))) {
            auto *blockBtn = new QPushButton(tr("Block …"), row);
            blockBtn->setObjectName(QStringLiteral("requestBlock"));
            blockBtn->setToolTip(tr("Block this contact and remove the request"));
            rowLayout->addWidget(blockBtn);
            connect(blockBtn, &QPushButton::clicked, this, [this, key] { this->block(key); });
        }

        m_list->setItemWidget(item, row);
        connect(acceptBtn, &QPushButton::clicked, this, [this, key] { this->accept(key); });
        connect(declineBtn, &QPushButton::clicked, this, [this, key] { this->decline(key); });
    }
}

void MessageRequestsDialog::accept(const QString &key)
{
    if (!m_accept) {
        emit accepted(key);
        removeRow(key);
        return;
    }
    // The backend may answer after the dialog has been closed; do not touch
    // the destroyed dialog in that case.
    QPointer<MessageRequestsDialog> self(this);
    m_accept(key, [self, key](const QString &err) {
        if (!self) return;
        if (err.isEmpty()) {
            emit self->accepted(key);
            self->removeRow(key);
        } else if (self->m_status) {
            self->m_status->setText(
                MessageRequestsDialog::tr("Could not accept the request: %1").arg(err));
            self->m_status->show();
        }
    });
}

void MessageRequestsDialog::decline(const QString &key)
{
    if (!m_decline) {
        emit declined(key);
        removeRow(key);
        return;
    }
    QPointer<MessageRequestsDialog> self(this);
    m_decline(key, [self, key](const QString &err) {
        if (!self) return;
        if (err.isEmpty()) {
            emit self->declined(key);
            self->removeRow(key);
        } else if (self->m_status) {
            self->m_status->setText(
                MessageRequestsDialog::tr("Could not decline the request: %1").arg(err));
            self->m_status->show();
        }
    });
}

void MessageRequestsDialog::block(const QString &key)
{
    if (!m_block) {
        decline(key);
        return;
    }
    QPointer<MessageRequestsDialog> self(this);
    m_block(key, [self, key](const QString &err) {
        if (!self) return;
        if (err.isEmpty()) {
            emit self->blockedContact(key);
            self->removeRow(key);
        } else if (self->m_status) {
            self->m_status->setText(
                MessageRequestsDialog::tr("Could not block the contact: %1").arg(err));
            self->m_status->show();
        }
    });
}

void MessageRequestsDialog::removeRow(const QString &key)
{
    for (int i = m_list->count() - 1; i >= 0; --i) {
        if (m_list->item(i)->data(Qt::UserRole).toString() == key) delete m_list->item(i);
    }
    if (m_list->count() == 0) QDialog::accept(); // nothing left to do: close the dialog
}
