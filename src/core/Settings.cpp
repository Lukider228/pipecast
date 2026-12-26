#include "core/Settings.h"

#include <KConfigGroup>

#include <QFileInfo>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <kconfig_version.h>

#include <algorithm>

namespace sp {
namespace {

constexpr const char *kGroup = "General";

/// Where the sounds are until somebody has said where.
QString defaultFolder()
{
    // The folder this program was written around. Whoever has it has never been
    // asked about it, and must not find an empty window after an update;
    // everybody else gets a folder of their own among their music.
    const QString first = QStringLiteral("/data/soundpad");
    if (QFileInfo(first).isDir()) {
        return first;
    }
    const QString music = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    return (music.isEmpty() ? QDir::homePath() : music) + QStringLiteral("/Pipecast");
}

float clampVolume(float v)
{
    return std::clamp(v, 0.0f, 2.0f);
}

} // namespace

Settings::Settings(QObject *parent)
    : QObject(parent)
{
    // Carrying the settings over from the old name. The program used to
    // be called Soundpad, and losing cue points, tile order and volumes to
    // a rename would be outrageous.
    const QString configDir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    const QString oldRc = configDir + QStringLiteral("/soundpadrc");
    const QString newRc = configDir + QStringLiteral("/pipecastrc");
    if (!QFile::exists(newRc) && QFile::exists(oldRc)) {
        QFile::copy(oldRc, newRc);
    }

    const QString oldData = configDir + QStringLiteral("/soundpad/sounds.json");
    const QString newData = configDir + QStringLiteral("/pipecast/sounds.json");
    if (!QFile::exists(newData) && QFile::exists(oldData)) {
        QDir().mkpath(configDir + QStringLiteral("/pipecast"));
        QFile::copy(oldData, newData);
    }

    // Asked now: a moment later it will be there in any case. And the file is asked
    // about, not what is in it: Plasma puts its own settings into those of every
    // program, and there is always something in them.
    m_newcomer = !QFile::exists(newRc);
    m_config = KSharedConfig::openConfig(QStringLiteral("pipecastrc"));

    m_storeTimer.setSingleShot(true);
    m_storeTimer.setInterval(300);
    connect(&m_storeTimer, &QTimer::timeout, this, &Settings::storeNow);
}

Settings::~Settings()
{
    if (m_storeTimer.isActive()) {
        storeNow();
    }
}

void Settings::store() { m_storeTimer.start(); }

void Settings::storeNow()
{
#if KCONFIG_VERSION >= QT_VERSION_CHECK(6, 33, 0)
    m_config->syncNow();
#else
    m_config->sync();
#endif
}

QString Settings::soundFolder() const
{
    return KConfigGroup(m_config, kGroup).readEntry("SoundFolder", defaultFolder());
}

bool Settings::hasSoundFolder() const
{
    return KConfigGroup(m_config, kGroup).hasKey("SoundFolder");
}

void Settings::setSoundFolder(const QString &path)
{
    if (path == soundFolder()) {
        return;
    }
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("SoundFolder", path);
    store();
    Q_EMIT soundFolderChanged();
}

float Settings::micVolume() const
{
    return clampVolume(KConfigGroup(m_config, kGroup).readEntry("MicVolume", 1.0));
}

void Settings::setMicVolume(float value)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("MicVolume", static_cast<double>(clampVolume(value)));
    store();
    Q_EMIT volumesChanged();
}

float Settings::monitorVolume() const
{
    return clampVolume(KConfigGroup(m_config, kGroup).readEntry("MonitorVolume", 1.0));
}

void Settings::setMonitorVolume(float value)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("MonitorVolume", static_cast<double>(clampVolume(value)));
    store();
    Q_EMIT volumesChanged();
}

bool Settings::volumesLinked() const
{
    return KConfigGroup(m_config, kGroup).readEntry("VolumesLinked", true);
}

void Settings::setVolumesLinked(bool linked)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("VolumesLinked", linked);
    store();
}

int Settings::memoryBudgetMb() const
{
    return std::max(64, KConfigGroup(m_config, kGroup).readEntry("MemoryBudgetMb", 128));
}

