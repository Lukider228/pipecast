#include "audio/Speech.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>

#include <algorithm>

namespace sp {

Speech::Speech(QObject *parent)
    : QObject(parent)
{
    detectEngine();

    // В рантайм-каталоге пользователя, а не в общей /tmp, и с номером
    // процесса в имени. Постоянное имя в общей папке означало, что две
    // копии дерутся за один файл, а посторонний может подложить туда
    // свой — и Pipecast произнесёт его в микрофон.
    QString base = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (base.isEmpty()) {
        base = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    }
    QDir().mkpath(base);
    m_outputPath = QDir(base).filePath(
        QStringLiteral("pipecast-speech-%1.wav").arg(QCoreApplication::applicationPid()));

    buildVoiceList();
    if (!m_voices.isEmpty()) {
        m_voiceId = m_voices.first().id;
    }

    m_process = new QProcess(this);
    // Сообщение должно называть причину, а не разводить руками:
    // «не справился» не даёт ни одной зацепки ни мне, ни человеку.
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        const QString stderrText =
            QString::fromUtf8(m_process->readAllStandardError()).trimmed();

        if (status == QProcess::CrashExit) {
            Q_EMIT failed(tr("%1 упал. %2").arg(m_engineName, stderrText));
            return;
        }
        if (code != 0) {
            Q_EMIT failed(tr("%1 завершился с кодом %2. %3")
                              .arg(m_engineName).arg(code).arg(stderrText));
            return;
        }
        if (!QFile::exists(m_outputPath)) {
            Q_EMIT failed(tr("%1 отработал, но файл %2 не появился.")
                              .arg(m_engineName, m_outputPath));
            return;
        }
        Q_EMIT ready(m_outputPath);
    });

    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            Q_EMIT failed(tr("Не удалось запустить %1 (%2).").arg(m_engineName, m_engine));
        }
    });
}

Speech::~Speech()
{
    QFile::remove(m_outputPath);
}

