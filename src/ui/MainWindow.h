#pragma once

#include "playback/Player.h"
#include "ui/PlayerBar.h"
#include "ui/Sidebar.h"

#include <QHash>
#include <QMainWindow>
#include <QStringList>
#include <QTimer>

#include <functional>
#include <optional>

class QLabel;
class QVBoxLayout;

namespace sp {

class AirPage;
class AudioEngine;
class BroadcastRouter;
class CatalogPage;
class CoverCache;
class Choice;
class DecodeManager;
class Glow;
class HazardTape;
class HotkeyClient;
class KeyPrompt;
class KeyService;
class MasterVolume;
class PageStack;
class PicturePicker;
class PipeWireGraph;
class SearchField;
class Settings;
class SettingsPage;
class Sound;
class SoundGrid;
class SoundLibrary;
class SoundPanel;
class Speech;
class SpeechPage;
class Timeline;
class Toast;
class TrayIcon;
class UpdateChecker;
class Updater;
class VirtualMic;
class WaveCache;
class Welcome;

/// The main window: the places on the left, the open one beside them, and
/// under both the timeline with what is playing.
///
/// It introduces the parts to one another and holds no sound of its own: what
/// plays is the Player's business, what there is to play the SoundLibrary's.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow(Settings *settings, SoundLibrary *library, AudioEngine *engine,
               DecodeManager *decoder, VirtualMic *virtualMic, PipeWireGraph *graph,
               QWidget *parent = nullptr);
    ~MainWindow() override;

    /// Bring the window up, wherever it is: in the tray, minimised, or behind
    /// others.
    void reveal();
    /// Started together with the session: there is no window, and nothing is said
    /// unless something is wrong.
    void startInTray();
    /// End the program, as opposed to closing the window.
    void quit();
    /// What the event loop ends with when the program is to begin anew, as the
    /// version that lies in its place by then.
    static constexpr int kRestart = 1000;
    /// It has just done so.
    void sayUpdated();

    void openPlace(Place place);
    Player *player() const { return m_player; }

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private Q_SLOTS:
    void onShortcutActivated(const QString &id);
    void onVirtualMicStatusChanged();
    void onLibraryChanged();
    void onPathsMoved(const QHash<QString, QString> &moved);

