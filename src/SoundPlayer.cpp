#include "SoundPlayer.h"

#include <QApplication>
#include <QAudioOutput>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMediaPlayer>
#include <QResource>
#include <QStandardPaths>
#include <QUrl>
#include <QtMath>

#include "SignalCli.h"

// Ensure the embedded sound resource is linked into the application.
static void initSoundsResource()
{
    Q_INIT_RESOURCE(sounds);
}

namespace {
    constexpr int kRate = 44100;

    // Inside the Flatpak sandbox the command line players (pw-play in particular)
    // need the PipeWire socket, which the sandbox deliberately does not expose.
    // Qt Multimedia talks to the PulseAudio socket instead (granted via
    // --socket=pulseaudio), so the sound is played in-process there.
    bool runsInFlatpak()
    {
#ifdef Q_OS_LINUX
        return !qEnvironmentVariableIsEmpty("FLATPAK_ID")
            || QFileInfo::exists(QStringLiteral("/.flatpak-info"));
#else
        return false;
#endif
    }

    QByteArray wavFile(const QVector<float> &samples)
    {
        QByteArray pcm;
        pcm.resize(samples.size() * 2);

        auto *out = reinterpret_cast<qint16 *>(pcm.data());
        for (int i = 0; i < samples.size(); ++i) {
            out[i] = static_cast<qint16>(
                qBound(-1.0f, samples[i], 1.0f) * 32767.0f);
        }

        auto le32 = [](quint32 v) {
            return QByteArray(reinterpret_cast<const char *>(&v), 4);
        };
        auto le16 = [](quint16 v) {
            return QByteArray(reinterpret_cast<const char *>(&v), 2);
        };

        QByteArray w("RIFF");
        w += le32(36 + pcm.size());
        w += "WAVEfmt ";
        w += le32(16) + le16(1) + le16(1) + le32(kRate)
        + le32(kRate * 2) + le16(2) + le16(16);
        w += "data";
        w += le32(pcm.size());
        w += pcm;

        return w;
    }

    // A decaying note with two overtones; short attack and release avoid clicks.
    void addNote(QVector<float> &buf, double freq, double start,
                 double dur, double amp, double decay)
    {
        const int from = int(start * kRate);
        const int n = int(dur * kRate);

        if (from + n > buf.size())
            buf.resize(from + n);

        for (int i = 0; i < n; ++i) {
            const double t = double(i) / kRate;
            const double attack = qMin(1.0, t / 0.004);
            const double release = qMin(1.0, (dur - t) / 0.02);
            const double env = qExp(-t * decay) * attack * release;
            const double ph = 2 * M_PI * freq * t;

            buf[from + i] += float(
                amp * env
                * (qSin(ph) + 0.28 * qSin(2 * ph)
                + 0.08 * qSin(3 * ph)));
        }
    }
} // namespace

QStringList SoundPlayer::builtinIds()
{
    return {
        QStringLiteral("chime"),
        QStringLiteral("pop"),
        QStringLiteral("ding"),
        QStringLiteral("pop-ogg")
    };
}

QString SoundPlayer::builtinTitle(const QString &id)
{
    if (id == QLatin1String("chime"))
        return tr("Chime");
    if (id == QLatin1String("pop"))
        return tr("Pop");
    if (id == QLatin1String("ding"))
        return tr("Ding");
    if (id == QLatin1String("pop-ogg"))
        return tr("Pop (OGG)");

    return id;
}