void Speech::buildVoiceList()
{
    m_voices.clear();

    if (!QStandardPaths::findExecutable(QStringLiteral("espeak-ng")).isEmpty()
        || !QStandardPaths::findExecutable(QStringLiteral("espeak")).isEmpty()) {

        // Характеры собраны из вариантов espeak. Это не записи настоящих
        // голосов, а подобранные параметры синтезатора — узнаваемо, но
        // не выдаётся за оригинал.
        m_voices.append({QStringLiteral("hawking"), tr("Стивен Хокинг"),
                         QStringLiteral("espeak"), QString(), 40, -10});

    }

    // SAM — Software Automatic Mouth, 1982 год, тот самый хриплый
    // посимвольный синтезатор с Commodore 64. Комьюнити считает его
    // голосом V1 из ULTRAKILL.
    //
    // Английский он знает, русского не знает вовсе — в этом его суть,
    // а не недоделка: движок родом из времён, когда кириллицы в таких
    // программах не бывало.
    if (!QStandardPaths::findExecutable(QStringLiteral("sam")).isEmpty()) {
        m_voices.append({QStringLiteral("sam"), tr("SAM (V1, только английский)"),
                         QStringLiteral("sam"), QString(), 64, 72, 0.26f});
    }

    // Голоса RHVoice, если установлены — они звучат по-человечески.
    for (const QString &root : {QStringLiteral("/usr/share/RHVoice/voices"),
                                QStringLiteral("/usr/local/share/RHVoice/voices")}) {
        QDir dir(root);
        for (const QString &name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            m_voices.append({QStringLiteral("rhvoice:") + name,
                             tr("%1 (живой голос)").arg(name),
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

void Speech::detectEngine()
{
    // От лучшего к худшему. RHVoice и piper звучат по-человечески,
    // espeak-ng — робот, но он есть почти везде и не требует установки.
    struct Candidate {
        const char *binary;
        const char *name;
    };
    static const Candidate candidates[] = {
        {"piper",        "Piper"},
        {"RHVoice-test", "RHVoice"},
        {"espeak-ng",    "eSpeak NG"},
        {"espeak",       "eSpeak"},
    };

    for (const auto &candidate : candidates) {
        const QString path = QStandardPaths::findExecutable(QLatin1String(candidate.binary));
        if (path.isEmpty()) {
            continue;
        }

        // RHVoice без установленных голосов завершается с кодом 0 и не
        // создаёт файл — то есть выглядит рабочим, а на деле молчит.
        // Пакет с языком голосов не содержит, они ставятся отдельно.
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
    // Голоса лежат каталогами; пустая или отсутствующая папка означает,
    // что синтезировать нечем.
    for (const QString &root : {QStringLiteral("/usr/share/RHVoice/voices"),
                                QStringLiteral("/usr/local/share/RHVoice/voices")}) {
        QDir dir(root);
        if (dir.exists() && !dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty()) {
            return true;
        }
    }
    return false;
}

QString Speech::upgradeHint() const
{
    if (m_rhvoiceWithoutVoices) {
        return tr("RHVoice установлен, но без голосов — пакет с языком их не "
                  "содержит. Поставь любой:\n"
                  "sudo pacman -S rhvoice-voice-elena\n"
                  "(ещё есть anna, irina, aleksandr, pavel, artemiy, marianna)");
    }

    if (m_engine.isEmpty()) {
        return tr("Синтез речи не установлен. Поставь любой движок:\n"
                  "sudo pacman -S espeak-ng   — простой, звучит роботом\n"
                  "sudo pacman -S rhvoice rhvoice-language-russian   — голос получше");
    }
    if (m_engineName.startsWith(QLatin1String("eSpeak"))) {
        return tr("Сейчас говорит %1 — он звучит роботом. Голос получше:\n"
                  "sudo pacman -S rhvoice rhvoice-language-russian").arg(m_engineName);
    }
    return tr("Голос: %1").arg(m_engineName);
}

void Speech::cancel()
{
    if (m_process->state() != QProcess::NotRunning) {
        m_process->kill();
        m_process->waitForFinished(300);
    }
}

void Speech::say(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        return;
    }
    if (m_engine.isEmpty()) {
        Q_EMIT failed(upgradeHint());
        return;
    }
    if (m_process->state() != QProcess::NotRunning) {
        // Прошлая фраза ещё синтезируется. Обрываем её: человек уже
        // передумал и написал новое.
        m_process->kill();
        m_process->waitForFinished(300);
    }

    QFile::remove(m_outputPath);

    // Ищем выбранный голос.
    Voice voice;
    for (const Voice &candidate : m_voices) {
        if (candidate.id == m_voiceId) {
            voice = candidate;
            break;
        }
    }

    QStringList args;

    if (voice.engine == QLatin1String("rhvoice")) {
        const QString binary = QStandardPaths::findExecutable(QStringLiteral("RHVoice-test"));
        args << QStringLiteral("-p") << voice.variant
             << QStringLiteral("-r") << QString::number(m_rate * 100 / 175)
             << QStringLiteral("-o") << m_outputPath;
        m_process->start(binary, args);
        m_process->write(trimmed.toUtf8());
        m_process->closeWriteChannel();
        return;
    }

    if (voice.engine == QLatin1String("sam")) {
        // У SAM свой параметр скорости, и он обратный: это период, а не
        // темп, поэтому большее число означает более медленную речь.
        // Штатное значение — 72, и от него мы и пляшем: «Обычно» даёт
        // ровно его, остальные скорости отходят в стороны.
        //
        // Прошлый расчёт упирался в потолок 200 почти на любой скорости,
        // а это 4.97 секунды на фразу вместо 1.89 — отсюда и бралось
        // «SAM тянет на любой скорости».
        //
        // Диапазон широкий намеренно. Прежние 35…110 давали разброс
        // всего от 1.4 до 2.2 секунды — переключатель работал, но на
        // слух разницы почти не было. Замер по всему диапазону движка
        // показал 0.64 с на 20 и 4.01 с на 160, туда и растягиваем.
        const int samSpeed = std::clamp(72 - (m_rate - 135) * 9 / 10, 22, 150);

        args << QStringLiteral("-wav") << m_outputPath
             << QStringLiteral("-speed") << QString::number(samSpeed)
             << QStringLiteral("-pitch") << QString::number(voice.pitch)
             << trimmed;
        m_process->start(QStandardPaths::findExecutable(QStringLiteral("sam")), args);
        return;
    }

    if (voice.engine == QLatin1String("espeak")) {
        const bool cyr = std::any_of(trimmed.begin(), trimmed.end(), [](QChar c) {
            return c.script() == QChar::Script_Cyrillic;
        });
        QString language = cyr ? QStringLiteral("ru") : QStringLiteral("en");
        if (!voice.variant.isEmpty()) {
            language += QLatin1Char('+') + voice.variant;
        }

        const QString binary = QStandardPaths::findExecutable(QStringLiteral("espeak-ng"));
        args << QStringLiteral("-v") << language
             << QStringLiteral("-s") << QString::number(std::clamp(m_rate + voice.rateShift, 80, 300))
             << QStringLiteral("-p") << QString::number(voice.pitch)
             << QStringLiteral("-g") << QStringLiteral("3")
             << QStringLiteral("-w") << m_outputPath
             << trimmed;
        m_process->start(binary.isEmpty() ? m_engine : binary, args);
        return;
    }

    if (m_engineName == QLatin1String("RHVoice")) {
        // RHVoice читает текст со стандартного ввода. Скорость у него
        // задаётся в процентах от обычной, а не в словах в минуту.
        args << QStringLiteral("-r") << QString::number(m_rate * 100 / 175)
             << QStringLiteral("-o") << m_outputPath;
        m_process->start(m_engine, args);
        m_process->write(trimmed.toUtf8());
        m_process->closeWriteChannel();
        return;
    }

    if (m_engineName == QLatin1String("Piper")) {
        args << QStringLiteral("--output_file") << m_outputPath;
        m_process->start(m_engine, args);
        m_process->write(trimmed.toUtf8());
        m_process->closeWriteChannel();
        return;
    }

    // eSpeak: язык определяем грубо по наличию кириллицы. Точное
    // определение здесь избыточно — фразы короткие и пишутся на одном
    // языке, а ошибка слышна сразу и правится переписыванием.
    const bool cyrillic = std::any_of(trimmed.begin(), trimmed.end(), [](QChar c) {
        return c.script() == QChar::Script_Cyrillic;
    });

    args << QStringLiteral("-v") << (cyrillic ? QStringLiteral("ru") : QStringLiteral("en"))
         << QStringLiteral("-s") << QString::number(m_rate)
         // Пауза между словами. На русском espeak слипает слова в кашу,
         // и три единицы паузы дают больше разборчивости, чем ещё
         // двадцать слов в минуту замедления.
         << QStringLiteral("-g") << QStringLiteral("3")
         << QStringLiteral("-w") << m_outputPath
         << trimmed;
    m_process->start(m_engine, args);
}

} // namespace sp
