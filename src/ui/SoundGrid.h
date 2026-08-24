#pragma once

#include <QHash>
#include <QList>
#include <QScrollArea>
#include <QString>

class QPropertyAnimation;

namespace sp {

class SoundTile;

/// Данные одной плитки. Сетка не знает про библиотеку — ей отдают
/// готовый список, а она отвечает за раскладку, перетаскивание и вид.
struct GridItem {
    QString path;
    QString title;
    QString duration;
    bool    hasCue = false;
    int     gainPercent = 100;
    /// Назначенная клавиша, например «Num 6». Пусто — не назначена.
    QString shortcut;
    /// Своя картинка звука. Пусто — рисуется первая буква.
    QString imagePath;
};

/// Сетка звуков со своей раскладкой и перетаскиванием.
///
/// Написана вместо QListView намеренно. Тот в режиме иконок не умеет
/// ни таскать плитку за курсором, ни расступаться под ней, ни двигать
/// соседей плавно — оттуда и брались «непонятно, куда переместилось»
/// и вечный лишний столбец у правого края.
///
/// Здесь всё это своё: позиции считаются вручную, каждая плитка —
/// отдельный виджет, а перестановки анимируются, как перетаскивание
/// значков на телефоне.
class SoundGrid : public QScrollArea {
    Q_OBJECT

public:
    /// Минимальная ширина плитки. Колонок будет столько, сколько таких
    /// влезет, а лишние пиксели раздаются колонкам поровну — поэтому
    /// сетка всегда занимает всю ширину без остатка.
    /// Вид плиток.
    ///
    /// Строки — то, с чего начинали: имя во всю ширину, пометки справа.
    /// Хороши, когда звуков много и различают их по названию.
    ///
    /// Квадраты — как на пультах вроде Voicemod: крупные кнопки с
    /// картинкой. Хороши, когда звуков десятка два и узнают их в лицо.
    enum class Style { Rows, Squares };

    void setStyle(Style style);
    Style style() const { return m_style; }

    static constexpr int kGap = 8;

    /// Размеры зависят от вида, поэтому это методы, а не константы.
    int minTileWidth() const { return m_style == Style::Squares ? 104 : 190; }
    int tileHeight()   const { return m_style == Style::Squares ? 112 : 44; }

    explicit SoundGrid(QWidget *parent = nullptr);

    void setItems(const QList<GridItem> &items);

    /// Обновить показанную клавишу у одной плитки, не пересобирая сетку.
    /// Пересборка двигает плитки под курсором и съедает щелчки.
    void updateShortcut(const QString &path, const QString &text);
    /// Сменить картинку одной плитки, не пересобирая сетку.
    void updateImage(const QString &path, const QString &imagePath);

    /// Порядок путей в том виде, в каком они сейчас лежат.
    QStringList order() const;

    /// Обновить длину одной плитки, ничего не перекладывая.
    ///
    /// Пересборка сетки ради одной цифры двигала плитки под курсором:
    /// длительность становится известна через миг после первого нажатия,
    /// и следующий щелчок попадал уже в переехавшую плитку.
    void updateDuration(const QString &path, const QString &duration);
    void updateGain(const QString &path, int percent);

    void setPlayingPath(const QString &path);
    void setSelectedPath(const QString &path);
    QString selectedPath() const { return m_selected; }

    /// В режиме редактирования плитки таскаются и переименовываются,
    /// а не играют.
    void setEditMode(bool on);
    bool isEditMode() const { return m_editMode; }

Q_SIGNALS:
    /// Двойной щелчок (или одиночный в обычном режиме по кнопке «играть»).
    void activated(const QString &path);
    void selectionChanged(const QString &path);
    void renameRequested(const QString &path);
    /// ПКМ вне режима правки: прослушать только в наушники.
    void previewRequested(const QString &path);
    /// Колесо над плиткой: изменить её персональную громкость.
    void gainStepRequested(const QString &path, int step);
    void moveToCategoryRequested(const QString &path);
    /// «Горячая клавиша…» в меню плитки: повесить клавишу на этот звук.
    void shortcutRequested(const QString &path);
    /// «Картинка…» в меню плитки.
    void imageRequested(const QString &path);
    /// Пользователь закончил перетаскивание и порядок изменился.
    void orderChanged(const QStringList &paths);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    int columnCount() const;
    int tileWidth() const;
    QPoint slotPosition(int index) const;
    /// Индекс ячейки, в которую попадает точка внутри полотна.
    int slotAt(const QPoint &point) const;

    void relayout(bool animated);
    void updateCanvasHeight();

    void beginDrag(SoundTile *tile, const QPoint &grabOffset);
    void updateDrag(const QPoint &canvasPos);
    void endDrag();

    QWidget          *m_canvas = nullptr;
    Style m_style = Style::Rows;
    QList<SoundTile *> m_tiles;
    QHash<SoundTile *, QPropertyAnimation *> m_animations;

    QString m_selected;
    QString m_playing;
    bool    m_editMode = false;

    // --- состояние перетаскивания -----------------------------------------
    SoundTile *m_dragTile   = nullptr;
    QPoint     m_grabOffset;
    QPoint     m_pressPoint;
    SoundTile *m_pressTile  = nullptr;
    int        m_dragIndex  = -1;
    bool       m_orderDirty = false;
};

} // namespace sp
