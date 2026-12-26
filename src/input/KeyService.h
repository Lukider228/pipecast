#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

class QProcess;

namespace sp {

/// Puts the key service in its place. It reads the keyboard and therefore runs as
/// root, so the system asks for the password, in a window of its own.
///
/// This used to be a line to be typed into a terminal, beginning with "sudo ./",
/// for people who had long closed the folder it speaks of.
class KeyService : public QObject {
    Q_OBJECT

public:
    explicit KeyService(QObject *parent = nullptr);
    ~KeyService() override;

    /// Everything that is needed lies ready. If not, all that is left is the line
    /// for the terminal, HotkeyClient::installCommand().
    bool canInstall() const { return !command().isEmpty(); }
    void install();
    bool isBusy() const { return !m_process.isNull(); }
    /// Why it has come to nothing, for a person. Empty while it has not.
    QString trouble() const { return m_trouble; }

Q_SIGNALS:
    void changed();

private:
    static QStringList command();

    QPointer<QProcess> m_process;
    QString            m_trouble;
};

} // namespace sp
