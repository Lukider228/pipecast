#pragma once

#include <QString>
#include <QWidget>

namespace sp {

/// Карточка источника звука в ретрансляторе.
///
/// Своя отрисовка вместо QCheckBox в строке — по двум причинам.
///
/// Первая: стандартный флажок со стилем на родителе протекал цветом на
/// подписи, и всё сливалось в кашу. Вторая и главная: карточки живут
/// долго и обновляются на месте. Прошлая версия пересобирала список
/// каждую секунду, и виджеты успевали пересоздаться прямо под курсором —
/// клик попадал уже в другую карточку, а часть кликов пропадала вовсе.
class SourceCard : public QWidget {
    Q_OBJECT

public:
    explicit SourceCard(const QString &key, QWidget *parent = nullptr);

    const QString &key() const { return m_key; }

    void setLabel(const QString &label);
    void setStreams(int streams);
    void setOnAir(bool onAir);
    void setLive(bool live);

    bool isOnAir() const { return m_onAir; }

    QSize sizeHint() const override { return {320, 42}; }

Q_SIGNALS:
    void toggled(const QString &key, bool onAir);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    QRect switchRect() const;

    QString m_key;
    QString m_label;
    int     m_streams = 1;
    bool    m_onAir   = true;
    bool    m_live    = false;
    bool    m_hovered = false;
};

} // namespace sp
