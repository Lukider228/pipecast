#pragma once

#include "audio/AudioData.h"
#include "net/SoundCatalog.h"

#include <QHash>
#include <QList>
#include <QWidget>

class QLabel;
class QLineEdit;
class QScrollArea;
class QSpinBox;
class QSlider;
class QTimer;
class QToolButton;
class QVBoxLayout;

namespace sp {

class AudioEngine;
class DecodeManager;
class Settings;
class SoundLibrary;

/// Каталог звуков — отдельное окно.
///
/// Именно окно, а не вкладка внутри главного: искать звуки ходят надолго,
/// и при этом хочется видеть, как найденное появляется плитками в самом
/// саундпаде. Модальным его тоже не делаем — оно не запирает приложение.
///
/// Категория спрашивается на каждом добавлении. Складывать всё в текущую
/// вкладку значило бы, что промах вкладкой роняет мусор не туда, а общая
/// папка «скачанное» добавляет лишний шаг разбора.
class CatalogWindow : public QWidget {
    Q_OBJECT

public:
    CatalogWindow(Settings *settings, SoundLibrary *library, AudioEngine *engine,
                  DecodeManager *decoder, QWidget *parent = nullptr);

protected:
    /// Закрыли окно — прослушивание молчит. Иначе звук доигрывал бы уже
    /// невидимым, и остановить его было бы нечем.
    void closeEvent(QCloseEvent *event) override;

private:
    void runSearch();
    void showResults(const QList<SoundCatalog::Entry> &entries, int page, int pageCount);
    void addRow(const SoundCatalog::Entry &entry);
    QWidget *buildPager();
    void updatePager();
    void clearRows();
    void setStatus(const QString &text);

    /// Включить или выключить прослушивание. Одна и та же кнопка: нажал —
    /// играет, нажал ещё раз — тишина.
    void togglePreview(const SoundCatalog::Entry &entry);
    /// `restoreStatus` — вернуть ли подпись к «найдено столько-то».
    /// При смене страницы не надо: там своё сообщение.
    void stopPreview(bool restoreStatus = true);
    QString defaultStatus() const;
    void updatePlayButtons();

    /// Двигать полосу и заметить, что звук кончился.
    void onPreviewTick();

    float previewGain() const;

    SoundCatalog  *m_catalog = nullptr;
    Settings      *m_settings = nullptr;
    SoundLibrary  *m_library = nullptr;
    AudioEngine   *m_engine  = nullptr;
    DecodeManager *m_decoder = nullptr;

    QLineEdit   *m_search  = nullptr;
    QSlider     *m_volume  = nullptr;
    QLabel      *m_volumeValue = nullptr;
    QLabel      *m_status  = nullptr;
    QScrollArea *m_scroll  = nullptr;
    QToolButton *m_prev    = nullptr;
    QToolButton *m_next    = nullptr;
    QSpinBox    *m_pageBox = nullptr;
    QLabel      *m_pageTotal = nullptr;
    QWidget     *m_list    = nullptr;
    QVBoxLayout *m_listLayout = nullptr;

    /// Кнопки воспроизведения по ссылке на звук — чтобы переключать значок
    /// у того, что играет, не перебирая всё окно.
    QHash<QString, QToolButton *> m_playButtons;
    /// Куда класть картинку, когда она доедет. Ключ — её ссылка.
    QHash<QString, QWidget *> m_imageSlots;
    /// Теги строки: прячутся, пока на их месте идёт полоса.
    QHash<QString, QWidget *> m_tagSlots;
    /// Полосы воспроизведения по ссылке на звук. Есть у каждой строки, но
    /// показана только у той, что звучит: спрятанный виджет ничего не
    /// стоит, а вставлять его в строку на лету значило бы дёргать разметку
    /// под курсором.
    QHash<QString, QWidget *> m_barSlots;

    /// Часы полосы. Заведены ТОЛЬКО пока звук слышен, и остановлены всё
    /// остальное время. У движка нет способа сообщить, что голос доиграл,
    /// а положение — величина непрерывная, подписаться на неё нельзя.
    QTimer *m_previewTick = nullptr;

    /// Данные звучащего звука — из них берётся длительность.
    AudioDataPtr m_previewData;
    /// Успел ли realtime-поток подхватить голос. До этого его положение
    /// равно −1, и без отсрочки полоса решала бы, что звук уже кончился,
    /// в тот же миг, когда он начался.
    bool   m_previewStarted = false;
    qint64 m_previewStartedAt = 0;

    /// Что сейчас слушаем. Пустая ссылка — ничего.
    QString m_playingUrl;
    quint64 m_previewVoice = 0;
};

} // namespace sp
