#include "audio/Speech.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

#include <algorithm>

namespace sp {
namespace {

/// More than can sound at once; a file that is being read stays readable after
/// it has been removed in any case.
constexpr qsizetype kKeptFiles = 32;

} // namespace

Speech::Speech(QObject *parent)
    : QObject(parent)
{
    detectEngine();

    // In the user's runtime directory rather than the shared /tmp, and
    // with the process number in the name. A fixed name in a shared folder
    // meant two copies fighting over one file, and an outsider being able
    // to slip their own in — and Pipecast would speak it into the
    // microphone.
    QString base = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (base.isEmpty()) {
        base = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    }
    QDir().mkpath(base);
    m_base = QDir(base).filePath(
        QStringLiteral("pipecast-speech-%1-").arg(QCoreApplication::applicationPid()));

    buildVoiceList();
    if (!m_voices.isEmpty()) {
        m_voiceId = m_voices.first().id;
    }

    m_process = new QProcess(this);
    // The message has to name the cause rather than shrug: "it did not
    // manage" gives neither me nor the user a single thing to go on.
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (m_cancelling) {
            return;
        }

        const QString stderrText =
            QString::fromUtf8(m_process->readAllStandardError()).trimmed();
        if (status == QProcess::CrashExit || code != 0) {
            m_made.clear(); // half a file is not to be played the next time
        }

        if (status == QProcess::CrashExit) {
            Q_EMIT failed(tr("%1 crashed. %2").arg(m_speaking, stderrText));
        } else if (code != 0) {
            Q_EMIT failed(tr("%1 finished with code %2. %3")
                              .arg(m_speaking).arg(code).arg(stderrText));
        } else if (!QFile::exists(m_outputPath)) {
            Q_EMIT failed(tr("%1 ran, but the file %2 never appeared.")
                              .arg(m_speaking, m_outputPath));
        } else {
            Q_EMIT ready(m_outputPath, m_phrase);
        }
        if (!m_next.isEmpty() && m_process->state() == QProcess::NotRunning) {
            say(m_next.takeFirst());
        }
    });

    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            Q_EMIT failed(tr("Could not start %1 (%2).").arg(m_speaking, m_process->program()));
        }
    });
}

Speech::~Speech()
{
    for (const QString &file : std::as_const(m_files)) {
        QFile::remove(file);
    }
}

void Speech::buildVoiceList()
{
    m_voices.clear();

    if (!QStandardPaths::findExecutable(QStringLiteral("espeak-ng")).isEmpty()
        || !QStandardPaths::findExecutable(QStringLiteral("espeak")).isEmpty()) {

        // The characters are put together from espeak variants. These are
        // not recordings of real voices but chosen synthesiser parameters
        // — recognisable, but not passed off as the original.
        m_voices.append({QStringLiteral("hawking"), tr("Stephen Hawking"),
                         QStringLiteral("espeak"), QString(), 40, -10});

    }

    // SAM — Software Automatic Mouth, 1982, that same raspy
    // character-by-character synthesiser from the Commodore 64. The
    // community takes it for the voice of V1 from ULTRAKILL.
    //
    // It knows English and no Russian at all — that is the point of it
    // rather than a shortcoming: the engine comes from a time when such
    // programs had no Cyrillic in them.
    if (!QStandardPaths::findExecutable(QStringLiteral("sam")).isEmpty()) {
        m_voices.append({QStringLiteral("sam"), tr("SAM (V1, English only)"),
                         QStringLiteral("sam"), QString(), 64, 72, 0.26f});
    }

    // RHVoice voices, if installed — they sound human.
    for (const QString &root : {QStringLiteral("/usr/share/RHVoice/voices"),
                                QStringLiteral("/usr/local/share/RHVoice/voices")}) {
        QDir dir(root);
        for (const QString &name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            m_voices.append({QStringLiteral("rhvoice:") + name,
                             tr("%1 (natural voice)").arg(name),
                             QStringLiteral("rhvoice"), name, 50, 0});
        }
    }
}

void Speech::setVoice(const QString &id)
{
    for (const Voice &voice : m_voices) {
        if (voice.id == id) {
            m_voiceId = id;
            return;
        }
    }
}

float Speech::currentVoiceGain() const
{
    for (const Voice &voice : m_voices) {
        if (voice.id == m_voiceId) {
            return voice.gain;
        }
    }
    return 1.0f;
}

QList<Speech::Voice> Speech::voices() const
{
    return m_voices;
}

