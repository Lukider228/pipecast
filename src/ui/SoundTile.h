#pragma once

#include <QString>
#include <QPixmap>
#include <QWidget>

namespace sp {

/// Одна плитка звука.
///
/// Настоящий виджет, а не отрисовка делегатом: только так плитку можно
/// поднять над остальными, таскать за курсором и анимировать ей позицию.
class SoundTile : public QWidget {
    Q_OBJECT

public:
    explicit SoundTile(QWidget *parent = nullptr);

    void setData(const QString &path, const QString &title,
                 const QString &duration, bool hasCue);

    const QString &path() const { return m_path; }
    const QString &title() const { return m_title; }

    void setDuration(const QString &duration);
    void setGainPercent(int percent);
    /// Клавиша, назначенная на этот звук, например «Num 6». Пусто — не
    /// назначена. Видно прямо на плитке: иначе, чтобы вспомнить, что на
    /// чём висит, приходилось лезть в настройки.
    void setShortcut(const QString &text);

    /// Квадратный вид: крупная кнопка с картинкой, имя внизу.
    void setSquare(bool square);
    /// Своя картинка. Пустой путь — рисуется первая буква названия.
    void setImagePath(const QString &path);

    /// Попала ли точка в строку с клавишей. В квадратном виде она
    /// работает как приглашение: нажал — назначаешь, не выходя в меню.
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
    /// Загруженная картинка. Держим готовой, а не читаем при каждой
    /// перерисовке: сетка перерисовывается на каждое движение мыши.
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
