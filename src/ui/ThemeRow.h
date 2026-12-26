#pragma once

#include "ui/ColourPicker.h"

#include <QPoint>
#include <QString>

namespace sp {

/// All the themes there are, each a small window of its own look: in the settings,
/// and at the very beginning.
class ThemeRow : public Flow {
    Q_OBJECT
public:
    explicit ThemeRow(QWidget *parent = nullptr);

Q_SIGNALS:
    /// `from` is the place on the screen it was pressed at: the new look spreads
    /// from there.
    void chosen(const QString &id, const QPoint &from);
};

} // namespace sp