private:
    // --- putting it together ---
    void buildUi();
    void connectParts();
    void connectPanel();
    void connectTimeline();
    void connectCatalog();
    void restoreState();
    void registerShortcuts();
    void buildTray();
    void arrange();
    void placeVolume();
    /// The messages stand clear of whatever is at the foot of the window.
    void placeToast();
    /// The first steps, over everything else.
    void showWelcome();
    void endWelcome(bool whole);

    // --- the library ---
    void refreshCategories();
    void refreshGrid(bool fresh = false);
    QString folderOf(const QString &category) const;
    int  hueOf(const QString &category) const;
    void assignHues();
    /// Whether any of them has become a sound here.
    bool importFiles(const QStringList &files, const QString &category);
    /// Ask for files on the disk and add them.
    bool chooseFiles();
    // By value, all of them: they are called with m_selected, and that is
    // cleared or changed before they are done. "Undo" after the Delete key did
    // not know any more what to put back.
    bool moveSoundTo(QString path, const QString &category, std::optional<int> order = {});
    void renameSound(QString path, const QString &name);
    void removeSound(QString path);
    void changeSound(QString path, const std::function<void(Sound &)> &change);
    void setGain(QString path, int percent);
    QString pictureOf(const Sound &sound) const;
    void showPicture(const QString &path);
    void setPicture(QString path, const QString &file);
    void clearPicture(QString path);
    /// Chosen by hand once and not needed by any sound any more.
    void letPictureGo(const QString &file);
    void choosePicture(QString path);
    void pictureFromDisk(QString path);
    bool takePicture(QString path, const QString &file);
    QString pictureTargetAt(const QPoint &at) const;
    void showFile(QString path);
    void listenAlone(QString path);
    /// Wherever the name of the selected sound can be written over.
    void renameHere();
    void welcomeNewcomers();
    void levelNewcomers();

    // --- what is in the timeline ---
    /// Select a sound: it goes into the timeline, and nothing is heard.
    void select(QString path);
    /// Decide what the timeline shows: a phrase or a preview while there is
    /// one, otherwise the selected sound.
    void refreshShown();
    void fillTimeline();
    void refreshBar();
    void refreshPanel();
    void playShown();
    void showSaying();
    void followPlayer();

    // --- menus, keys, messages ---
    /// At this point, or, for the button in the bar, ending at it.
    void openSoundMenu(QString path, const QPoint &globalPos, bool above = false);
    void openMarkMenu(int index, const QPoint &globalPos);
    void askForKeyOf(const QString &path);
    /// For any action, which is called so.
    void askForKey(const QString &action, const QString &name);
    void stopAskingForKey();
    QString keyOf(const QString &path) const;
    void applyKeys();
    void chooseTheme(const QString &id, const QPoint &from);
    void showLook();
    void showColours();
    /// The title bar, the task bar, the tray.
    void tellDesktop();
    void setOverdrive(bool on);
    QList<QWidget *> moving() const;
    void lightLamps();
    /// How loud it is just now, for what the window does under the overdrive.
    void burn(qreal level);
    void stopBurning();
    void checkForUpdates();
    void connectUpdates();
    void showUpdate();
    void restart();
    void updateWatching();
    void followFrames();

    Settings      *m_settings   = nullptr;
    SoundLibrary  *m_library    = nullptr;
    AudioEngine   *m_engine     = nullptr;
    DecodeManager *m_decoder    = nullptr;
    VirtualMic    *m_virtualMic = nullptr;
    PipeWireGraph *m_graph      = nullptr;

    Player          *m_player  = nullptr;
    WaveCache       *m_waves   = nullptr;
    CoverCache      *m_covers  = nullptr;
    Speech          *m_speech  = nullptr;
    BroadcastRouter *m_router  = nullptr;
    /// Global keys. There is one mechanism: our own pipecast-hotkeyd service.
    /// The xdg portal takes the key for itself, which makes typing with it
    /// impossible, and individual sounds cannot be bound through it.
    HotkeyClient    *m_hotkeys = nullptr;
    KeyService      *m_keyService = nullptr;
    TrayIcon        *m_tray    = nullptr;
    UpdateChecker   *m_updates = nullptr;
    Updater         *m_updater = nullptr;

    QWidget      *m_trouble = nullptr;
    QLabel       *m_troubleText = nullptr;
    Sidebar      *m_sidebar = nullptr;
    MasterVolume *m_volume = nullptr;
    /// Stands in for the sidebar when the window is too narrow for both.
    QWidget      *m_placesRow = nullptr;
    QVBoxLayout  *m_placesLayout = nullptr;
    Choice       *m_places = nullptr;
    PageStack    *m_screens = nullptr;
    QWidget      *m_main = nullptr;
    HazardTape   *m_tape = nullptr;
    Glow         *m_glow[2] = {};
    PageStack    *m_pages = nullptr;
    QWidget      *m_soundsPage = nullptr;
    SearchField  *m_search = nullptr;
    Button       *m_add = nullptr;
    SoundGrid    *m_grid = nullptr;
    SoundPanel   *m_panel = nullptr;
    CatalogPage  *m_catalog = nullptr;
    SpeechPage   *m_speechPage = nullptr;
    AirPage      *m_airPage = nullptr;
    SettingsPage *m_settingsPage = nullptr;
    Timeline     *m_timeline = nullptr;
    PlayerBar    *m_bar = nullptr;
    KeyPrompt    *m_prompt = nullptr;
    PicturePicker *m_picker = nullptr;
    Toast        *m_toast = nullptr;
    Welcome      *m_welcome = nullptr; ///< only while it is there to be seen

    /// By path, here and below. An index means a different sound after every
    /// rescan, and a rescan happens whenever anything changes in the folder.
    QString m_selected;

    /// Something in the timeline that is not from the library.
    struct Guest {
        PlayerBar::Source source = PlayerBar::Source::Nothing;
        QString      file;
        QString      title;
        AudioDataPtr data;
    };
    Guest   m_guest;
    /// What the timeline was last told to show, so that it is not told again.
    QString m_inTimeline;
    quint64 m_seenTurn = 0;
    /// Where to go back to from the settings.
    Place m_cameFrom = Place::Sounds;
    /// The arrows have been used since the last letter of the search.
    bool m_stepped = false;

    /// The action that is waiting for a key to be pressed, and what it is called.
    QString m_wantsKey;
    QString m_wantsName;
    /// Sounds that have just arrived and are to be levelled once measured.
    QStringList m_toLevel;
    QHash<QString, int> m_hues;
    /// The theme that has been chosen, and where; the one that is shown may
    /// still be on its way.
    QString m_theme;
    QPoint  m_themeFrom;
    QTimer  m_lookRest;
    QTimer  m_desktopRest;
    bool    m_desktopLate = false;
    /// The window is closing for good rather than into the tray.
    bool m_quitting = false;
};

} // namespace sp
