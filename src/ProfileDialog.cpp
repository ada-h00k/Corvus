#include "ProfileDialog.h"

#include "ProfilePage.h"

#include <QDialogButtonBox>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

ProfileDialog::ProfileDialog(const QString &title, ProfilePage *page, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(title);
    setObjectName(QStringLiteral("profileDialog"));

    // Small screens: the page scrolls instead of growing past the screen.
    auto *area = new QScrollArea;
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setWidget(page);

    auto *box = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *lay = new QVBoxLayout(this);
    lay->addWidget(area, 1);
    lay->addWidget(box);

    resize(520, 520);
}