void Settings::setMemoryBudgetMb(int mb)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("MemoryBudgetMb", std::max(64, mb));
    store();
}

bool Settings::monitorEnabled() const
{
    return KConfigGroup(m_config, kGroup).readEntry("MonitorEnabled", true);
}

void Settings::setMonitorEnabled(bool enabled)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("MonitorEnabled", enabled);
    store();
    Q_EMIT volumesChanged();
}

bool Settings::singleSoundMode() const
{
    return KConfigGroup(m_config, kGroup).readEntry("SingleSoundMode", false);
}

void Settings::setSingleSoundMode(bool enabled)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("SingleSoundMode", enabled);
    store();
}

QString Settings::lastCategory() const
{
    return KConfigGroup(m_config, kGroup).readEntry("LastCategory", QString());
}

bool Settings::hasLastCategory() const
{
    // An empty string is a valid choice ("All"), so "was anything chosen
    // at all" has to be asked of the config separately.
    return KConfigGroup(m_config, kGroup).hasKey("LastCategory");
}

void Settings::setLastCategory(const QString &category)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("LastCategory", category);
    store();
}

QStringList Settings::categoryOrder() const
{
    return KConfigGroup(m_config, kGroup).readEntry("CategoryOrder", QStringList());
}

void Settings::setCategoryOrder(const QStringList &order)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("CategoryOrder", order);
    store();
}

QByteArray Settings::windowGeometry() const
{
    return KConfigGroup(m_config, kGroup).readEntry("WindowGeometry", QByteArray());
}

void Settings::setWindowGeometry(const QByteArray &geometry)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("WindowGeometry", geometry);
    store();
}

int Settings::broadcastLevel() const
{
    // 100 % was chosen by ear: at that level the other end hears exactly
    // what you do. Quieter, and it falls short of the microphone's
    // activation threshold; louder, and it overloads.
    return std::clamp(KConfigGroup(m_config, kGroup).readEntry("BroadcastLevel", 100),
                      0, 150);
}

void Settings::setBroadcastLevel(int percent)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("BroadcastLevel", std::clamp(percent, 0, 150));
    store();
}

int Settings::speechRate() const
{
    // 135 was chosen by ear: Russian becomes intelligible while the robot
    // stays a robot — half the point is in that.
    return std::clamp(KConfigGroup(m_config, kGroup).readEntry("SpeechRate", 135), 80, 260);
}

void Settings::setSpeechRate(int wordsPerMinute)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("SpeechRate", std::clamp(wordsPerMinute, 80, 260));
    store();
}

QString Settings::speechVoice() const
{
    return KConfigGroup(m_config, kGroup).readEntry("SpeechVoice", QString());
}

void Settings::setSpeechVoice(const QString &id)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("SpeechVoice", id);
    store();
}

QStringList Settings::speechHistory() const
{
    return KConfigGroup(m_config, kGroup).readEntry("SpeechHistory", QStringList());
}

void Settings::setSpeechHistory(const QStringList &phrases)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("SpeechHistory", phrases);
    store();
}

QStringList Settings::broadcastAllowed() const
{
    // Empty by default: while nothing is allowed, nothing goes on the
    // air. Switch on what you need once and it is remembered.
    return KConfigGroup(m_config, kGroup).readEntry("BroadcastAllowed", QStringList());
}

void Settings::setBroadcastAllowed(const QStringList &apps)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("BroadcastAllowed", apps);
    store();
}

int Settings::catalogVolume() const
{
    return std::clamp(KConfigGroup(m_config, kGroup).readEntry("CatalogVolume", 70), 0, 150);
}

void Settings::setCatalogVolume(int percent)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("CatalogVolume", std::clamp(percent, 0, 150));
    store();
}

QString Settings::soundView() const
{
    const QString value = KConfigGroup(m_config, kGroup)
                              .readEntry("SoundView", QStringLiteral("tiles"));
    return value == QLatin1String("rows") ? value : QStringLiteral("tiles");
}

void Settings::setSoundView(const QString &view)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("SoundView", view);
    store();
}

