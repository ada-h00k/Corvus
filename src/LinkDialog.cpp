#include "LinkDialog.h"
#include "SignalCli.h"

#include <QApplication>
#include <QCoreApplication>
#include <QClipboard>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPixmap>
#include <QProcess>
#include <QPushButton>
#include <QSysInfo>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QVBoxLayout>

LinkDialog::LinkDialog(const QString &executable, QWidget *parent)
    : QDialog(parent), m_exe(executable)
{
    setWindowTitle(tr("Link device"));
    setMinimumWidth(420);

    auto *lay = new QVBoxLayout(this);
    lay->addWidget(new QLabel(tr("Open Signal on your phone → Settings → Linked devices →\n"
                                 "“Link new device” and scan the QR code.")));

    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(tr("Device name:")));
    m_name = new QLineEdit(QStringLiteral("corvus (%1)").arg(QSysInfo::machineHostName()));
    row->addWidget(m_name, 1);
    m_start = new QPushButton(tr("Start"));
    row->addWidget(m_start);
    lay->addLayout(row);

    m_qr = new QLabel;
    m_qr->setAlignment(Qt::AlignCenter);
    m_qr->setMinimumHeight(40);
    lay->addWidget(m_qr);

    auto *uriRow = new QHBoxLayout;
    m_uri = new QLineEdit;
    m_uri->setReadOnly(true);
    m_uri->setPlaceholderText(tr("Link URI"));
    auto *copy = new QPushButton(tr("Copy"));
    uriRow->addWidget(m_uri, 1);
    uriRow->addWidget(copy);
    lay->addLayout(uriRow);

    m_status = new QLabel;
    m_status->setWordWrap(true);
    lay->addWidget(m_status);

    auto *cancel = new QPushButton(tr("Cancel"));
    lay->addWidget(cancel, 0, Qt::AlignRight);

    connect(m_start, &QPushButton::clicked, this, &LinkDialog::startLinking);
    connect(copy, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(m_uri->text()); });
    connect(cancel, &QPushButton::clicked, this, &LinkDialog::reject);
}

LinkDialog::~LinkDialog() { killProcess(); }

void LinkDialog::startLinking()
{
    const QString name = m_name->text().trimmed();
    if (name.isEmpty()) return;
    killProcess();
    m_buf.clear();
    m_qr->clear();
    m_uri->clear();
    if (m_transferChoice) {
        m_transferChoice->deleteLater();
        m_transferChoice = nullptr;
    }
    m_transferAnswered = false;
    m_status->setText(tr("Waiting for corvus-cli …"));
    m_start->setEnabled(false);
    m_name->setEnabled(false);

    m_proc = new QProcess(this);
    m_proc->setProcessEnvironment(SignalCli::environmentWithSecret(m_secret));
    connect(m_proc, &QProcess::readyReadStandardOutput, this, &LinkDialog::onStdout);
    connect(m_proc, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) { onFinished(code); });
    connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            m_status->setText(tr("corvus-cli could not be started: %1").arg(m_proc->errorString()));
            m_start->setEnabled(true);
            m_name->setEnabled(true);
        }
    });
    SignalCli::startProcess(m_proc, m_exe, {QStringLiteral("link"), QStringLiteral("-n"), name});
}

void LinkDialog::onStdout()
{
    m_buf += m_proc->readAllStandardOutput();
    // Process complete lines only; keep the trailing partial one in the buffer.
    int nl;
    while ((nl = m_buf.indexOf('\n')) >= 0) {
        const QString s = QString::fromUtf8(m_buf.left(nl)).trimmed();
        m_buf.remove(0, nl + 1);
        if (s.isEmpty()) continue;
        // corvus-cli reports the phone's transfer offer and the import progress here, after
        // the QR code was scanned and confirmed (Signal's synchronized start).
        if (s == QLatin1String("history-offered")) {
            offerHistoryTransfer();
        } else if (s.startsWith(QLatin1String("history-progress "))) {
            m_status->setText(tr("Importing chat history … (%1 messages)").arg(s.mid(17)));
        } else if (s.startsWith(QLatin1String("history-done"))) {
            const QString count = s.mid(13).trimmed();
            m_status->setText(count.isEmpty() ? tr("Chat history transferred.")
                                              : tr("Chat history transferred (%1 messages).").arg(count));
        } else if (s == QLatin1String("history-skip")) {
            m_status->setText(tr("Linked without chat history."));
        } else if (s.startsWith(QLatin1String("history-error "))) {
            m_status->setText(tr("The chat history transfer failed, linking continues without it:\n%1")
                                  .arg(s.mid(14)));
        } else if (s.startsWith(QLatin1String("sgnl://")) || s.startsWith(QLatin1String("tsdevice:"))) {
            showUri(s);
        }
    }
}

