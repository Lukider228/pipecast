#pragma once

#include "audio/AudioData.h"

#include <QHash>
#include <QList>
#include <QMainWindow>
#include <QStringList>

class QLabel;
class QLineEdit;
class QTimer;
class QToolButton;
class QSlider;
class QStackedWidget;

namespace sp {

class AudioEngine;
class BroadcastPage;
class BroadcastRouter;
class CatalogWindow;
class CategoryBar;
class DecodeManager;
class HotkeyClient;
class PipeWireGraph;
class Settings;
class Sound;
class Speech;
class TrayIcon;
class UpdateChecker;
class SoundGrid;
class SoundLibrary;
class VirtualMic;
class VolumePanel;
class WaveformWidget;

/// The main window.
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
    /// End the program, as opposed to closing the window.
    void quit();

protected:
    /// Catches the arrows in the speech bar: QLineEdit itself knows
    /// nothing about the history.
    bool eventFilter(QObject *watched, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private Q_SLOTS:
    void playSelected();
    void stopAll();
    void togglePause();

    void onTick();
    void onShortcutActivated(const QString &id);
    void onVirtualMicStatusChanged();

    void setEditMode(bool on);
    void renameSound(const QString &path);
    void speakTyped();
    void moveSoundToCategory(const QString &path);
    void onPathsMoved(const QHash<QString, QString> &moved);
    void onLibraryChanged();

    void createCategory();
    void onCategoryRenameRequested(const QString &category);
    void onCategoryMoveRequested(const QString &category, int delta);

    void onScrubbed(qint64 positionMs, bool finished);
    void onCueActivated(int cueIndex);
    void onCueAddRequested(qint64 positionMs);
    void onCueRemoveRequested(int cueIndex);
    void onCueRenameRequested(int cueIndex);
    void onCueSetDefaultRequested(int cueIndex);

private:
    void buildUi();
    void connectSignals();
    void restoreState();
    void registerShortcuts();
    void buildTray();
    void checkForUpdates();
    /// Whether anyone can see the relay page right now.
    void updateWatching();
    /// Reread the pass-through key bindings and hand them to the service.
    void applyHotkeyBindings();
    /// Start the main tick if it is stopped. The tick is only needed
    /// while something is sounding or the waveform is still being drawn.
    void ensureTicking();
    /// The readable name of this sound's key, for the caption on the tile.
    QString shortcutLabelFor(const QString &soundPath) const;
    /// Rebuild the grid's contents from the current category and search.
    void refreshGrid();
    void updateCategoryBar();

    /// Show the sound selected in the grid in the waveform. An empty path
    /// puts the waveform away.
    void showSound(const QString &path);

    /// Start a sound from the given position. −1 means from its own cue
    /// point.
    void playSound(const QString &path, qint64 positionMs = -1);

    /// Put a sound's file into another category. Says why if it cannot.
    bool moveSoundTo(const QString &path, const QString &target);

    /// Whether the relay is open rather than the soundboard.
    bool relayOpen() const;

    void applyVolumes();
    void openSettings();
    void openCatalog();
    void refreshCurrentSound();

    Settings        *m_settings   = nullptr;
    SoundLibrary    *m_library    = nullptr;
    AudioEngine     *m_engine     = nullptr;
    DecodeManager   *m_decoder    = nullptr;
    VirtualMic      *m_virtualMic = nullptr;
    PipeWireGraph   *m_graph      = nullptr;
    /// Global keys. There is one mechanism: our own pipecast-hotkeyd
    /// service. The xdg portal was deliberately removed from here — it
    /// takes the key for itself, which makes typing with it impossible,
    /// and individual sounds cannot be bound through it.
    HotkeyClient    *m_hotkeys    = nullptr;
    TrayIcon        *m_tray       = nullptr;
    UpdateChecker   *m_updates    = nullptr;
    /// The window is closing for good rather than into the tray.
    bool             m_quitting   = false;

    QStackedWidget *m_pages        = nullptr;
    BroadcastPage  *m_broadcast    = nullptr;
    BroadcastRouter *m_router      = nullptr;
    QToolButton    *m_modeButton   = nullptr;
    QToolButton    *m_addButton    = nullptr;
    QToolButton    *m_folderButton = nullptr;
    QToolButton    *m_catalogButton = nullptr;
    CatalogWindow  *m_catalog      = nullptr;
    QWidget        *m_bottomBar    = nullptr;
    QWidget        *m_topSpacer    = nullptr;
    SoundGrid      *m_grid         = nullptr;
    QLineEdit      *m_search       = nullptr;
    CategoryBar    *m_category     = nullptr;
    WaveformWidget *m_waveform     = nullptr;
    QSlider        *m_soundGain    = nullptr;
    QLabel         *m_soundGainLabel = nullptr;
    QWidget        *m_waveformArea = nullptr;
    VolumePanel    *m_volumes      = nullptr;
    QLabel         *m_micStatus    = nullptr;
    QLabel         *m_nowPlaying   = nullptr;
    QToolButton    *m_playPause    = nullptr;
    QToolButton    *m_editButton   = nullptr;
    QToolButton    *m_loopButton   = nullptr;
    QToolButton    *m_speechButton = nullptr;
    QWidget        *m_speechBar    = nullptr;
    QLineEdit      *m_speechInput  = nullptr;
    Speech         *m_speech       = nullptr;

    /// The recent phrases and the position while stepping through them
    /// with the arrows. −1 means the field currently holds new text rather
    /// than something out of the history.
    QStringList m_speechHistory;
    int         m_speechHistoryPos = -1;
    /// What had been typed before the history was reached for. It comes
    /// back with the down arrow: otherwise a phrase typed but not yet
    /// spoken would vanish at one accidental press.
    QString     m_speechDraft;
    QTimer         *m_tick         = nullptr;

    /// In editing mode tiles are dragged and renamed rather than
    /// played.
    bool m_editMode = false;

    /// What is currently shown in the waveform.
    ///
    /// By path, here and below. An index means a different sound after every
    /// rescan, and a rescan happens whenever anything changes in the folder.
    QString      m_shownPath;
    AudioDataPtr m_shownData;

    /// Something we started and have to notice the end of: the engine has no
    /// way of reporting it.
    struct Voice {
        quint64      id = 0;
        QString      path;
        AudioDataPtr data;
        bool         paused = false;

        /// Whether the realtime thread has picked the voice up yet.
        ///
        /// Between play() and the engine's first quantum there is no
        /// position yet, and the interface's timer took that for "the sound
        /// has finished" — silencing it right after it started. That is
        /// where "pressed it and there is no sound" on roughly every sixth
        /// press came from.
        bool         started = false;
        /// When it was started — it is how we decide that it never started
        /// at all.
        qint64       startedAt = 0;
    };

    /// Start a voice and set the tick going, so that its end is noticed.
    Voice startVoice(const QString &path, const AudioDataPtr &data, qint64 startFrame,
                     float gain, bool toMeOnly = false);
    bool  hasEnded(Voice &voice) const;

    /// The sounds started from the tiles and by keys, in order of starting.
    /// With "One sound at a time" off there may be several. The last one is
    /// what the transport shows and controls; when it ends, the transport
    /// goes back to the one before.
    QList<Voice> m_playing;

    /// What is currently being previewed "to me only", and the synthesised
    /// phrase. Kept apart from m_playing: neither occupies the transport.
    Voice m_previewVoice;
    Voice m_speechVoice;

    /// Bring the play button, the tiles and the status bar in line with
    /// m_playing.
    void updateTransport();

    /// Pick a sound's new volume up in whatever is already sounding.
    void applyLiveGain(const QString &path, float gain);

    /// Whether the waveform has already been drawn in its finished form.
    ///
    /// Repainting ran while the sound was being decoded and stopped at
    /// exactly the moment the last peaks were written — that is, the final
    /// picture never reached the screen. The wave looked cut off until you
    /// moved the cursor over it.
    bool    m_waveformFinal = false;
};

} // namespace sp
