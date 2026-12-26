#pragma once

#include <QList>
#include <QString>
#include <QWidget>

class QLabel;

namespace sp {

/// Words that go over to the next line where there is no room. `mute`: of lesser
/// importance.
QLabel *words(const QString &text, QWidget *parent, bool mute = false, int px = 16);

/// One line of a page: what it is, a word about it underneath, the control at
/// the right edge.
class SettingRow : public QWidget {
public:
    SettingRow(const QString &title, const QString &note, const QList<QWidget *> &controls,
               QWidget *parent, int least = 62);

    void setTitle(const QString &text);
    void setNote(const QString &text);
    QString title() const;
    QString note() const;
    QLabel *noteLabel() const { return m_note; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QLabel *m_title;
    QLabel *m_note;
};

} // namespace sp