QString Settings::theme() const
{
    return KConfigGroup(m_config, kGroup).readEntry("Theme", QString());
}

QString Settings::accent() const
{
    return KConfigGroup(m_config, kGroup).readEntry("Accent", QString());
}

void Settings::setAccent(const QString &color)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("Accent", color);
    store();
}

QString Settings::iconColour() const
{
    return KConfigGroup(m_config, kGroup).readEntry("IconColour", QString());
}

void Settings::setIconColour(const QString &color)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("IconColour", color);
    store();
}

void Settings::setTheme(const QString &id)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("Theme", id);
    store();
}

bool Settings::levelNewSounds() const
{
    return KConfigGroup(m_config, kGroup).readEntry("LevelNewSounds", true);
}

void Settings::setLevelNewSounds(bool on)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("LevelNewSounds", on);
    store();
}

QHash<QString, int> Settings::categoryHues() const
{
    const KConfigGroup group(m_config, "CategoryHues");
    QHash<QString, int> result;
    for (const QString &category : group.keyList()) {
        result.insert(category, group.readEntry(category, 0));
    }
    return result;
}

void Settings::setCategoryHues(const QHash<QString, int> &hues)
{
    m_config->deleteGroup("CategoryHues");
    KConfigGroup group(m_config, "CategoryHues");
    for (auto it = hues.constBegin(); it != hues.constEnd(); ++it) {
        group.writeEntry(it.key(), it.value());
    }
    store();
}

bool Settings::keepInTray() const
{
    return KConfigGroup(m_config, kGroup).readEntry("KeepInTray", true);
}

void Settings::setKeepInTray(bool keep)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("KeepInTray", keep);
    store();
}

bool Settings::trayNoticeShown() const
{
    return KConfigGroup(m_config, kGroup).readEntry("TrayNoticeShown", false);
}

void Settings::setTrayNoticeShown(bool shown)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("TrayNoticeShown", shown);
    store();
}

bool Settings::isWelcomed() const
{
    return KConfigGroup(m_config, kGroup).readEntry("Welcomed", !m_newcomer);
}

void Settings::setWelcomed(bool done)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("Welcomed", done);
    store();
}

QString Settings::language() const
{
    return KConfigGroup(m_config, kGroup).readEntry("Language", QString());
}

void Settings::setLanguage(const QString &code)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("Language", code);
    store();
}

bool Settings::numpadNeedsNumLock() const
{
    return KConfigGroup(m_config, kGroup).readEntry("NumpadNeedsNumLock", false);
}

void Settings::setNumpadNeedsNumLock(bool required)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("NumpadNeedsNumLock", required);
    store();
}

QHash<QString, QString> Settings::hotkeyBindings() const
{
    // A group of its own rather than one line holding a list: sound names
    // go into the action id, and sooner or later one of them will contain
    // the separator. Let every binding be its own key.
    const KConfigGroup group(m_config, "Hotkeys");

    QHash<QString, QString> result;
    for (const QString &key : group.keyList()) {
        const QString combo = group.readEntry(key, QString());
        if (!combo.isEmpty()) {
            result.insert(key, combo);
        }
    }
    return result;
}

void Settings::setHotkeyBindings(const QHash<QString, QString> &bindings)
{
    m_config->deleteGroup("Hotkeys");

    KConfigGroup group(m_config, "Hotkeys");
    for (auto it = bindings.constBegin(); it != bindings.constEnd(); ++it) {
        if (!it.value().isEmpty()) {
            group.writeEntry(it.key(), it.value());
        }
    }
    store();
    Q_EMIT hotkeysChanged();
}

QString Settings::bindKey(const QString &actionId, const QString &combo)
{
    QHash<QString, QString> bindings = hotkeyBindings();
    QString before;
    if (combo.isEmpty()) {
        bindings.remove(actionId);
    } else {
        for (auto it = bindings.begin(); it != bindings.end();) {
            if (it.value() == combo && it.key() != actionId) {
                before = it.key();
                it = bindings.erase(it);
            } else {
                ++it;
            }
        }
        bindings.insert(actionId, combo);
    }
    setHotkeyBindings(bindings);
    return before;
}

} // namespace sp
