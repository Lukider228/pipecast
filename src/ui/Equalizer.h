#pragma once

#include "audio/Spectrum.h"

#include <QPixmap>
#include <QString>
#include <QWidget>

#include <functional>
#include <vector>

class QVariantAnimation;

namespace sp {

/// A sound by pitch: low notes at the left, high ones at the right, each in its
/// own colour out of the theme.
///
/// A wall of small lamps, as such things were on a hi-fi: there is something to
/// look at even while it is dark, and it is dark whenever there is no sound. It
/// shows the sound itself and nothing made up.
class Equalizer : public QWidget {
    Q_OBJECT

public:
    /// The wall is what the others hear from the programs, on the page of the
    /// relay. The strip is one row of the bar: what Pipecast itself is playing.
    enum class Kind { Wall, Strip };
    explicit Equalizer(Kind kind, QWidget *parent = nullptr);

    /// The next moment; Spectrum::kFrames samples. `sixtieths`: how long after the
    /// last one, in sixtieths of a second.
    void feed(const float *samples, float sixtieths = 1);
    /// Nothing more is coming: what is lit goes out by itself.
    void rest();
    /// What to say over the dark lamps.
    void setHint(const QString &text);
    /// The colour it stands on, if not the one of the window: it shows at the
    /// corners. Taken anew with every theme.
    void setBehind(const std::function<QColor()> &colour) { m_behind = colour; }

    QSize minimumSizeHint() const override { return m_kind == Kind::Wall ? QSize(200, 90) : QSize(160, 40); }
    /// How high a column stands now, 0…1; for the tests.
    float levelOf(int column) const { return m_level.at(size_t(column)); }
    int   columns() const { return int(m_level.size()); }
    const Spectrum &spectrum() const { return m_spectrum; }

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    /// What a column shows: so many lamps from the foot, and one apart from them.
    struct Shown {
        int lamps = 0;
        int top = 0;
        bool operator==(const Shown &) const = default;
    };
    Shown  shownIn(size_t column) const;
    /// Repaint what has changed since the last time, and nothing else.
    void   refresh();
    void   fit();
    void   draw();
    QColor colourOf(int column) const;

    Kind               m_kind;
    Spectrum           m_spectrum{24};
    std::vector<float> m_level;
    std::vector<float> m_top;     ///< the lamp that stays up for a moment
    std::vector<float> m_fall;    ///< how fast it is coming down
    std::vector<Shown> m_shown;   ///< as it has been painted
    /// In a large window the lamps are larger rather than more.
    int                m_edge = 16;
    int                m_step = 14;  ///< from one column to the next
    int                m_wide = 10;
    int                m_row = 8;    ///< from one lamp to the one above it
    int                m_lamp = 5;
    int                m_lamps = 1;
    int                m_left = 0;
    QPixmap            m_lit;     ///< all of them on; columns are cut out of it
    QPixmap            m_dark;
    QString            m_hint;
    std::function<QColor()> m_behind;
    QVariantAnimation *m_dying = nullptr;
};

} // namespace sp