/// The executable a particular voice needs, or an empty string if the
/// engine behind it is not installed.
///
/// The engine is asked per voice rather than globally. A global check was
/// what silenced SAM: it lives in ~/.local/bin and was not among the
/// candidates below, so with espeak removed the program decided nothing
/// was installed at all — while SAM sat in the list, could be chosen, and
/// said nothing when pressed.
static QString binaryForVoice(const Speech::Voice &voice)
{
    if (voice.engine == QLatin1String("rhvoice")) {
        return QStandardPaths::findExecutable(QStringLiteral("RHVoice-test"));
    }
    if (voice.engine == QLatin1String("sam")) {
        return QStandardPaths::findExecutable(QStringLiteral("sam"));
    }
    if (voice.engine == QLatin1String("espeak")) {
        const QString ng = QStandardPaths::findExecutable(QStringLiteral("espeak-ng"));
        return ng.isEmpty() ? QStandardPaths::findExecutable(QStringLiteral("espeak")) : ng;
    }
    return {};
}

void Speech::detectEngine()
{
    // From best to worst. RHVoice sounds human; espeak-ng is a robot, but
    // it is almost everywhere and needs no installing.
    //
    // This is only for the hints in the interface. Which program speaks a
    // phrase is decided by the chosen voice, see binaryForVoice().
    struct Candidate {
        const char *binary;
        const char *name;
    };
    static const Candidate candidates[] = {
        {"RHVoice-test", "RHVoice"},
        {"espeak-ng",    "eSpeak NG"},
        {"espeak",       "eSpeak"},
        // Last: SAM speaks English alone, so it is a fallback rather than
        // a choice. But it is a real engine, and with it installed the
        // program can speak — which is better than refusing to.
        {"sam",          "SAM"},
    };

    for (const auto &candidate : candidates) {
        const QString path = QStandardPaths::findExecutable(QLatin1String(candidate.binary));
        if (path.isEmpty()) {
            continue;
        }

        // RHVoice with no voices installed exits with code 0 and creates
        // no file — that is, it looks like it works while actually staying
        // silent. The language package contains no voices; they are
        // installed separately.
        if (qstrcmp(candidate.binary, "RHVoice-test") == 0 && !hasRHVoiceVoices()) {
            m_rhvoiceWithoutVoices = true;
            continue;
        }

        m_engine = path;
        m_engineName = QLatin1String(candidate.name);
        return;
    }
}

bool Speech::hasRHVoiceVoices()
{
    // The voices live as directories; an empty or missing folder means
    // there is nothing to synthesise with.
    for (const QString &root : {QStringLiteral("/usr/share/RHVoice/voices"),
                                QStringLiteral("/usr/local/share/RHVoice/voices")}) {
        QDir dir(root);
        if (dir.exists() && !dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty()) {
            return true;
        }
    }
    return false;
}

bool Speech::canSoundBetter() const
{
    return m_rhvoiceWithoutVoices || m_engine.isEmpty() || m_engineName == QLatin1String("SAM")
        || m_engineName.startsWith(QLatin1String("eSpeak"));
}

QString Speech::upgradeHint() const
{
    if (m_rhvoiceWithoutVoices) {
        return tr("RHVoice is installed but has no voices — the language package "
                  "does not contain any. Install one:\n"
                  "sudo pacman -S rhvoice-voice-elena\n"
                  "(there are also anna, irina, aleksandr, pavel, artemiy, marianna)");
    }

    if (m_engine.isEmpty()) {
        return tr("No speech synthesis is installed. Install an engine:\n"
                  "sudo pacman -S espeak-ng   — simple, sounds like a robot\n"
                  "sudo pacman -S rhvoice rhvoice-language-russian   — a better voice");
    }
    // SAM knows no Russian at all, and that is not a fault to be fixed but
    // what it is. If it is the only thing installed, say so plainly rather
    // than let someone type Russian into it and hear silence.
    if (m_engineName == QLatin1String("SAM")) {
        return tr("Only SAM is installed, and it speaks English alone.\n"
                  "For Russian and for the other voices install an engine:\n"
                  "sudo pacman -S espeak-ng   — simple, sounds like a robot\n"
                  "sudo pacman -S rhvoice rhvoice-language-russian   — a better voice");
    }
    if (m_engineName.startsWith(QLatin1String("eSpeak"))) {
        return tr("%1 is speaking right now, and it sounds like a robot. A better voice:\n"
                  "sudo pacman -S rhvoice rhvoice-language-russian").arg(m_engineName);
    }
    return tr("Voice: %1").arg(m_engineName);
}

void Speech::cancel()
{
    m_next.clear();
    if (m_process->state() != QProcess::NotRunning) {
        // Killed on purpose. Without the flag the press of "stop" was
        // answered with "espeak-ng crashed".
        m_cancelling = true;
        m_made.clear();
        m_process->kill();
        m_process->waitForFinished(300);
        m_cancelling = false;
    }
}