QByteArray SoundPlayer::synthesize(const QString &id)
{
    QVector<float> buf;

    if (id == QLatin1String("pop") || id == QLatin1String("pop-ogg")) {
        const int n = int(0.14 * kRate);
        buf.resize(n);
        double phase = 0;

        for (int i = 0; i < n; ++i) {
            const double t = double(i) / kRate;
            phase += 2 * M_PI
            * (950.0 - 520.0 * qMin(1.0, t / 0.1))
            / kRate;

            const double env =
            qExp(-t * 28)
            * qMin(1.0, t / 0.002)
            * qMin(1.0, (0.14 - t) / 0.01);

            buf[i] = float(0.6 * env * qSin(phase));
        }
    } else if (id == QLatin1String("ding")) {
        addNote(buf, 1046.5, 0.0, 0.9, 0.5, 4.5); // C6
    } else {
        // Chime: two rising notes.
        addNote(buf, 1318.5, 0.0, 0.45, 0.45, 7.0); // E6
        addNote(buf, 1760.0, 0.16, 0.65, 0.45, 5.5); // A6
    }

    float peak = 0.0f;
    for (float v : std::as_const(buf))
        peak = qMax(peak, qAbs(v));

    if (peak > 0.0f) {
        for (float &v : buf)
            v = v / peak * 0.8f; // Normalise, leave headroom.
    }

    return wavFile(buf);
}

SoundPlayer::SoundPlayer(QObject *parent)
: QObject(parent)
{
}

SoundPlayer::~SoundPlayer()
{
    if (m_proc) {
        // Application is closing: cut a still-playing sound short.
        m_proc->disconnect(this);
        m_proc->kill();
        m_proc->waitForFinished(300);
    }
}

QString SoundPlayer::popResource(bool wavOnly)
{
    return wavOnly ? QStringLiteral(":/sounds/pop.wav") : QStringLiteral(":/sounds/pop.ogg");
}

bool SoundPlayer::powerShellCanPlay(const QString &file)
{
    return file.endsWith(QLatin1String(".wav"), Qt::CaseInsensitive);
}

QString SoundPlayer::resolveFile(const NotificationSettings &s) const
{
    if (s.soundId == QLatin1String("custom")
        && !s.soundFile.isEmpty()
        && QFileInfo::exists(s.soundFile)) {
        return s.soundFile;
        }

        // The embedded "Pop" is extracted to the cache directory. Windows can only
        // play WAV through PowerShell, so it gets the WAV copy there.
        if (s.soundId == QLatin1String("pop-ogg")) {
            initSoundsResource();

            const QString dir =
            QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
            + QStringLiteral("/sounds");

            if (!QDir().mkpath(dir))
                return {};

#ifdef Q_OS_WIN
            const bool wavOnly = true;
#else
            const bool wavOnly = false;
#endif
            const QString path = dir + (wavOnly ? QStringLiteral("/pop-ogg.wav")
                                                : QStringLiteral("/pop-ogg.ogg"));

            QFile resource(popResource(wavOnly));
            if (!resource.open(QIODevice::ReadOnly))
                return {};

            const QByteArray data = resource.readAll();

            if (QFileInfo(path).size() != data.size()) {
                QFile f(path);
                if (!f.open(QIODevice::WriteOnly)
                    || f.write(data) != data.size()) {
                    return {};
                    }
            }

            return path;
        }

        // Existing synthesized built-in sounds.
        const QString id = builtinIds().contains(s.soundId)
        ? s.soundId
        : QStringLiteral("chime");

        const QString dir =
        QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QStringLiteral("/sounds");

        QDir().mkpath(dir);

        const QString path = dir + QLatin1Char('/') + id
        + QStringLiteral(".wav");

        const QByteArray wav = synthesize(id);

        if (QFileInfo(path).size() != wav.size()) {
            QFile f(path);
            if (f.open(QIODevice::WriteOnly))
                f.write(wav);
        }

        return path;
}

