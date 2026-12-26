#pragma once

#include "net/PictureSearch.h"

#include <QHash>
#include <QList>
#include <QRect>
#include <QString>
#include <QWidget>

class QScrollArea;
class QThreadPool;

namespace sp {

class Button;
class Label;
class SearchField;

/// Where a sound gets its picture: out of its own file, from the disk or from
/// Tenor. One small card for all of it, with the way to have none beside them.
///
/// It searches as soon as it opens, by the name of the sound: that is what one
/// would have typed.
class PicturePicker : public QWidget {
    Q_OBJECT

public:
    explicit PicturePicker(QWidget *over);
    ~PicturePicker() override;

    struct Subject {
        QString sound; ///< its file
        QString title;
        bool    hasOwn = false; ///< there is a picture in the file itself
        bool    usesOwn = false;
        bool    hasAny = false; ///< it has a picture now, wherever that is from
    };
    /// `beside`: what it was called from, if it can stand next to that.
    void ask(const Subject &subject, const QRect &beside = {});
    void dismiss();
    /// The sound it is asking about, or nothing.
    QString sound() const { return isVisible() ? m_subject.sound : QString(); }

    void search(const QString &words);

Q_SIGNALS:
    void ownChosen(const QString &sound);
    void diskRequested(const QString &sound);
    void chosen(const QString &sound, const QByteArray &picture);
    void cleared(const QString &sound);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    class Cell;

    QRect card() const;
    void  place();
    void  clearCells();
    void  showHits(const QList<PictureSearch::Hit> &hits);
    void  arrangeCells();
    /// Ask for those that are in sight, and for no others.
    void  fetchSeen();
    void  setStatus(const QString &text);

    Subject        m_subject;
    QRect          m_beside;
    PictureSearch *m_search = nullptr;
    Button        *m_close = nullptr;
    Button        *m_own = nullptr;
    Button        *m_disk = nullptr;
    Button        *m_none = nullptr;
    SearchField   *m_field = nullptr;
    QScrollArea   *m_scroll = nullptr;
    QWidget       *m_wall = nullptr;
    Label         *m_status = nullptr;
    QList<Cell *>  m_cells;
    QHash<QString, QByteArray> m_bytes;
    QThreadPool   *m_pool = nullptr;
    int            m_round = 0; ///< which search it is; answers to an older one are late
};

} // namespace sp
