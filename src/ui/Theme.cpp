#include "ui/Theme.h"

#include <QCoreApplication>

namespace sp {
namespace Theme {
namespace {

/// Схемы подобраны так, чтобы каждая читалась и на тёмном, и на светлом
/// фоне. Слишком тёмные и слишком бледные акценты сюда не попали: первые
/// сливаются с тёмной темой, вторые — со светлой.
const QList<Scheme> kSchemes = {
    {"violet", QT_TRANSLATE_NOOP("Theme", "Фиолетовая"), "#6C5CE7"},
    {"ocean",  QT_TRANSLATE_NOOP("Theme", "Океан"),      "#1E9AF0"},
    {"mint",   QT_TRANSLATE_NOOP("Theme", "Мята"),       "#12B886"},
    {"amber",  QT_TRANSLATE_NOOP("Theme", "Янтарь"),     "#E8A317"},
    {"coral",  QT_TRANSLATE_NOOP("Theme", "Коралл"),     "#F0555F"},
    {"orchid", QT_TRANSLATE_NOOP("Theme", "Орхидея"),    "#D45BC8"},
    {"steel",  QT_TRANSLATE_NOOP("Theme", "Сталь"),      "#7A8AA0"},
};

QString g_current = QStringLiteral("violet");

const Scheme &currentSchemeRef()
{
    for (const Scheme &s : kSchemes) {
        if (g_current == QLatin1String(s.id)) {
            return s;
        }
    }
    return kSchemes.first();
}

/// Строка вида «108, 92, 231» — для rgba() в таблице стилей.
QString rgbList(const QColor &c)
{
    return QStringLiteral("%1, %2, %3").arg(c.red()).arg(c.green()).arg(c.blue());
}

} // namespace

const QList<Scheme> &schemes()
{
    return kSchemes;
}

void setScheme(const QString &id)
{
    for (const Scheme &s : kSchemes) {
        if (id == QLatin1String(s.id)) {
            g_current = id;
            return;
        }
    }
    g_current = QLatin1String(kSchemes.first().id);
}

QString currentScheme()
{
    return g_current;
}

QColor accent()
{
    return QColor(QLatin1String(currentSchemeRef().hex));
}

QColor accentHover()
{
    // Светлее основного, но не выбеленный: подсветка должна читаться как
    // тот же цвет, а не как другой.
    return accent().lighter(118);
}

QColor accentPressed()
{
    return accent().darker(112);
}

QPalette tunedPalette(const QPalette &base)
{
    QPalette palette = base;

    // Только выделение. Фон и текст остаются от темы рабочего стола:
    // приложение должно быть к месту и в тёмном, и в светлом окружении.
    palette.setColor(QPalette::Highlight, accent());
    palette.setColor(QPalette::HighlightedText, Qt::white);
    // Неактивное окно — тот же цвет, но приглушённый: иначе выделение
    // пропадает совсем, стоит переключиться на другое окно.
    QColor dimmed = accent();
    dimmed.setAlphaF(0.55f);
    palette.setColor(QPalette::Inactive, QPalette::Highlight, dimmed);
    palette.setColor(QPalette::Inactive, QPalette::HighlightedText, Qt::white);

    return palette;
}

QString applicationStyleSheet()
{
    const QString hex     = accent().name();
    const QString hover   = accentHover().name();
    const QString rgb     = rgbList(accent());

    return QStringLiteral(R"(
        /* --- ползунки громкости --- */
        /* Полупрозрачный серый, а не palette(alternate-base): тот на
           тёмной теме почти совпадает с фоном, и незаполненная часть
           дорожки пропадала — ползунок выглядел обрубленным. */
        QSlider::groove:horizontal {
            height: 5px;
            border-radius: 2px;
            background: rgba(128, 128, 128, 0.35);
        }
        QSlider::sub-page:horizontal {
            height: 5px;
            border-radius: 2px;
            background: %1;
        }
        QSlider::handle:horizontal {
            width: 14px;
            height: 14px;
            margin: -5px 0;
            border-radius: 7px;
            background: %2;
        }
        QSlider::handle:horizontal:hover   { background: %2; }
        QSlider::handle:horizontal:pressed { background: %1; }

        /* --- поле поиска --- */
        QLineEdit {
            border: 1px solid palette(mid);
            border-radius: 8px;
            padding: 5px 8px;
            selection-background-color: %1;
        }
        QLineEdit:hover { border-color: rgba(%3, 0.6); }
        QLineEdit:focus { border-color: %1; }

        /* --- кнопки панели ---
           Наведение красится акцентом, а не palette(alternate-base):
           тот на тёмной теме неотличим от фона, и кнопки выглядели
           неживыми — непонятно, нажимается ли вообще. */
        QToolButton {
            border: none;
            border-radius: 6px;
            padding: 4px;
        }
        QToolButton:hover   { background: rgba(%3, 0.30); }
        QToolButton:pressed { background: rgba(%3, 0.55); }
        QToolButton:checked { background: rgba(%3, 0.45); }

        /* Флажки намеренно не трогаем.
           Стоит задать ::indicator хоть одно свойство — Qt перестаёт
           рисовать его сам, и нужно выкладывать собственную галочку.
           Без неё получился невидимый квадрат в снятом состоянии и
           пустой фиолетовый в поставленном. Системный флажок и так
           берёт цвета темы и выглядит правильно. */

        /* --- список звуков --- */
        QListView {
            border: none;
            background: palette(base);
            outline: none;
        }

        /* --- красная кнопка ---
           Единственное место, где цвет не следует за схемой, и это
           намеренно: она должна выглядеть как то, что просто так не
           нажимают, в любой схеме. */
        QToolButton#nuclearButton {
            font-size: 18px;
            padding: 2px 8px;
            border-radius: 8px;
            border: 1px solid #7A2020;
            color: #E06060;
            background: transparent;
        }
        QToolButton#nuclearButton:hover {
            border-color: #C03030;
            color: #FF7070;
            background: rgba(200, 40, 40, 0.20);
        }
        QToolButton#nuclearButton:checked {
            background: #C0392B;
            border-color: #FF6B6B;
            color: #FFFFFF;
        }
    )").arg(hex, hover, rgb);
}

} // namespace Theme
} // namespace sp
