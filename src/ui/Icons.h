#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QRectF>

class QPainter;

namespace sp {

/// The program's own icons.
///
/// Not from the desktop's theme: there a name may be missing, and a button
/// with an icon that does not exist is an empty rectangle — that has already
/// happened. Besides, one set of lines of one weight is half of what makes an
/// interface look like one thing.
enum class Icon {
    Mic, Plus, Search, Gear, Stop, Play, Pause, Loop, Ear, Say, Cast, Volume, Muted,
    Close, Down, Up, Left, Right, Pen, Check, Get, Dots, Folder, Trash, Key, Picture, Link,
    Unlink, Note, Nuke, Palette, Heart,
};

namespace Icons {

void paint(QPainter &painter, Icon icon, const QRectF &where, const QColor &color);
QPixmap pixmap(Icon icon, int size, const QColor &color, qreal ratio);
QIcon icon(Icon icon, const QColor &color, int size = 20);

/// The program's own mark: the microphone on a square of the accent. The same
/// in the sidebar, in the title bar, in the task bar and in the tray, and it
/// changes with the theme everywhere at once.
void logo(QPainter &painter, const QRectF &where);
QIcon logo();
/// The same for the title bar. Its edges are hard: KWin takes the half
/// transparent pixels of such an icon for something else, and coloured specks
/// appear at the corners.
QIcon windowIcon();
/// Put the mark in its present colour where the desktop takes it from for the
/// task bar and for the menu. Those show the icon of the installed program and
/// not the one of its window, so the task bar went on showing a colour the
/// window had not had for a long time.
void publish();
/// The same a little later and aside from the window. Nine files, each waiting for
/// the disk, held the window still for up to seven tenths of a second, which was
/// longer than the whole wave of a new theme; and with several themes tried in a
/// row the desktop was made to read all its icons again for every one of them.
void publishSoon();

} // namespace Icons
} // namespace sp
