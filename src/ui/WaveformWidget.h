#pragma once

#include "audio/AudioData.h"
#include "core/Sound.h"

#include <QWidget>

namespace sp {

/// Вейвформа с перемоткой и точками старта.
///
/// Точки старта — главное, ради чего этот виджет вообще нужен: один раз
/// отметил место в треке, дал ему имя, и дальше запускаешь сразу оттуда,
/// не отматывая вручную каждый раз.
///
///   • клик по волне            — перемотать
///   • клик по флажку точки     — играть с неё
///   • правая кнопка            — добавить точку, назначить её стартовой,
///                                переименовать, удалить
class WaveformWidget : public QWidget {
    Q_OBJECT

public:
    explicit WaveformWidget(QWidget *parent = nullptr);

    /// Какой звук показываем. Виджет не владеет ни тем, ни другим.
    void setSound(const Sound *sound);
    void setAudioData(const AudioDataPtr &data);

    /// Текущая позиция воспроизведения в кадрах; −1 — ничего не играет.
    void setPlayPosition(qint64 frames);

    /// Полоса намеренно низкая и с фиксированной высотой. Раньше она
    /// стояла в растягивающемся сплиттере и отъедала треть окна — при
    /// том, что смотрят на неё мельком, а работают со списком.
    QSize sizeHint() const override { return {600, kPreferredHeight}; }
    QSize minimumSizeHint() const override { return {200, kPreferredHeight}; }

    static constexpr int kPreferredHeight = 72;

Q_SIGNALS:
    /// Пользователь ведёт по волне с зажатой кнопкой.
    ///
    /// `finished` — кнопку отпустили. Пока false, звук уже играющий надо
    /// перематывать, а остановленный трогать не нужно: он запустится
    /// один раз, когда отпустят, а не на каждом дрожании мыши.
    void scrubbed(qint64 positionMs, bool finished);
    /// Пользователь ткнул во флажок точки — играть с неё.
    void cueActivated(int cueIndex);

    /// Изменения точек старта. Сохраняет их владелец (MainWindow).
    void cueAddRequested(qint64 positionMs);
    void cueRemoveRequested(int cueIndex);
    void cueRenameRequested(int cueIndex);
    void cueSetDefaultRequested(int cueIndex);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    /// Индекс точки старта, чей флажок находится под курсором, иначе −1.
    int cueAtPosition(const QPoint &point) const;
    qint64 msAtX(int x) const;
    int xForMs(qint64 ms) const;
    qint64 totalMs() const;

    QRect waveRect() const;
    QRect rulerRect() const;

    const Sound *m_sound = nullptr;
    AudioDataPtr m_data;

    qint64 m_playFrames = -1;
    int    m_hoverCue   = -1;
    int    m_hoverX     = -1;

    /// Тащат ли сейчас по волне. Пока тащат, курсор рисуется по мыши,
    /// а не по реальной позиции воспроизведения — иначе он дёргался бы
    /// между тем, куда ведут, и тем, куда движок успел перемотать.
    bool   m_scrubbing  = false;
    qint64 m_scrubMs    = 0;
};

} // namespace sp
