#pragma once

#include "audio/WaveCache.h"
#include "ui/Controls.h"
#include "ui/Motion.h"

#include <QPixmap>
#include <QString>
#include <QStringList>
#include <QWidget>

class QLineEdit;

namespace sp {


/// Everything about the selected sound, at the right of a wide window.
///
/// In a window as wide as the screen the tiles alone look lost, and all that
/// can be done to a sound hides in a menu. Here it is in sight: its volume, its
/// key, where it belongs, its picture. While the panel is here, the bar below
/// gives its volume slider up: one thing has one control.
class SoundPanel : public QWidget {
    Q_OBJECT

public:
    explicit SoundPanel(QWidget *parent = nullptr);
    static constexpr int kWidth = 312;

    struct Shown {
        QString path; ///< empty: nothing is selected
        QString title;
        QString category;
        qint64  durationMs = 0;
        int     gainPercent = 100;
        QString key;
        bool    onlyMe = false; ///< being listened to in the headphones
        QString imagePath;
        int     hue = 0;
        WaveThumbPtr wave;
        bool operator==(const Shown &) const = default;
    };
    void present(const Shown &shown);
    void setCategories(const QStringList &categories);
    const Shown &shown() const { return m_shown; }
    void beginRename();
    /// Where the picture is chosen, for what opens beside it.
    QRect pictureButton() const { return m_choosePicture->geometry(); }

Q_SIGNALS:
    void gainChanged(int percent);
    void keyRequested();
    void keyCleared();
    void categoryChosen(const QString &category);
    void listenRequested();
    void renamed(const QString &name);
    void pictureRequested();
    void pictureCleared();
    void fileRequested();
    void trashRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void arrange();
    void endRename(bool keep);
    QRect cover() const;
    QRect nameRect() const;
    void  paintCover(QPainter &painter);
    void  fetchPicture();

    Shown      m_shown;
    QPixmap    m_picture; ///< cut to the cover
    Button    *m_rename = nullptr;
    Button    *m_listen = nullptr;
    Slider    *m_gain = nullptr;
    KeyButton *m_key = nullptr;
    Button    *m_noKey = nullptr;
    Choice    *m_category = nullptr;
    Button    *m_choosePicture = nullptr;
    Button    *m_noPicture = nullptr;
    Button    *m_file = nullptr;
    Button    *m_trash = nullptr;
    QLineEdit *m_edit = nullptr;
    int        m_nameBottom = 0;
};

} // namespace sp
