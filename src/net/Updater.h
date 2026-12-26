#pragma once

#include <QFile>
#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QProcess;

namespace sp {

/// Puts a newer version in the place of this one.
///
/// It fetches the source of the release and starts scripts/update.sh out of it:
/// the new version knows best how it is built and where its parts belong. All they
/// say to one another is a handful of words, listed in that script. They must stay
/// as they are: it is an old version that says them, and nobody knows how old.
///
/// Only when a person asks for it, and nothing is touched before all is built.
class Updater : public QObject {
    Q_OBJECT

public:
    /// Who has put this copy here, and so how another one comes into its place.
    enum class Kind {
        Own,     ///< scripts/install.sh, into a folder of the user's
        Package, ///< pacman: it is handed a package, and its records stay true
        Unknown, ///< all we can do is to tell that there is a new version
    };
    static Kind kindOf(const QString &program);

    enum class Stage { Resting, Fetching, Preparing, Building, Password, Installing, Done, Failed };

    /// `program`: the copy that is to be replaced.
    explicit Updater(const QString &program, QObject *parent = nullptr);
    ~Updater() override;
    void setProgram(const QString &program);

    void start(const QString &version);
    void cancel();

    Kind    kind() const { return m_kind; }
    Stage   stage() const { return m_stage; }
    bool    isBusy() const;
    QString version() const { return m_version; }
    /// How much of it is built, in hundredths.
    int     percent() const { return m_percent; }
    /// What the password is wanted for, if not for the program itself.
    QString wanted() const { return m_wanted; }
    /// What has gone wrong, for a person.
    QString trouble() const { return m_trouble; }
    /// Everything the build has said.
    static QString logPath();

Q_SIGNALS:
    void changed();

private:
    void set(Stage stage);
    void fail(const QString &trouble);
    void fetch();
    void unpack();
    void build();
    void run(const QString &program, const QStringList &arguments, const std::function<void(int)> &then);
    void hear();
    void take(const QByteArray &line);
    void stopProcess();

    QString m_program;
    Kind    m_kind = Kind::Unknown;
    Stage   m_stage = Stage::Resting;
    QString m_version;
    QString m_fetched; ///< the version whose source lies ready
    int     m_percent = 0;
    QString m_wanted;
    QString m_trouble;

    QNetworkAccessManager  *m_network = nullptr;
    QPointer<QNetworkReply> m_reply;
    QPointer<QProcess>      m_process;
    QFile                   m_archive;
    QFile                   m_log;
};

} // namespace sp
