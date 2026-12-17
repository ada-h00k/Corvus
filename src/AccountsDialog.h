#pragma once

#include <QDialog>
#include <QList>
#include <QString>

class QTreeWidget;
class QPushButton;

// Pidgin-like overview of every configured account. One row per account with
// its protocol, account id and live connection state. The dialog only shows
// data and emits requests; MainWindow carries them out.
class AccountsDialog : public QDialog
{
    Q_OBJECT
public:
    struct Row {
        QString key;
        QString backend;
        QString accountId;
        bool enabled = true;
        bool available = true;
        QString status;
    };

    explicit AccountsDialog(QWidget *parent = nullptr);
    void setRows(const QList<Row> &rows);
    QString selectedKey() const;

signals:
    void enabledChanged(const QString &accountKey, bool enabled);
    void removeRequested(const QString &accountKey);
    void addRequested(const QString &backend);

private:
    QTreeWidget *m_tree = nullptr;
    QPushButton *m_remove = nullptr;
    QPushButton *m_addSignal = nullptr;
    QPushButton *m_addMatrix = nullptr;
    QPushButton *m_addIrc = nullptr;
    bool m_updating = false;
};
