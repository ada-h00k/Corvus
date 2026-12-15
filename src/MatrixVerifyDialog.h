#pragma once

#include <QDialog>
#include <QList>
#include <QPair>
#include <QString>

// Accounts → Matrix → Verify this device …: the seven emojis of a Matrix
// verification, and the question whether the other device shows the same ones.
//
// The backend drives the flow; the dialog only shows what it reports and answers
// it. "They match" accepts the dialog, "They do not match" rejects it.
class MatrixVerifyDialog : public QDialog
{
    Q_OBJECT
public:
    // `emojis` holds symbol and description in the order the backend sent them.
    MatrixVerifyDialog(const QString &deviceName, const QList<QPair<QString, QString>> &emojis,
                       QWidget *parent = nullptr);

    // True when the user said the emojis differ. A closed window is not a
    // mismatch: it only cancels the flow.
    bool mismatched() const { return m_mismatched; }

private:
    bool m_mismatched = false;
};
