#include "net/Updater.h"

#include "net/Request.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QStandardPaths>
#include <QThreadPool>
#include <QVersionNumber>

#include <algorithm>
#include <csignal>

namespace sp {
namespace {

constexpr const char *kArchive = "https://github.com/Lukider228/pipecast/archive/refs/tags/v%1.tar.gz";
/// The source is two megabytes. What is fifty times that is something else.
constexpr qint64 kMostBytes = 100 * 1024 * 1024;

QUrl archiveOf(const QString &version)
{
    // Only the tests have another place.
    const QString own = qEnvironmentVariable("PIPECAST_UPDATE_SITE");
    return QUrl((own.isEmpty() ? QString::fromLatin1(kArchive) : own + QStringLiteral("/v%1.tar.gz")).arg(version));
}

QString folder()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/pipecast/update");
}

QString sourceOf(const QString &version) { return folder() + QStringLiteral("/pipecast-") + version; }

/// Out of the way at once, and deleted in one's own time: a build is a hundred
/// megabytes in thousands of files, and the next one may want the place already.
void clearAway(const QStringList &names)
{
    static int count = 0;
    QDir here(folder());
    for (const QString &name : names) {
        here.rename(name, QStringLiteral("old-%1-%2").arg(QCoreApplication::applicationPid()).arg(++count));
    }
    // With what a program that ended in the middle has left.
    QThreadPool::globalInstance()->start([here] {
        for (const QFileInfo &old : here.entryInfoList({QStringLiteral("old-*")}, QDir::Files | QDir::Dirs)) {
            old.isDir() ? QDir(old.filePath()).removeRecursively() : QFile::remove(old.filePath());
        }
    });
}

QStringList partsOf(const QString &version)
{
    const QString name = QFileInfo(sourceOf(version)).fileName();
    return {name, name + QStringLiteral(".tar.gz")};
}

} // namespace

Updater::Kind Updater::kindOf(const QString &program)
{
    if (program.startsWith(QLatin1String("/usr/")) && !program.startsWith(QLatin1String("/usr/local/"))) {
        for (const char *tool : {"pacman", "makepkg", "pkexec"}) {
            if (QStandardPaths::findExecutable(QLatin1String(tool)).isEmpty()) {
                return Kind::Unknown;
            }
        }
        return Kind::Package;
    }
    // install.sh leaves its scripts beside the program. One that is started out of
    // the folder it was built in has none, and is nobody's installed copy.
    const QDir bin = QFileInfo(program).dir();
    const bool ours = bin.dirName() == QLatin1String("bin")
                   && QFile::exists(bin.filePath(QStringLiteral("../share/pipecast/scripts/install-virtual-mic.sh")))
                   && QFileInfo(bin.path()).isWritable();
    return ours ? Kind::Own : Kind::Unknown;
}

Updater::Updater(const QString &program, QObject *parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
{
    setProgram(program);
}

void Updater::setProgram(const QString &program)
{
    m_program = program;
    m_kind = kindOf(program);
}

Updater::~Updater()
{
    if (m_reply) {
        m_reply->disconnect(this);
    }
    if (m_process) {
        m_process->disconnect(this);
        // What has begun to be put in its place is let finish: half a program is
        // worse than either of the two.
        if (m_stage != Stage::Installing || !m_process->waitForFinished(15000)) {
            stopProcess();
        }
    }
}

bool Updater::isBusy() const
{
    return m_stage != Stage::Resting && m_stage != Stage::Done && m_stage != Stage::Failed;
}

QString Updater::logPath() { return folder() + QStringLiteral("/log.txt"); }

void Updater::set(Stage stage)
{
    m_stage = stage;
    Q_EMIT changed();
}

void Updater::fail(const QString &trouble)
{
    // What the script has said itself is more exact.
    if (m_trouble.isEmpty()) {
        m_trouble = trouble;
    }
    m_log.close();
    set(Stage::Failed);
}

void Updater::start(const QString &version)
{
    // By its numbers and not as it came: it goes into an address and into the
    // names of files.
    const QVersionNumber number = QVersionNumber::fromString(version);
    if (isBusy() || number.isNull() || m_kind == Kind::Unknown) {
        return;
    }
    m_version = number.toString();
    m_percent = 0;
    m_wanted.clear();
    m_trouble.clear();

    // Tried again, it goes on from where it stopped: a password that was not given
    // is no reason to build it all once more. But not from what an earlier run of
    // the program has left: who knows what that is by now.
    const bool fetched = m_fetched == m_version;
    if (!fetched) {
        m_fetched.clear();
        clearAway(QDir(folder()).entryList({QStringLiteral("pipecast-*")}));
    }
    QDir().mkpath(sourceOf(m_version));
    m_log.close();
    m_log.setFileName(logPath());
    if (!m_log.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        fail(tr("Could not write %1").arg(logPath())); // no room, most likely, and then there is none for a build
        return;
    }
    if (fetched) {
        build();
    } else {
        fetch();
    }
}

void Updater::fetch()
{
    m_archive.setFileName(sourceOf(m_version) + QStringLiteral(".tar.gz"));
    if (!m_archive.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        fail(tr("Could not write %1").arg(m_archive.fileName()));
        return;
    }
    set(Stage::Fetching);
    QNetworkReply *reply = m_network->get(politeRequest(archiveOf(m_version)));
    m_reply = reply;
    connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
        m_archive.write(reply->readAll());
        if (m_archive.size() > kMostBytes) {
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        m_archive.write(reply->readAll());
        const bool whole = m_archive.error() == QFileDevice::NoError && m_archive.flush();
        m_archive.close();
        if (m_stage != Stage::Fetching) {
            return; // called off
        }
        if (reply->error() != QNetworkReply::NoError || !whole) {
            fail(tr("It could not be fetched: %1").arg(whole ? reply->errorString() : m_archive.errorString()));
            return;
        }
        unpack();
    });
}