bool SoundPlayer::findCommand(const QString &file, Command *out) const
{
    auto have = [](const QString &name) {
        return !QStandardPaths::findExecutable(name).isEmpty();
    };

    #if defined(Q_OS_MACOS)
    if (have(QStringLiteral("afplay"))) {
        *out = {QStringLiteral("afplay"), {file}};
        return true;
    }
    #elif defined(Q_OS_WIN)
    QString quoted = file;
    quoted.replace(QLatin1Char('\''), QStringLiteral("''"));

    *out = {
        QStringLiteral("powershell"),
        {
            QStringLiteral("-NoProfile"),
            QStringLiteral("-Command"),
            QStringLiteral("(New-Object Media.SoundPlayer '%1').PlaySync()")
            .arg(quoted)
        }
    };
    return true;
    #else
    if (have(QStringLiteral("pw-play"))) {
        *out = {QStringLiteral("pw-play"), {file}};
        return true;
    }
    if (have(QStringLiteral("paplay"))) {
        *out = {QStringLiteral("paplay"), {file}};
        return true;
    }
    if (have(QStringLiteral("canberra-gtk-play"))) {
        *out = {
            QStringLiteral("canberra-gtk-play"),
            {QStringLiteral("-f"), file}
        };
        return true;
    }
    if (have(QStringLiteral("aplay"))) {
        *out = {
            QStringLiteral("aplay"),
            {QStringLiteral("-q"), file}
        };
        return true;
    }
    if (have(QStringLiteral("play"))) {
        *out = {
            QStringLiteral("play"),
            {QStringLiteral("-q"), file}
        };
        return true;
    }
    #endif

    Q_UNUSED(have)
    return false;
}

QString SoundPlayer::playerName() const
{
    if (runsInFlatpak())
        return QStringLiteral("Qt Multimedia");

    Command c;
    return findCommand(QString(), &c) ? c.program : QString();
}

bool SoundPlayer::play(const QString &file)
{
    if (file.isEmpty()) {
        QApplication::beep();
        emit failed(tr("No audio file is available to play."));
        return false;
    }

#ifdef Q_OS_WIN
    // PowerShell's SoundPlayer cannot play anything but WAV.
    if (!powerShellCanPlay(file))
        return playInProcess(file);
#endif

    // Flatpak: no pw-play / paplay without extra sandbox permissions.
    if (runsInFlatpak())
        return playInProcess(file);

    Command cmd;
    if (!findCommand(file, &cmd)) {
        QApplication::beep();
        emit failed(
            tr("No audio player was found (tried pw-play, paplay, "
            "canberra-gtk-play, aplay, play)."));
        return false;
    }

    if (m_media) m_media->stop(); // a new sound replaces one that is still playing
    stopProcess();

    auto *p = new QProcess(this);
    m_proc = p;
    p->setProcessEnvironment(SignalCli::childEnvironment());

    connect(p, &QProcess::finished, this,
            [this, p](int code, QProcess::ExitStatus st) {
                if (code != 0 || st != QProcess::NormalExit) {
                    emit failed(
                        tr("The audio player failed: %1")
                        .arg(QString::fromUtf8(
                            p->readAllStandardError()).trimmed()));
                }

                if (m_proc == p)
                    m_proc = nullptr;

                p->deleteLater();
            });

    connect(p, &QProcess::errorOccurred, this,
            [this, p](QProcess::ProcessError e) {
                if (e == QProcess::FailedToStart) {
                    emit failed(
                        tr("The audio player could not be started: %1")
                        .arg(p->errorString()));

                    if (m_proc == p)
                        m_proc = nullptr;

                    p->deleteLater();
                }
            });

    p->start(cmd.program, cmd.args);
    p->closeWriteChannel();

    return true;
}

void SoundPlayer::stopProcess()
{
    if (!m_proc) return;
    m_proc->disconnect(this);
    m_proc->kill();
    m_proc->deleteLater();
    m_proc = nullptr;
}

bool SoundPlayer::playInProcess(const QString &file)
{
    if (file.isEmpty()) {
        QApplication::beep();
        emit failed(tr("No audio file is available to play."));
        return false;
    }

    if (!m_media) {
        m_audioOut = new QAudioOutput(this);
        m_media = new QMediaPlayer(this);
        m_media->setAudioOutput(m_audioOut);
        connect(m_media, &QMediaPlayer::errorOccurred, this,
                [this](QMediaPlayer::Error, const QString &error) {
                    emit failed(tr("The audio player failed: %1").arg(error));
                });
    }

    stopProcess();
    m_media->stop();
    m_media->setSource(QUrl::fromLocalFile(file));
    m_media->play();
    return true;
}