// The phone offers to transfer the recent chat history when linking ("Transfer message
// history" / "Don't transfer" on the phone). corvus-cli surfaces that offer here; the answer
// decides whether the archive is downloaded and imported.
void LinkDialog::offerHistoryTransfer()
{
    if (m_transferChoice) return;
    m_transferAnswered = false;

    m_transferChoice = new QWidget(this);
    auto *lay = new QVBoxLayout(m_transferChoice);
    lay->setContentsMargins(0, 0, 0, 0);
    auto *label = new QLabel(tr("Your phone offers to transfer the recent chat history "
                                "(last 45 days) to this computer."));
    label->setWordWrap(true);
    lay->addWidget(label);
    auto *row = new QHBoxLayout;
    auto *yes = new QPushButton(tr("Transfer history"));
    auto *no = new QPushButton(tr("Continue without"));
    row->addWidget(yes, 1);
    row->addWidget(no, 1);
    lay->addLayout(row);
    qobject_cast<QVBoxLayout *>(layout())->insertWidget(layout()->count() - 1, m_transferChoice);
    m_status->setText(tr("Waiting for your choice …"));

    connect(yes, &QPushButton::clicked, this, [this] { answerTransfer(true); });
    connect(no, &QPushButton::clicked, this, [this] { answerTransfer(false); });
}

void LinkDialog::answerTransfer(bool transfer)
{
    if (m_transferAnswered || !m_proc) return;
    m_transferAnswered = true;
    if (m_transferChoice) {
        m_transferChoice->deleteLater();
        m_transferChoice = nullptr;
    }
    m_status->setText(transfer ? tr("Transferring chat history …")
                               : tr("Linked without chat history."));
    m_proc->write((transfer ? QStringLiteral("transfer") : QStringLiteral("skip"))
                      .toUtf8()
                  + '\n');
}

void LinkDialog::showUri(const QString &uri)
{
    if (m_uri->text() == uri) return;
    m_uri->setText(uri);

    // Also look next to the application (the Windows setup ships qrencode.exe there).
    QString qrencode = QStandardPaths::findExecutable(QStringLiteral("qrencode"),
                                                      {QCoreApplication::applicationDirPath()});
    if (qrencode.isEmpty())
        qrencode = QStandardPaths::findExecutable(QStringLiteral("qrencode"));
    if (qrencode.isEmpty()) // apps started from Finder get a PATH without Homebrew
        qrencode = QStandardPaths::findExecutable(QStringLiteral("qrencode"),
                                                  {QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin")});
    if (!qrencode.isEmpty()) {
        // Write the PNG to a temporary file instead of stdout: qrencode.exe on Windows does
        // not put stdout into binary mode, which corrupts the PNG data.
        QTemporaryFile png(QDir::temp().filePath(QStringLiteral("corvus-qr-XXXXXX.png")));
        if (png.open()) {
            const QString pngPath = png.fileName();
            png.close();
            QProcess q;
            q.start(qrencode, {QStringLiteral("-t"), QStringLiteral("PNG"), QStringLiteral("-s"), QStringLiteral("6"),
                               QStringLiteral("-m"), QStringLiteral("2"), QStringLiteral("-o"), pngPath});
            q.write(uri.toUtf8());
            q.closeWriteChannel();
            if (q.waitForFinished(5000) && q.exitCode() == 0) {
                QPixmap pm;
                if (pm.load(pngPath, "PNG")) {
                    m_qr->setPixmap(pm);
                    m_status->setText(tr("Please scan the QR code with your phone …"));
                    adjustSize(); // grow to show the whole QR code
                    return;
                }
            }
        }
    }
    m_qr->setText(tr("To display the QR code, please install “qrencode”\n"
                     "(e.g. apt/brew install qrencode). Keep the linking URI private."));
    m_status->setText(tr("Waiting for confirmation on your phone …"));
    adjustSize();
}

void LinkDialog::onFinished(int exitCode)
{
    if (exitCode == 0) {
        accept();
        return;
    }
    const QString err = m_proc ? QString::fromUtf8(m_proc->readAllStandardError()).trimmed() : QString();
    m_status->setText(tr("Linking failed (exit code %1).\n%2").arg(exitCode).arg(err));
    m_start->setEnabled(true);
    m_name->setEnabled(true);
}

void LinkDialog::reject()
{
    killProcess();
    QDialog::reject();
}

void LinkDialog::killProcess()
{
    if (!m_proc) return;
    QProcess *p = m_proc;
    m_proc = nullptr;
    p->disconnect(this);
    if (p->state() != QProcess::NotRunning) {
        p->terminate();
        if (!p->waitForFinished(2000)) {
            SignalCli::killTree(p);
            p->waitForFinished(1000);
        }
    }
    p->deleteLater();
}