void Updater::unpack()
{
    set(Stage::Preparing);
    run(QStringLiteral("tar"),
        {QStringLiteral("-xzf"), m_archive.fileName(), QStringLiteral("-C"), sourceOf(m_version),
         QStringLiteral("--strip-components=1")},
        [this](int code) {
            if (code == 0) {
                m_fetched = m_version;
                build();
            } else {
                fail(tr("What has been fetched could not be unpacked"));
            }
        });
}

void Updater::build()
{
    set(Stage::Preparing);
    const QString source = sourceOf(m_version);
    QStringList arguments = {QStringLiteral("-n"), QStringLiteral("10"), QStringLiteral("bash"),
                             source + QStringLiteral("/scripts/update.sh")};
    if (m_kind == Kind::Package) {
        arguments << QStringLiteral("--package");
    } else {
        arguments << QStringLiteral("--own") << QDir::cleanPath(QFileInfo(m_program).path() + QStringLiteral("/.."));
    }
    arguments << QStringLiteral("--version") << m_version
              << QStringLiteral("--archive") << source + QStringLiteral(".tar.gz");
    // Whatever else the computer is doing comes first, a game above all.
    run(QStringLiteral("nice"), arguments, [this](int code) {
        if (code == 0) {
            m_log.close();
            m_fetched.clear();
            clearAway(partsOf(m_version));
            set(Stage::Done);
        } else {
            fail(m_stage == Stage::Password || m_stage == Stage::Installing
                     ? tr("It is built, but could not be put in its place") : tr("The new version could not be built"));
        }
    });
}

void Updater::run(const QString &program, const QStringList &arguments, const std::function<void(int)> &then)
{
    auto *process = new QProcess(this);
    m_process = process;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8")); // the log is read by the script too
    process->setProcessEnvironment(environment);
    process->setProcessChannelMode(QProcess::MergedChannels);
    process->setStandardInputFile(QProcess::nullDevice()); // there is nobody to answer a question
    // A group of its own: called off, all of it has to go, and a build is a crowd.
    process->setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
    connect(process, &QProcess::readyRead, this, &Updater::hear);
    connect(process, &QProcess::finished, this, [this, process, then](int code, QProcess::ExitStatus status) {
        hear();
        process->deleteLater();
        m_process = nullptr;
        then(status == QProcess::NormalExit ? code : 1);
    });
    connect(process, &QProcess::errorOccurred, this, [this, process, then](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) { // the only one after which there is no finished()
            m_log.write(process->errorString().toUtf8() + '\n');
            process->deleteLater();
            m_process = nullptr;
            then(1);
        }
    });
    process->start(program, arguments);
}

void Updater::hear()
{
    while (m_process && m_process->canReadLine()) {
        take(m_process->readLine().trimmed());
    }
}

void Updater::take(const QByteArray &line)
{
    // pacman begins its lines with the same two colons, but with a space after them.
    if (!line.startsWith("::") || line.startsWith(":: ")) {
        m_log.write(line + '\n');
        return;
    }
    QStringList words = QString::fromUtf8(line.mid(2)).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const QString what = words.isEmpty() ? QString() : words.takeFirst();
    if (what == QLatin1String("build")) {
        m_percent = std::clamp(words.value(0).toInt(), 0, 100);
        set(Stage::Building);
    } else if (what == QLatin1String("password")) {
        m_wanted = words.join(QStringLiteral(", "));
        set(Stage::Password);
    } else if (what == QLatin1String("prepare")) {
        set(Stage::Preparing);
    } else if (what == QLatin1String("install")) {
        set(Stage::Installing);
    } else if (what == QLatin1String("missing")) {
        m_trouble = tr("These are missing for the build: %1").arg(words.join(QStringLiteral(", ")));
    } else if (what == QLatin1String("refused")) {
        m_trouble = tr("Without the password nothing has been changed");
    }
    // Another word is one we have not learned yet.
}

void Updater::cancel()
{
    if (!isBusy() || m_stage == Stage::Installing) {
        return;
    }
    m_stage = Stage::Resting; // first, so that whatever ends now knows why
    if (m_reply) {
        m_reply->abort();
    }
    if (m_process) {
        m_process->disconnect(this);
        stopProcess();
        m_process->deleteLater();
        m_process = nullptr;
    }
    m_log.close();
    m_fetched.clear();
    clearAway(partsOf(m_version));
    Q_EMIT changed();
}

void Updater::stopProcess()
{
    if (m_process->state() == QProcess::NotRunning) {
        return;
    }
    const auto group = pid_t(m_process->processId());
    ::kill(-group, SIGTERM);
    if (!m_process->waitForFinished(1500)) {
        ::kill(-group, SIGKILL);
        m_process->waitForFinished(500);
    }
}

} // namespace sp
