#pragma once

#include <QString>
#include <QPixmap>
#include <QWidget>

namespace sp {

/// One sound tile.
///
/// A real widget rather than something drawn by a delegate: only that way
/// can a tile be lifted above the rest, dragged along with the cursor and
/// have its position animated.
class SoundTile : public QWidget {
    Q_OBJECT

public:
    explicit SoundTile(QWidget *parent = nullptr);

    void setData(const QString &path, const QString &title,
                 const QString &duration, bool hasCue);

    /// By value: tiles are reused, and a reference held through a dialog or a
    /// rescan would turn into the path of another sound.
    QString path() const { return m_path; }
    const QString &title() const { return m_title; }

    void setDuration(const QString &duration);
    void setGainPercent(int percent);
    /// The key assigned to this sound, "Num 6" for example. Empty means
    /// none is assigned. It is visible right on the tile: otherwise
    /// remembering what is bound to what meant going into the settings.
    void setShortcut(const QString &text);

    /// The square style: a large button with a picture, the name below.
    void setSquare(bool square);
    /// A custom picture. An empty path means the first letter of the name
    /// is drawn.
    void setImagePath(const QString &path);
    bool hasImage() const { return !m_imagePath.isEmpty(); }

    /// Whether the point lands on the key line. In the square style it
    /// works as an invitation: press it and you are assigning a key,
    /// without going into a menu.
    bool isShortcutArea(const QPoint &point) const;
    void setSelected(bool on);
    void setPlaying(bool on);
    void setDragging(bool on);
    void setEditMode(bool on);

    bool isDragging() const { return m_dragging; }

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    QString m_path;
    QString m_title;
    QString m_duration;
    QString m_shortcut;
    QString m_imagePath;
    /// The loaded picture. Kept ready rather than read on every repaint:
    /// the grid repaints on every movement of the mouse.
    QPixmap m_image;
    bool    m_square = false;

    int  m_gain     = 100;
    bool m_hasCue   = false;
    bool m_selected = false;
    bool m_playing  = false;
    bool m_dragging = false;
    bool m_hovered  = false;
    bool m_editMode = false;
};

} // namespace sp
