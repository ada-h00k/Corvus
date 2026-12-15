#include "MatrixVerifyDialog.h"

#include <QDialogButtonBox>
#include <QFont>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

MatrixVerifyDialog::MatrixVerifyDialog(const QString &deviceName,
                                       const QList<QPair<QString, QString>> &emojis, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Verify this device"));
    setObjectName(QStringLiteral("matrixVerifyDialog"));

    auto *title = new QLabel(deviceName.isEmpty()
                                 ? tr("Compare these emojis with the other device.")
                                 : tr("Compare these emojis with \"%1\".").arg(deviceName),
                             this);
    title->setTextFormat(Qt::PlainText); // the device name is remote data
    title->setWordWrap(true);
    title->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto *grid = new QGridLayout;
    QFont symbolFont = font();
    symbolFont.setPointSize(symbolFont.pointSize() + 18);
    int column = 0;
    for (const auto &emoji : emojis) {
        auto *symbol = new QLabel(emoji.first, this);
        symbol->setFont(symbolFont);
        symbol->setAlignment(Qt::AlignCenter);
        auto *description = new QLabel(emoji.second, this);
        description->setAlignment(Qt::AlignCenter);
        grid->addWidget(symbol, 0, column);
        grid->addWidget(description, 1, column);
        ++column;
    }
    grid->setHorizontalSpacing(14);
    auto *row = new QHBoxLayout;
    row->addStretch(1);
    row->addLayout(grid);
    row->addStretch(1);

    auto *hint = new QLabel(tr("Both devices must show the same seven emojis in the same order. "
                               "If they differ, the verification is being watched: choose "
                               "\"They do not match\"."),
                            this);
    hint->setWordWrap(true);

    auto *lay = new QVBoxLayout(this);
    lay->addWidget(title);
    lay->addLayout(row);
    lay->addWidget(hint);

    auto *box = new QDialogButtonBox(this);
    QPushButton *match = box->addButton(tr("They match"), QDialogButtonBox::AcceptRole);
    QPushButton *differ = box->addButton(tr("They do not match"), QDialogButtonBox::RejectRole);
    connect(match, &QPushButton::clicked, this, &QDialog::accept);
    connect(differ, &QPushButton::clicked, this, [this] {
        m_mismatched = true;
        reject();
    });
    lay->addWidget(box);
}
