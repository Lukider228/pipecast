#pragma once

#include <QScrollArea>
#include <QStringList>

class QHBoxLayout;
class QToolButton;
class QButtonGroup;

namespace sp {

/// Горизонтальная полоса категорий — как папки в Telegram.
///
/// Порядок вкладок не алфавитный, а по смыслу: «Основная папка» первой,
/// потому что это основной рабочий список, дальше подпапки-наборы, а
/// «Все» — последней. Она нужна редко, для поиска по всему сразу, и не
/// должна быть тем, что открывается по умолчанию.
///
/// На вкладку можно перетащить звук — файл переедет в эту папку.
class CategoryBar : public QScrollArea {
    Q_OBJECT

public:
    /// Мим-тип для перетаскивания звуков внутри приложения.
    /// Данные — пути файлов, по одному на строку.
    static constexpr const char *kMimeType = "application/x-pipecast-sound";

    explicit CategoryBar(QWidget *parent = nullptr);

    /// Задать список вкладок. `counts` — сколько звуков в каждой,
    /// подписывается рядом с названием.
    ///
    /// `root` — подпись корневой папки, ставится первой.
    /// `all` — подпись «все категории», ставится последней.
    void setCategories(const QString &root, const QStringList &categories,
                       const QHash<QString, int> &counts, const QString &all);

    /// Пустая строка — выбрано «Все».
    QString currentCategory() const { return m_current; }
    void setCurrentCategory(const QString &category);

    QSize sizeHint() const override;

Q_SIGNALS:
    void categoryChanged(const QString &category);

    /// На вкладку `category` перетащили звуки с путями `paths`.
    /// Пустая категория означает «Все» — туда бросать нельзя, сигнал
    /// для неё не приходит.
    void soundsDropped(const QString &category, const QStringList &paths);

    /// Правый клик по вкладке: пункты меню категории.
    void renameRequested(const QString &category);
    void moveRequested(const QString &category, int delta);
    void openFolderRequested(const QString &category);
    /// Нажали «+» — создать новую категорию (подпапку).
    void addCategoryRequested();

protected:
    void wheelEvent(QWheelEvent *event) override;

private:
    QToolButton *addTab(const QString &label, const QString &category, int count);
public:
    /// Пересобрать стили под новую цветовую схему.
    void applyStyle();

private:

    QWidget      *m_content = nullptr;
    QHBoxLayout  *m_layout  = nullptr;
    QButtonGroup *m_group   = nullptr;

    /// Пустая строка здесь означает «Все», поэтому «ещё не выбирали»
    /// приходится отмечать отдельным флагом.
    QString m_current;
    bool    m_hasCurrent = false;
    QString m_allLabel;
    QString m_rootLabel;
};

} // namespace sp
