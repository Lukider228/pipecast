#include "core/Settings.h"

#include <KConfigGroup>

#include <QDir>
#include <QFile>
#include <QStandardPaths>

#include <algorithm>

namespace sp {
namespace {

constexpr const char *kGroup = "General";

/// The default sounds folder.
const QString kDefaultFolder = QStringLiteral("/data/soundpad");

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

    m_config = KSharedConfig::openConfig(QStringLiteral("pipecastrc"));
}

QString Settings::soundFolder() const
{
    return KConfigGroup(m_config, kGroup).readEntry("SoundFolder", kDefaultFolder);
}

void Settings::setSoundFolder(const QString &path)
{
    if (path == soundFolder()) {
        return;
    }
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("SoundFolder", path);
    m_config->sync();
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
    m_config->sync();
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
    m_config->sync();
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
    m_config->sync();
}

int Settings::memoryBudgetMb() const
{
    return std::max(64, KConfigGroup(m_config, kGroup).readEntry("MemoryBudgetMb", 1024));
}

void Settings::setMemoryBudgetMb(int mb)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("MemoryBudgetMb", std::max(64, mb));
    m_config->sync();
}

bool Settings::monitorEnabled() const
{
    return KConfigGroup(m_config, kGroup).readEntry("MonitorEnabled", true);
}

void Settings::setMonitorEnabled(bool enabled)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("MonitorEnabled", enabled);
    m_config->sync();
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
    m_config->sync();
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
    m_config->sync();
}

QStringList Settings::categoryOrder() const
{
    return KConfigGroup(m_config, kGroup).readEntry("CategoryOrder", QStringList());
}

void Settings::setCategoryOrder(const QStringList &order)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("CategoryOrder", order);
    m_config->sync();
}

QByteArray Settings::windowGeometry() const
{
    return KConfigGroup(m_config, kGroup).readEntry("WindowGeometry", QByteArray());
}

void Settings::setWindowGeometry(const QByteArray &geometry)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("WindowGeometry", geometry);
    m_config->sync();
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
    m_config->sync();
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
    m_config->sync();
}

bool Settings::speechBarOpen() const
{
    return KConfigGroup(m_config, kGroup).readEntry("SpeechBarOpen", false);
}

void Settings::setSpeechBarOpen(bool open)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("SpeechBarOpen", open);
    m_config->sync();
}

QString Settings::speechVoice() const
{
    return KConfigGroup(m_config, kGroup).readEntry("SpeechVoice", QString());
}

void Settings::setSpeechVoice(const QString &id)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("SpeechVoice", id);
    m_config->sync();
}

QStringList Settings::speechHistory() const
{
    return KConfigGroup(m_config, kGroup).readEntry("SpeechHistory", QStringList());
}

void Settings::setSpeechHistory(const QStringList &phrases)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("SpeechHistory", phrases);
    m_config->sync();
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
    m_config->sync();
}

int Settings::catalogVolume() const
{
    return std::clamp(KConfigGroup(m_config, kGroup).readEntry("CatalogVolume", 70), 0, 150);
}

void Settings::setCatalogVolume(int percent)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("CatalogVolume", std::clamp(percent, 0, 150));
    m_config->sync();
}

QString Settings::tileStyle() const
{
    const QString value = KConfigGroup(m_config, kGroup)
                              .readEntry("TileStyle", QStringLiteral("rows"));
    return value == QLatin1String("squares") ? value : QStringLiteral("rows");
}

void Settings::setTileStyle(const QString &style)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("TileStyle", style);
    m_config->sync();
}

QString Settings::colorScheme() const
{
    return KConfigGroup(m_config, kGroup).readEntry("ColorScheme", QStringLiteral("violet"));
}

void Settings::setColorScheme(const QString &id)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("ColorScheme", id);
    m_config->sync();
}

bool Settings::keepInTray() const
{
    return KConfigGroup(m_config, kGroup).readEntry("KeepInTray", true);
}

void Settings::setKeepInTray(bool keep)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("KeepInTray", keep);
    m_config->sync();
}

bool Settings::trayNoticeShown() const
{
    return KConfigGroup(m_config, kGroup).readEntry("TrayNoticeShown", false);
}

void Settings::setTrayNoticeShown(bool shown)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("TrayNoticeShown", shown);
    m_config->sync();
}

QString Settings::language() const
{
    return KConfigGroup(m_config, kGroup).readEntry("Language", QString());
}

void Settings::setLanguage(const QString &code)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("Language", code);
    m_config->sync();
}

bool Settings::numpadNeedsNumLock() const
{
    return KConfigGroup(m_config, kGroup).readEntry("NumpadNeedsNumLock", false);
}

void Settings::setNumpadNeedsNumLock(bool required)
{
    KConfigGroup group(m_config, kGroup);
    group.writeEntry("NumpadNeedsNumLock", required);
    m_config->sync();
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
    m_config->sync();
}

} // namespace sp
