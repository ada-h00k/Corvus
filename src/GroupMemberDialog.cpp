#include "GroupMemberDialog.h"

#include <QDialogButtonBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>

namespace {
constexpr int kAvatarSize = 56;

QPixmap roundPixmap(const QPixmap &src, int size)
{
    const qreal dpr = 2.0; // sharp on HiDPI screens, the source is only 64 px anyway
    QPixmap out(QSize(size, size) * dpr);
    out.setDevicePixelRatio(dpr);
    out.fill(Qt::transparent);
    if (src.isNull()) return out;
    QPainter p(&out);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addEllipse(QRectF(0, 0, size, size));
    p.setClipPath(clip);
    p.drawPixmap(QRect(0, 0, size, size), src);
    return out;
}
} // namespace

// A plain Qt dialog (title bar, standard buttons) like the other dialogs of Corvus, so it follows
// the system style: picture and name on top, then one button per action.
GroupMemberDialog::GroupMemberDialog(const Options &o, QWidget *parent)
    : QDialog(parent)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(o.name);
    setMinimumWidth(300);

    auto *root = new QVBoxLayout(this);

    auto *header = new QHBoxLayout;
    header->setSpacing(12);
    auto *avatar = new QLabel;
    avatar->setPixmap(roundPixmap(o.avatar, kAvatarSize));
    avatar->setFixedSize(kAvatarSize, kAvatarSize);
    header->addWidget(avatar);
    auto *texts = new QVBoxLayout;
    texts->setSpacing(2);
    auto *name = new QLabel(o.name);
    QFont nameFont = name->font();
    nameFont.setBold(true);
    nameFont.setPointSizeF(nameFont.pointSizeF() * 1.2);
    name->setFont(nameFont);
    name->setWordWrap(true);
    name->setTextInteractionFlags(Qt::TextSelectableByMouse);
    texts->addStretch(1);
    texts->addWidget(name);
    if (!o.detail.isEmpty() && o.detail != o.name) {
        auto *detail = new QLabel(o.detail);
        detail->setEnabled(false); // muted colour
        detail->setTextInteractionFlags(Qt::TextSelectableByMouse);
        texts->addWidget(detail);
    }
    texts->addStretch(1);
    header->addLayout(texts, 1);
    root->addLayout(header);

    auto *line = new QFrame;
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    root->addWidget(line);

    auto *list = new QVBoxLayout;
    // (no Video / Voice: Corvus cannot make calls)
    QPushButton *message = addAction(list, tr("Message"), &GroupMemberDialog::messageRequested);
    message->setDefault(true);
    addAction(list, o.hasNickname ? tr("Change nickname …") : tr("Nickname …"), &GroupMemberDialog::nicknameRequested);
    addAction(list, o.blocked ? tr("Unblock") : tr("Block …"), &GroupMemberDialog::blockToggled);
    if (o.canSafetyNumber)
        addAction(list, tr("View safety number …"), &GroupMemberDialog::safetyNumberRequested);
    if (o.canAddToGroup)
        addAction(list, tr("Add to another group …"), &GroupMemberDialog::addToGroupRequested);
    if (o.showAdmin)
        addAction(list, o.isAdmin ? tr("Remove admin") : tr("Make admin"), &GroupMemberDialog::adminToggled);
    if (o.canRemove)
        addAction(list, tr("Remove from group …"), &GroupMemberDialog::removeRequested);
    root->addLayout(list);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

QPushButton *GroupMemberDialog::addAction(QVBoxLayout *list, const QString &text, void (GroupMemberDialog::*signal)())
{
    auto *button = new QPushButton(text);
    // The dialog closes before the signal is emitted, so a follow-up dialog of MainWindow
    // does not open on top of this one.
    connect(button, &QPushButton::clicked, this, [this, signal] {
        accept();
        emit (this->*signal)();
    });
    list->addWidget(button);
    return button;
}
