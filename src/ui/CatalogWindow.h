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

/// The sound catalog — a window of its own.
///
/// A window rather than a tab inside the main one: people go looking for
/// sounds for a long while, and want to see what they find appear as tiles
/// in the soundboard itself meanwhile. Nor is it modal — it does not lock
/// the application up.
///
/// The category is asked for on every addition. Dropping everything into
/// the current tab would mean that being on the wrong tab dumps rubbish in
/// the wrong place, while a shared "downloaded" folder adds another
/// sorting step later.
class CatalogWindow : public QWidget {
    Q_OBJECT

public:
    CatalogWindow(Settings *settings, SoundLibrary *library, AudioEngine *engine,
                  DecodeManager *decoder, QWidget *parent = nullptr);

protected:
    /// The window was closed — the preview goes quiet. Otherwise the
    /// sound would play on out of sight, with nothing left to stop it
    /// with.
    void closeEvent(QCloseEvent *event) override;

private:
    void runSearch();
    void showResults(const QList<SoundCatalog::Entry> &entries, int page, int pageCount);
    void addRow(const SoundCatalog::Entry &entry);
    QWidget *buildPager();
    void updatePager();
    void clearRows();
    void setStatus(const QString &text);

    /// Turn the preview on or off. One and the same button: press it and
    /// it plays, press it again and there is silence.
    void togglePreview(const SoundCatalog::Entry &entry);
    /// `restoreStatus` — whether to put the caption back to "so many
    /// found". Not needed when changing pages: that has a message of its
    /// own.
    void stopPreview(bool restoreStatus = true);
    QString defaultStatus() const;
    void updatePlayButtons();

    /// Move the progress bar and notice that the sound has ended.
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

    /// The play buttons keyed by sound link — so the icon of whatever is
    /// playing can be switched without walking the whole window.
    QHash<QString, QToolButton *> m_playButtons;
    /// Where to put a picture once it arrives. The key is its link.
    QHash<QString, QWidget *> m_imageSlots;
    /// A row's tags: hidden while the progress bar runs in their place.
    QHash<QString, QWidget *> m_tagSlots;
    /// The progress bars keyed by sound link. Every row has one, but only
    /// the sounding row's is shown: a hidden widget costs nothing, whereas
    /// inserting one into a row on the fly would jolt the layout under the
    /// cursor.
    QHash<QString, QWidget *> m_barSlots;

    /// The progress bar's clock. Running ONLY while a sound can be heard,
    /// and stopped the rest of the time. The engine has no way of
    /// reporting that a voice has finished, and the position is a
    /// continuous quantity that cannot be subscribed to.
    QTimer *m_previewTick = nullptr;

    /// The sounding sound's data — the duration is taken from it.
    AudioDataPtr m_previewData;
    /// Whether the realtime thread has picked the voice up yet. Until it
    /// has, the position is −1, and without this grace period the bar
    /// would decide the sound had already ended at the very instant it
    /// began.
    bool   m_previewStarted = false;
    qint64 m_previewStartedAt = 0;

    /// What is being previewed. An empty link means nothing.
    QString m_playingUrl;
    quint64 m_previewVoice = 0;
};

} // namespace sp
