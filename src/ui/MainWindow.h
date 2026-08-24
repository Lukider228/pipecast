#pragma once

#include "audio/AudioData.h"

#include <QMainWindow>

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
class Settings;
class Sound;
class Speech;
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
               DecodeManager *decoder, VirtualMic *virtualMic,
               QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    /// Catches the arrows in the speech bar: QLineEdit itself knows
    /// nothing about the history.
    bool eventFilter(QObject *watched, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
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
    /// Reread the pass-through key bindings and hand them to the service.
    void applyHotkeyBindings();
    /// Start the main tick if it is stopped. The tick is only needed
    /// while something is sounding or the waveform is still being drawn.
    void ensureTicking();
    /// The readable name of this sound's key, for the caption on the tile.
    QString shortcutLabelFor(const QString &soundPath) const;
    /// Move a sound's key over to a new path after a rename.
    void remapSoundBinding(const QString &oldPath, const QString &newPath);

    /// Rebuild the grid's contents from the current category and search.
    void refreshGrid();
    void updateCategoryBar();

    /// Show the sound selected in the grid in the waveform.
    void showSound(int soundIndex);

    int currentSoundIndex() const;

    /// Start a sound from the given position. −1 means from its own cue
    /// point.
    void playSound(int soundIndex, qint64 positionMs = -1);

    void applyVolumes();
    void openSettings();
    void openCatalog();
    void refreshCurrentSound();

    Settings        *m_settings   = nullptr;
    SoundLibrary    *m_library    = nullptr;
    AudioEngine     *m_engine     = nullptr;
    DecodeManager   *m_decoder    = nullptr;
    VirtualMic      *m_virtualMic = nullptr;
    /// Global keys. There is one mechanism: our own pipecast-hotkeyd
    /// service. The xdg portal was deliberately removed from here — it
    /// takes the key for itself, which makes typing with it impossible,
    /// and individual sounds cannot be bound through it.
    HotkeyClient    *m_hotkeys    = nullptr;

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
    /// The voice of a synthesised phrase — it is what stops it.
    quint64     m_speechVoice = 0;
    QTimer         *m_tick         = nullptr;

    /// In editing mode tiles are dragged and renamed rather than
    /// played.
    bool m_editMode = false;

    /// What is currently shown in the waveform.
    int          m_shownSound = -1;
    AudioDataPtr m_shownData;

    /// What is currently playing.
    quint64 m_currentVoice = 0;
    int     m_currentSound = -1;
    bool    m_paused       = false;

    /// What is currently being previewed "to me only". Kept apart from
    /// m_currentVoice: the preview goes past the microphone and does not
    /// occupy the transport, so these two voices can sound at the same
    /// time.
    quint64 m_previewVoice = 0;
    int     m_previewSound = -1;

    /// Pick a sound's new volume up in whatever is already sounding.
    void applyLiveGain(int soundIndex, float gain);

    /// Whether the realtime thread has picked the voice up yet.
    ///
    /// Between play() and the engine's first quantum there is no position
    /// yet, and the interface's timer took that for "the sound has
    /// finished" — silencing it right after it started. That is where
    /// "pressed it and there is no sound" on roughly every sixth press
    /// came from.
    bool    m_voiceStarted = false;
    /// When the voice was started — it is how we decide that it never
    /// started at all.
    qint64  m_voiceStartedAt = 0;

    /// Whether the waveform has already been drawn in its finished form.
    ///
    /// Repainting ran while the sound was being decoded and stopped at
    /// exactly the moment the last peaks were written — that is, the final
    /// picture never reached the screen. The wave looked cut off until you
    /// moved the cursor over it.
    bool    m_waveformFinal = false;
};

} // namespace sp
