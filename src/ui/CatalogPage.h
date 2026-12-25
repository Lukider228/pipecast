#pragma once

#include "net/SoundCatalog.h"

#include <QHash>
#include <QStringList>
#include <QWidget>

#include <functional>

class QLabel;
class QScrollArea;
class QSpinBox;

namespace sp {

class Button;
class CatalogRow;
class Choice;
class Label;
class SearchField;
class Settings;
class Slider;

/// Searching the Myinstants site, listening, and taking what one likes.
///
/// Nothing here reaches the microphone. The page finds a sound and fetches it;
/// playing it is the player's business, so it goes into the same timeline as
/// everything else and stops with the same button.
class CatalogPage : public QWidget {
    Q_OBJECT

public:
    explicit CatalogPage(Settings *settings, QWidget *parent = nullptr);

    /// The first time the page is opened it asks for the front page of the
    /// catalog. Not before: a program that goes online because it was started
    /// has no business doing so.
    void open();
    void search(const QString &query);
    SearchField *field() const { return m_search; }

    /// The library has changed: some of what was taken from here may be gone.
    void updateRows();

    void setTargets(const QStringList &categories, const QString &current);
    QString target() const;

    /// Which file of ours is being played, if any.
    void setPlaying(const QString &file);
    /// Add what is being listened to.
    void addCurrent();
    bool isCurrentAdded() const { return isAdded(m_current.soundUrl); }
    bool isCurrentComing() const { return m_coming.contains(m_current.soundUrl); }
    float gain() const;

    /// Whether the library already has a sound of this name.
    std::function<bool(const QString &title)> isKnown;
    /// The folder a category lies in.
    std::function<QString(const QString &category)> folderFor;

Q_SIGNALS:
    void previewReady(const QString &file, const QString &title);
    void stopRequested();
    void gainChanged(float gain);
    void targetChanged();
    /// Something has begun to be added, has been, or could not be.
    void addingChanged();
    /// A sound has been downloaded into the library's folder.
    void added(const QString &path, const QString &category);
    void failed(const QString &reason);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void showResults(const QList<SoundCatalog::Entry> &entries);
    void press(int index);
    void add(const SoundCatalog::Entry &entry);
    void updatePager();
    bool isAdded(const QString &soundUrl) const;
    void layoutRows();
    void setStatus(const QString &text);
    /// Say in place of the list why there is none. Null text brings it back.
    void showTrouble(const QString &text);
    QString restingStatus() const;

    Settings     *m_settings = nullptr;
    SoundCatalog *m_catalog = nullptr;

    SearchField *m_search = nullptr;
    Choice      *m_target = nullptr;
    Slider      *m_volume = nullptr;
    Label       *m_volumeText = nullptr;
    Label       *m_status = nullptr;
    QScrollArea *m_scroll = nullptr;
    QWidget     *m_list = nullptr;
    QWidget     *m_trouble = nullptr;
    QLabel      *m_troubleText = nullptr;
    QList<CatalogRow *> m_rows;
    QWidget     *m_pager = nullptr;
    Button      *m_prev = nullptr;
    Button      *m_next = nullptr;
    QSpinBox    *m_page = nullptr;
    Label       *m_pages = nullptr;

    int m_laidOutFor = 0; ///< the width last corrected to, against going back and forth

    QList<SoundCatalog::Entry> m_entries;
    bool    m_opened = false;
    /// What is being fetched or played, by its address in the catalog.
    QString m_currentUrl;
    SoundCatalog::Entry m_current;
    QString m_playingFile;
    QString m_searched; ///< what the list answers, as opposed to what is typed
    QHash<QString, QString> m_coming; ///< address → the category it is going into
    /// Address → the file it became. Whether it is still there is looked up
    /// every time: a sound that was added, deleted and wanted after all has to
    /// be there for the taking.
    QHash<QString, QString> m_added;
};

} // namespace sp
