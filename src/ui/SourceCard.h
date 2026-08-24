#pragma once

#include <QString>
#include <QWidget>

namespace sp {

/// A card for one audio source in the relay.
///
/// Drawn by hand instead of a QCheckBox in a row, for two reasons.
///
/// The first: a standard check box with a style set on the parent leaked
/// its colour onto the labels, and the whole thing turned to mush. The
/// second and the main one: the cards are long-lived and update in place.
/// The previous version rebuilt the list every second, and the widgets
/// managed to be recreated right under the cursor — a click landed on a
/// different card by then, and some clicks were lost altogether.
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
