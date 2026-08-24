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

/// Главное окно.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow(Settings *settings, SoundLibrary *library, AudioEngine *engine,
               DecodeManager *decoder, VirtualMic *virtualMic,
               QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    /// Ловит стрелки в строке синтеза: сама QLineEdit про историю не знает.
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
    /// Перечитать бинды сквозных клавиш и отдать их службе.
    void applyHotkeyBindings();
    /// Запустить главный тик, если он стоит. Тик нужен, только пока
    /// что-то звучит или дорисовывается вейвформа.
    void ensureTicking();
    /// Читаемое имя клавиши этого звука для подписи на плитке.
    QString shortcutLabelFor(const QString &soundPath) const;
    /// Перенести клавишу звука на новый путь после переименования.
    void remapSoundBinding(const QString &oldPath, const QString &newPath);

    /// Пересобрать содержимое сетки по текущей категории и поиску.
    void refreshGrid();
    void updateCategoryBar();

    /// Показать в вейвформе звук, выбранный в сетке.
    void showSound(int soundIndex);

    int currentSoundIndex() const;

    /// Запустить звук с указанной позиции. −1 — со своей точки старта.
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
    /// Глобальные клавиши. Единственный механизм: своя служба
    /// pipecast-hotkeyd. Портал xdg отсюда убран намеренно — он клавишу
    /// забирает себе, из-за чего ею нельзя печатать, и на отдельные звуки
    /// клавиши через него не повесить.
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

    /// Последние фразы и позиция при листании стрелками. −1 означает,
    /// что сейчас в поле новый текст, а не что-то из истории.
    QStringList m_speechHistory;
    int         m_speechHistoryPos = -1;
    /// Что было напечатано до того, как полезли в историю. Возвращается
    /// стрелкой вниз: иначе набранная и не сказанная фраза пропадала бы
    /// от одного случайного нажатия.
    QString     m_speechDraft;
    /// Голос синтезированной фразы — по нему её останавливают.
    quint64     m_speechVoice = 0;
    QTimer         *m_tick         = nullptr;

    /// В режиме редактирования плитки таскаются и переименовываются,
    /// а не играют.
    bool m_editMode = false;

    /// Что сейчас показано в вейвформе.
    int          m_shownSound = -1;
    AudioDataPtr m_shownData;

    /// Что сейчас играет.
    quint64 m_currentVoice = 0;
    int     m_currentSound = -1;
    bool    m_paused       = false;

    /// Что сейчас слушается «только себе». Отдельно от m_currentVoice:
    /// прослушивание идёт мимо микрофона и не занимает транспорт, так что
    /// эти два голоса могут звучать одновременно.
    quint64 m_previewVoice = 0;
    int     m_previewSound = -1;

    /// Подхватить новую громкость звука в том, что уже звучит.
    void applyLiveGain(int soundIndex, float gain);

    /// Успел ли realtime-поток подхватить голос.
    ///
    /// Между play() и первым квантом движка позиции ещё нет, и таймер
    /// интерфейса принимал это за «звук доиграл» — глушил его сразу
    /// после запуска. Отсюда и «нажал, а звука нет» примерно на каждом
    /// шестом нажатии.
    bool    m_voiceStarted = false;
    /// Когда голос был запущен — по нему решаем, что он не стартовал вовсе.
    qint64  m_voiceStartedAt = 0;

    /// Нарисована ли вейвформа уже в законченном виде.
    ///
    /// Перерисовка шла, пока звук декодируется, и прекращалась ровно
    /// в тот момент, когда дописались последние пики — то есть финальная
    /// картинка на экран не попадала. Волна выглядела обрезанной, пока
    /// на неё не наведёшь курсор.
    bool    m_waveformFinal = false;
};

} // namespace sp
