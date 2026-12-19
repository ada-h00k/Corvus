#include "AccountsDialog.h"

#include "Accounts.h"
#include "Backends.h"
#include "SignalCli.h"

#include <QAction>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMenu>
#include <QMouseEvent>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
Backends::Kind backendKind(const QString &id)
{
    Backends::Kind kind = Backends::Kind::Signal;
    Backends::fromId(id, &kind);
    return kind;
}

// Clicking anywhere in the Active cell toggles the account, not only the small
// check indicator. Clicks on the indicator itself stay with the default handler.
class AccountTree : public QTreeWidget
{
public:
    using QTreeWidget::QTreeWidget;

protected:
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        const QPoint pos = event->position().toPoint();
        const QModelIndex index = indexAt(pos);
        QTreeWidget::mouseReleaseEvent(event);
        if (event->button() != Qt::LeftButton || !index.isValid() || index.column() != 0) return;
        QTreeWidgetItem *item = itemFromIndex(index);
        if (!item || !item->flags().testFlag(Qt::ItemIsUserCheckable) || !item->flags().testFlag(Qt::ItemIsEnabled))
            return;
        QStyleOptionViewItem option;
        initViewItemOption(&option);
        option.rect = visualRect(index);
        option.features |= QStyleOptionViewItem::HasCheckIndicator;
        option.checkState = item->checkState(0);
        const QRect indicator = style()->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &option, this);
        if (!indicator.contains(pos))
            item->setCheckState(0, item->checkState(0) == Qt::Checked ? Qt::Unchecked : Qt::Checked);
    }
};
}

AccountsDialog::AccountsDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Accounts"));
    setObjectName(QStringLiteral("accountsDialog"));
    resize(580, 340);

    auto *layout = new QVBoxLayout(this);
    m_tree = new AccountTree(this);
    m_tree->setObjectName(QStringLiteral("accountsTree"));
    m_tree->setRootIsDecorated(false);
    m_tree->setAlternatingRowColors(true);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tree->setColumnCount(4);
    m_tree->setHeaderLabels({tr("Active"), tr("Protocol"), tr("Account"), tr("Status")});
    m_tree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_tree->header()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    layout->addWidget(m_tree, 1);

    auto *buttons = new QHBoxLayout;
    m_add = new QPushButton(tr("Add account …"), this);
    m_add->setObjectName(QStringLiteral("accountsAdd"));
    m_add->setToolTip(tr("Add an account for one of the protocols"));
    auto *addMenu = new QMenu(m_add);
    QAction *addSignal = addMenu->addAction(tr("Signal"));
    QAction *addMatrix = addMenu->addAction(tr("Matrix"));
    QAction *addIrc = addMenu->addAction(tr("IRC"));
    QAction *addXmpp = addMenu->addAction(tr("XMPP"));
    QAction *addTelegram = addMenu->addAction(tr("Telegram"));
    connect(addSignal, &QAction::triggered, this,
            [this] { emit addRequested(QStringLiteral("signal")); });
    connect(addMatrix, &QAction::triggered, this,
            [this] { emit addRequested(QStringLiteral("matrix")); });
    connect(addIrc, &QAction::triggered, this,
            [this] { emit addRequested(QStringLiteral("irc")); });
    connect(addXmpp, &QAction::triggered, this,
            [this] { emit addRequested(QStringLiteral("xmpp")); });
    connect(addTelegram, &QAction::triggered, this,
            [this] { emit addRequested(QStringLiteral("telegram")); });
    m_add->setMenu(addMenu);
    m_remove = new QPushButton(tr("Remove account …"), this);
    m_remove->setObjectName(QStringLiteral("accountsRemove"));
    auto *close = new QPushButton(tr("Close"), this);
    close->setObjectName(QStringLiteral("accountsClose"));
    buttons->addWidget(m_add);
    buttons->addStretch(1);
    buttons->addWidget(m_remove);
    buttons->addWidget(close);
    layout->addLayout(buttons);
    connect(m_remove, &QPushButton::clicked, this, [this] {
        const QString key = selectedKey();
        if (!key.isEmpty()) emit removeRequested(key);
    });
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, [this] {
        m_remove->setEnabled(!selectedKey().isEmpty());
    });
    connect(m_tree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *item, int column) {
        if (m_updating || column != 0) return;
        const QString key = item->data(0, Qt::UserRole).toString();
        if (!key.isEmpty()) emit enabledChanged(key, item->checkState(0) == Qt::Checked);
    });
    m_remove->setEnabled(false);
}

void AccountsDialog::setRows(const QList<Row> &rows)
{
    m_updating = true;
    const QSignalBlocker blocker(m_tree);
    const QString selected = selectedKey();
    // Update the existing rows in place when the accounts did not change. Clearing
    // and rebuilding them on every status refresh would replace the item the user
    // is clicking on and lose the click.
    bool sameRows = m_tree->topLevelItemCount() == rows.size();
    if (sameRows) {
        for (int i = 0; i < rows.size(); ++i) {
            if (m_tree->topLevelItem(i)->data(0, Qt::UserRole).toString() != rows.at(i).key) {
                sameRows = false;
                break;
            }
        }
    }
    if (sameRows) {
        for (int i = 0; i < rows.size(); ++i) {
            QTreeWidgetItem *item = m_tree->topLevelItem(i);
            const Row &row = rows.at(i);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(0, row.enabled ? Qt::Checked : Qt::Unchecked);
            item->setDisabled(!row.available);
            item->setText(1, Backends::name(backendKind(row.backend)));
            item->setText(2, SignalCli::maskNumbers(row.accountId));
            item->setText(3, row.status);
        }
    } else {
        m_tree->clear();
        for (const Row &row : rows) {
            auto *item = new QTreeWidgetItem(m_tree);
            item->setData(0, Qt::UserRole, row.key);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(0, row.enabled ? Qt::Checked : Qt::Unchecked);
            if (!row.available) item->setDisabled(true);
            item->setText(1, Backends::name(backendKind(row.backend)));
            item->setText(2, SignalCli::maskNumbers(row.accountId));
            item->setText(3, row.status);
            if (row.key == selected) item->setSelected(true);
        }
    }
    m_updating = false;
    m_remove->setEnabled(!selectedKey().isEmpty());
}

QString AccountsDialog::selectedKey() const
{
    const QList<QTreeWidgetItem *> selected = m_tree->selectedItems();
    if (selected.isEmpty()) return QString();
    return selected.first()->data(0, Qt::UserRole).toString();
}
