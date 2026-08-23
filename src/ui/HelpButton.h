#pragma once

#include <QApplication>
#include <QCursor>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QGroupBox>
#include <QLabel>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QScreen>
#include <QToolButton>

namespace sp {

/// Окно подсказки, закрывающееся от любого прикосновения.
///
/// Полагаться на встроенное поведение Qt::Popup не вышло: щелчки внутри
/// приложения его не закрывали, и подсказку приходилось снимать щелчком
/// куда-то вообще мимо окна. Теперь закрытие явное — по любому нажатию
/// мыши и по любой клавише.
class HelpPopup : public QLabel {
public:
    using QLabel::QLabel;

protected:
    void mousePressEvent(QMouseEvent *) override { close(); }
    void keyPressEvent(QKeyEvent *) override     { close(); }
};

inline void showHelpPopup(const QString &text, QWidget *anchor)
{
    auto *popup = new HelpPopup(text, nullptr, Qt::Popup);
    popup->setAttribute(Qt::WA_DeleteOnClose);
    popup->setWordWrap(true);
    popup->setMargin(10);
    popup->setMaximumWidth(420);
    popup->setFrameShape(QFrame::StyledPanel);
    popup->setFocusPolicy(Qt::StrongFocus);
    popup->setBackgroundRole(QPalette::ToolTipBase);
    popup->setForegroundRole(QPalette::ToolTipText);
    popup->setAutoFillBackground(true);
    popup->adjustSize();

    // Появляемся под кнопкой, а не под курсором: так текст не прыгает
    // и не оказывается под самой рукой.
    QPoint pos = anchor ? anchor->mapToGlobal(QPoint(0, anchor->height() + 4))
                        : QCursor::pos();

    // За край экрана не вылезаем — иначе конец абзаца окажется за ним.
    if (QScreen *screen = QGuiApplication::screenAt(pos)) {
        const QRect area = screen->availableGeometry();
        pos.setX(qBound(area.left(), pos.x(), area.right() - popup->width()));
        pos.setY(qBound(area.top(), pos.y(), area.bottom() - popup->height()));
    }

    popup->move(pos);
    popup->show();
    // Фокус нужен, чтобы дошла клавиатура: без него Esc закрывал бы не то.
    popup->setFocus();
}

/// Кнопка с вопросительным знаком, прячущая пояснение.
///
/// Раньше пояснения висели серым текстом прямо в окне. Для того, кто
/// разбирается впервые, это помощь; для того, кто уже всё понял, — шум,
/// который читается каждый раз и занимает место. Кнопка отдаёт текст
/// только тому, кто за ним пришёл.
///
/// Показывает не QToolTip, а собственное окно. QToolTip гасит себя по
/// таймеру, вычисляя его из длины текста, и абзац успевал исчезнуть
/// раньше, чем его дочитывали. Здесь окно живёт, пока не щёлкнешь мимо
/// или не нажмёшь Esc, — читать можно сколько угодно.
///
/// Своих цветов кнопка не назначает и значок из темы не берёт. Первая
/// версия рисовала кружок с `color: palette(mid)`, и в тёмной теме он
/// совпал с фоном — кнопки просто не было видно. Значок из темы тоже не
/// годится: его нужно перекрашивать под схему, и промахнуться так же
/// легко (с иконкой «cast» это уже случалось — её в Breeze нет, и кнопка
/// выходила пустым прямоугольником). Обычный текст системный стиль
/// рисует цветом ButtonText, а тот попадает в тему всегда.
inline QToolButton *helpButton(const QString &text, QWidget *parent)
{
    auto *button = new QToolButton(parent);
    button->setText(QStringLiteral("?"));
    button->setCursor(Qt::PointingHandCursor);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    // Всплывающей подсказки по наведению намеренно нет: она бы гасла по
    // тому же таймеру, от которого мы уходим. Знак вопроса под курсором-
    // рукой и так читается как «нажми».
    button->setToolTip(QCoreApplication::translate("HelpButton", "Пояснение"));

    QObject::connect(button, &QToolButton::clicked, button, [button, text] {
        showHelpPopup(text, button);
    });

    return button;
}

/// Раздел настроек со знаком вопроса в правом верхнем углу.
///
/// Пояснение относится ко всему разделу, а не к отдельной строчке в нём,
/// и вешать его на что-то одно внутри — врать. Стоять же самому по себе
/// посреди пустой строки знак вопроса не может: без якоря он читается как
/// случайный значок. Место у заголовка — единственное, где видно, что он
/// про раздел целиком.
class HelpGroupBox : public QGroupBox {
public:
    HelpGroupBox(const QString &title, const QString &help, QWidget *parent = nullptr)
        : QGroupBox(title, parent)
        , m_help(helpButton(help, this))
    {
        m_help->raise();
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QGroupBox::resizeEvent(event);

        // Кладём кнопку на линию заголовка, у правого края рамки.
        const int side = m_help->sizeHint().height();
        m_help->resize(side, side);
        m_help->move(width() - side - 8, 0);
    }

private:
    QToolButton *m_help = nullptr;
};

} // namespace sp