void Speech::say(const QString &text, bool afterOthers)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        return;
    }
    // The chosen voice and the engine it needs.
    Voice voice;
    for (const Voice &candidate : m_voices) {
        if (candidate.id == m_voiceId) {
            voice = candidate;
            break;
        }
    }

    const QString binary = binaryForVoice(voice);
    if (binary.isEmpty()) {
        Q_EMIT failed(upgradeHint());
        return;
    }

    const QString wanted = QStringLiteral("%1\n%2\n%3").arg(m_voiceId).arg(m_rate).arg(trimmed);
    if (wanted == m_made) {
        if (m_process->state() == QProcess::NotRunning && QFileInfo(m_outputPath).size() > 0) {
            Q_EMIT ready(m_outputPath, trimmed);
            return;
        }
        if (m_process->state() != QProcess::NotRunning) {
            return; // on its way already
        }
    }
    if (afterOthers && m_process->state() != QProcess::NotRunning) {
        if (!m_next.contains(trimmed)) {
            m_next.append(trimmed);
        }
        return;
    }

    // The previous phrase may still be being synthesised. Cut it off: the
    // person has changed their mind and written something new.
    cancel();
    m_made = wanted;

    // The errors name this program, not the best one installed: with espeak
    // present, a SAM that could not start used to be reported as espeak.
    m_speaking = QFileInfo(binary).fileName();

    // A file of its own for every phrase. With one for all of them the next
    // phrase was written over the one that was still being read, and phrases
    // that sound together are made in a row.
    m_phrase = trimmed;
    m_outputPath = m_base + QString::number(m_count++) + QStringLiteral(".wav");
    m_files.append(m_outputPath);
    while (m_files.size() > kKeptFiles) {
        QFile::remove(m_files.takeFirst());
    }

    QStringList args;

    if (voice.engine == QLatin1String("rhvoice")) {
        // RHVoice reads the text from standard input. Its rate is given as
        // a percentage of normal rather than in words per minute.
        args << QStringLiteral("-p") << voice.variant
             << QStringLiteral("-r") << QString::number(m_rate * 100 / 175)
             << QStringLiteral("-o") << m_outputPath;
        m_process->start(binary, args);
        m_process->write(trimmed.toUtf8());
        m_process->closeWriteChannel();
        return;
    }

    if (voice.engine == QLatin1String("sam")) {
        // SAM has its own speed parameter, and it runs the other way: it
        // is a period rather than a tempo, so a larger number means slower
        // speech. Its standard value is 72, and that is what we build
        // around: "Normal" gives exactly that, and the other speeds move
        // away from it in both directions.
        //
        // The previous calculation hit the ceiling of 200 at almost any
        // speed, which is 4.97 seconds per phrase instead of 1.89 — that
        // is where "SAM drags at every speed" came from.
        //
        // The range is deliberately wide. The old 35…110 gave a spread of
        // only 1.4 to 2.2 seconds — the switch worked, but by ear there
        // was hardly any difference. Measuring across the engine's whole
        // range gave 0.64 s at 20 and 4.01 s at 160, and that is what we
        // stretch to.
        const int samSpeed = std::clamp(72 - (m_rate - 135) * 9 / 10, 22, 150);

        args << QStringLiteral("-wav") << m_outputPath
             << QStringLiteral("-speed") << QString::number(samSpeed)
             << QStringLiteral("-pitch") << QString::number(voice.pitch)
             << trimmed;
        m_process->start(binary, args);
        return;
    }

    if (voice.engine == QLatin1String("espeak")) {
        // The language is guessed roughly from the presence of Cyrillic.
        // Precise detection would be overkill here — the phrases are short
        // and written in one language, and a mistake is audible at once and
        // fixed by rewriting.
        const bool cyr = std::any_of(trimmed.begin(), trimmed.end(), [](QChar c) {
            return c.script() == QChar::Script_Cyrillic;
        });
        QString language = cyr ? QStringLiteral("ru") : QStringLiteral("en");
        if (!voice.variant.isEmpty()) {
            language += QLatin1Char('+') + voice.variant;
        }

        args << QStringLiteral("-v") << language
             << QStringLiteral("-s") << QString::number(std::clamp(m_rate + voice.rateShift, 80, 300))
             << QStringLiteral("-p") << QString::number(voice.pitch)
             // The gap between words. In Russian espeak runs words together
             // into mush, and three units of gap buy more intelligibility
             // than another twenty words per minute of slowing down.
             << QStringLiteral("-g") << QStringLiteral("3")
             << QStringLiteral("-w") << m_outputPath
             << trimmed;
        m_process->start(binary, args);
        return;
    }
}

} // namespace sp
