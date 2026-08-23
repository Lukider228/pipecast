#include "ui/ShortcutsPage.h"

#include "core/Settings.h"
#include "input/HotkeyClient.h"
#include "input/KeyNames.h"
#include "ui/HelpButton.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

namespace sp {

namespace {

struct Gesture {
    const char *keys;
    const char *what;
};

/// То, что работает внутри окна и никаких настроек не требует.
/// Список руками, а не собранный из QShortcut: половина строк — про мышь,
/// и их всё равно неоткуда взять автоматически.
const Gesture kCheatSheet[] = {
    {QT_TRANSLATE_NOOP("ShortcutsPage", "Пробел"),
     QT_TRANSLATE_NOOP("ShortcutsPage", "Играть выбранный звук, а если он уже играет — пауза")},
    {QT_TRANSLATE_NOOP("ShortcutsPage", "Esc"),
     QT_TRANSLATE_NOOP("ShortcutsPage", "Остановить всё")},
    {QT_TRANSLATE_NOOP("ShortcutsPage", "F2"),
     QT_TRANSLATE_NOOP("ShortcutsPage", "Переименовать выбранный звук")},
    {QT_TRANSLATE_NOOP("ShortcutsPage", "Ctrl + F"),
     QT_TRANSLATE_NOOP("ShortcutsPage", "Перейти в поиск")},
    {QT_TRANSLATE_NOOP("ShortcutsPage", "Двойной щелчок"),
     QT_TRANSLATE_NOOP("ShortcutsPage", "Играть звук")},
    {QT_TRANSLATE_NOOP("ShortcutsPage", "Правая кнопка"),
     QT_TRANSLATE_NOOP("ShortcutsPage", "Прослушать себе в наушники, не отправляя собеседнику")},
    {QT_TRANSLATE_NOOP("ShortcutsPage", "Ctrl + колесо"),
     QT_TRANSLATE_NOOP("ShortcutsPage", "Громкость звука под курсором, шагами по 5 %")},
    {QT_TRANSLATE_NOOP("ShortcutsPage", "↑ в строке синтеза"),
     QT_TRANSLATE_NOOP("ShortcutsPage", "Вернуть последнюю произнесённую фразу")},
    {QT_TRANSLATE_NOOP("ShortcutsPage", "Перетаскивание"),
     QT_TRANSLATE_NOOP("ShortcutsPage", "Переставить плитку — в режиме правки")},
};

struct Action {
    const char *id;
    const char *title;
    const char *hint;
};

/// Действия, которые можно повесить на глобальную клавишу.
/// Идентификаторы совпадают с теми, что разбирает MainWindow.
const Action kActions[] = {
    {"stop-all", QT_TRANSLATE_NOOP("ShortcutsPage", "Остановить все звуки"),
     QT_TRANSLATE_NOOP("ShortcutsPage",
        "Единственное действие, которое не жалко повесить на голую клавишу: "
        "если оно сработает посреди набора текста, ничего страшного не случится.")},
    // «Играть выбранный звук» отсюда убрано намеренно: глобальная клавиша
    // нужна, когда окна Pipecast не видно, а тогда не видно и того, что
    // в нём выбрано. Для этого есть клавиши на конкретные звуки.
    {"pause-resume", QT_TRANSLATE_NOOP("ShortcutsPage", "Пауза и продолжение"), ""},
};

} // namespace

ShortcutsPage::ShortcutsPage(Settings *settings, HotkeyClient *hotkeys, QWidget *parent)
    : QWidget(parent)
    , m_settings(settings)
    , m_hotkeys(hotkeys)
{
    m_bindings = m_settings->hotkeyBindings();

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(buildCheatSheet());
    layout->addWidget(buildBindings());
    layout->addWidget(buildSoundBindings());
    layout->addStretch(1);

    if (m_hotkeys) {
        connect(m_hotkeys, &HotkeyClient::keyLearned, this, [this](int code, int mods) {
            if (m_learningRow >= 0) {
                applyBinding(m_learningRow, comboToString(code, mods));
                stopLearning();
            }
        });
        connect(m_hotkeys, &HotkeyClient::learnTimedOut, this, [this] { stopLearning(); });
        connect(m_hotkeys, &HotkeyClient::connected, this, &ShortcutsPage::refreshStatus);
        connect(m_hotkeys, &HotkeyClient::disconnected, this, &ShortcutsPage::refreshStatus);
    }

    refreshStatus();
}

QWidget *ShortcutsPage::buildCheatSheet()
{
    auto *group  = new QGroupBox(tr("Управление"), this);
    auto *layout = new QGridLayout(group);
    layout->setColumnStretch(1, 1);
    layout->setHorizontalSpacing(16);

    int row = 0;
    for (const Gesture &g : kCheatSheet) {
        auto *keys = new QLabel(QCoreApplication::translate("ShortcutsPage", g.keys), group);
        QFont bold = keys->font();
        bold.setBold(true);
        keys->setFont(bold);
        keys->setAlignment(Qt::AlignRight | Qt::AlignTop);

        auto *what = new QLabel(QCoreApplication::translate("ShortcutsPage", g.what), group);
        what->setWordWrap(true);

        layout->addWidget(keys, row, 0);
        layout->addWidget(what, row, 1);
        ++row;
    }

    return group;
}

QWidget *ShortcutsPage::buildBindings()
{
    auto *group  = new QGroupBox(tr("Глобальные клавиши"), this);
    auto *layout = new QVBoxLayout(group);

    // Num Lock. На уровне /dev/input его состояние на код клавиши не
    // влияет — «0 или Insert» решает раскладка слоем выше. Поэтому без
    // этой галочки нампад стрелял бы звуками и в играх, где им управляют
    // с выключенным Num Lock.
    m_numLockBox = new QCheckBox(tr("Цифровой блок — только при включённом Num Lock"), group);
    m_numLockBox->setChecked(m_settings->numpadNeedsNumLock());
    m_numLockBox->setToolTip(
        tr("В играх нампадом управляют — вертолётом, например, — и Num Lock там выключен.\n"
           "С этой галочкой звуки в такой момент не срабатывают."));
    connect(m_numLockBox, &QCheckBox::toggled, this, [this](bool on) {
        m_settings->setNumpadNeedsNumLock(on);
        if (m_hotkeys) {
            m_hotkeys->setNumpadNeedsNumLock(on);
        }
    });
    auto *numLockRow = new QWidget(group);
    auto *numLockLayout = new QHBoxLayout(numLockRow);
    numLockLayout->setContentsMargins(0, 0, 0, 0);
    numLockLayout->setSpacing(6);
    numLockLayout->addWidget(m_numLockBox);
    numLockLayout->addWidget(helpButton(
        tr("Полезно, если играешь с нампада: в играх им управляют, и Num Lock "
           "там выключен — без этой галочки каждое движение стреляло бы звуком.\n\n"
           "Состояние берётся с лампочки на клавиатуре. Она изредка расходится "
           "с системой, и тогда клавиши молчат без видимой причины. Лечится "
           "двойным нажатием Num Lock."), group));
    numLockLayout->addStretch(1);
    layout->addWidget(numLockRow);

    m_status = new QLabel(group);
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    m_installHint = new QLabel(group);
    m_installHint->setWordWrap(true);
    m_installHint->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_installHint->setText(
        tr("Служба не установлена. Поставить её можно так:\n"
           "    sudo ./scripts/install-hotkeyd.sh\n\n"
           "Она читает клавиатуру, поэтому работает от root — но наружу "
           "отдаёт только те клавиши, которые ты назначишь здесь."));
    layout->addWidget(m_installHint);

    auto *line = new QFrame(group);
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    layout->addWidget(line);

    // Список назначений в своём контейнере: он целиком гаснет, когда
    // служба не отвечает — назначать в этот момент нечего.
    m_bindingArea = new QWidget(group);
    auto *grid = new QGridLayout(m_bindingArea);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setColumnStretch(0, 1);
    layout->addWidget(m_bindingArea);

    int row = 0;
    for (const Action &a : kActions) {
        auto *title = new QLabel(QCoreApplication::translate("ShortcutsPage", a.title), m_bindingArea);

        auto *button = new QPushButton(m_bindingArea);
        button->setMinimumWidth(150);
        const int index = m_rows.size();
        connect(button, &QPushButton::clicked, this, [this, index] {
            if (m_learningRow == index) {
                stopLearning();
            } else {
                startLearning(index);
            }
        });

        auto *clear = new QPushButton(QStringLiteral("✕"), m_bindingArea);
        clear->setToolTip(tr("Убрать клавишу"));
        clear->setFixedWidth(32);
        connect(clear, &QPushButton::clicked, this, [this, index] {
            applyBinding(index, QString());
        });

        grid->addWidget(button, row, 1);
        grid->addWidget(clear, row, 2);

        const QString hint = QCoreApplication::translate("ShortcutsPage", a.hint);
        if (!hint.isEmpty()) {
            auto *titleRow = new QWidget(m_bindingArea);
            auto *titleLayout = new QHBoxLayout(titleRow);
            titleLayout->setContentsMargins(0, 0, 0, 0);
            titleLayout->setSpacing(6);
            titleLayout->addWidget(title);
            titleLayout->addWidget(helpButton(hint, m_bindingArea));
            titleLayout->addStretch(1);
            grid->addWidget(titleRow, row, 0);
        } else {
            grid->addWidget(title, row, 0);
        }

        m_rows.append({QString::fromLatin1(a.id), button, clear});
        refreshRow(m_rows.size() - 1);
        row += 1;
    }

    return group;
}

QWidget *ShortcutsPage::buildSoundBindings()
{
    auto *group = new HelpGroupBox(tr("Клавиши на звуки"),
        tr("Вешаются в режиме правки: правой кнопкой по плитке → "
           "«Горячая клавиша…».\n\n"
           "Клавиша срабатывает в любом окне и при этом продолжает "
           "печататься — это две стороны одного и того же. Поэтому бери "
           "цифровой блок или сочетание с Ctrl: повесив звук на голую "
           "букву, ты будешь запускать его каждый раз, когда её набираешь."),
        this);
    m_soundGroup = group;
    auto *layout = new QVBoxLayout(group);

    m_soundEmpty = new QLabel(tr("Пока ни одной."), group);
    layout->addWidget(m_soundEmpty);

    m_soundList = new QWidget(group);
    new QVBoxLayout(m_soundList);
    m_soundList->layout()->setContentsMargins(0, 0, 0, 0);

    // Своей прокрутки у списка нет намеренно. Она была, с потолком в 180
    // пикселей, и в неё влезало два бинда: дальше приходилось листать
    // крошечное окошко внутри окна. Прокручивается страница целиком —
    // одна полоса вместо двух вложенных.
    layout->addWidget(m_soundList);

    refreshSoundList();
    return group;
}

void ShortcutsPage::refreshSoundList()
{
    auto *box = qobject_cast<QVBoxLayout *>(m_soundList->layout());
    while (QLayoutItem *item = box->takeAt(0)) {
        delete item->widget();
        delete item;
    }

    const QString prefix = QString::fromLatin1(kSoundActionPrefix);

    QStringList actions;
    for (auto it = m_bindings.constBegin(); it != m_bindings.constEnd(); ++it) {
        if (it.key().startsWith(prefix)) {
            actions << it.key();
        }
    }
    std::sort(actions.begin(), actions.end());

    m_soundEmpty->setVisible(actions.isEmpty());

    for (const QString &actionId : actions) {
        const QString path  = actionId.mid(prefix.size());
        const QString combo = m_bindings.value(actionId);

        int code = 0;
        int mods = 0;
        parseCombo(combo, &code, &mods);

        auto *row    = new QWidget(m_soundList);
        auto *layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);

        // Показываем имя файла, а не весь путь: он длинный и в окно не лезет.
        auto *title = new QLabel(QFileInfo(path).completeBaseName(), row);
        title->setToolTip(path);

        auto *keyLabel = new QLabel(comboName(code, mods), row);
        QFont bold = keyLabel->font();
        bold.setBold(true);
        keyLabel->setFont(bold);

        auto *drop = new QPushButton(QStringLiteral("✕"), row);
        drop->setFixedWidth(32);
        drop->setToolTip(tr("Убрать клавишу"));
        connect(drop, &QPushButton::clicked, this, [this, actionId] {
            m_bindings.remove(actionId);
            m_settings->setHotkeyBindings(m_bindings);
            Q_EMIT bindingsChanged();
            refreshSoundList();
        });

        layout->addWidget(title, 1);
        layout->addWidget(keyLabel);
        layout->addWidget(drop);
        box->addWidget(row);
    }
}

QString ShortcutsPage::captureKey(HotkeyClient *hotkeys, QWidget *parent)
{
    if (!hotkeys || !hotkeys->isConnected()) {
        QMessageBox::information(parent, tr("Служба не отвечает"),
            tr("Сквозные клавиши требуют pipecast-hotkeyd.\n"
               "Включить и проверить: Настройки → Клавиши."));
        return {};
    }

    QDialog dialog(parent);
    dialog.setWindowTitle(tr("Нажми клавишу"));

    auto *layout = new QVBoxLayout(&dialog);
    auto *label  = new QLabel(tr("Нажми клавишу, которую хочешь назначить.\n"
                                 "Десять секунд, потом окно закроется само."), &dialog);
    label->setWordWrap(true);
    layout->addWidget(label);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, &dialog);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);

    QString result;
    QObject::connect(hotkeys, &HotkeyClient::keyLearned, &dialog,
                     [&dialog, &result](int code, int mods) {
        result = comboToString(code, mods);
        dialog.accept();
    });
    QObject::connect(hotkeys, &HotkeyClient::learnTimedOut, &dialog, &QDialog::reject);

    hotkeys->learnKey();
    dialog.exec();
    hotkeys->cancelLearn();

    return result;
}

bool ShortcutsPage::assignToSound(Settings *settings, HotkeyClient *hotkeys,
                                  const QString &soundPath, const QString &title,
                                  QWidget *parent)
{
    const QString combo = captureKey(hotkeys, parent);
    if (combo.isEmpty()) {
        return false;
    }

    const QString actionId = QString::fromLatin1(kSoundActionPrefix) + soundPath;

    QHash<QString, QString> bindings = settings->hotkeyBindings();

    // Одна клавиша — одно действие, иначе нажатие делало бы два дела разом.
    for (auto it = bindings.begin(); it != bindings.end();) {
        it = (it.value() == combo && it.key() != actionId) ? bindings.erase(it) : ++it;
    }
    bindings.insert(actionId, combo);
    settings->setHotkeyBindings(bindings);

    int code = 0;
    int mods = 0;
    parseCombo(combo, &code, &mods);
    QMessageBox::information(parent, tr("Назначено"),
        tr("«%1» теперь играет по %2.").arg(title, comboName(code, mods)));

    return true;
}

void ShortcutsPage::startLearning(int rowIndex)
{
    if (!m_hotkeys || !m_hotkeys->isConnected()) {
        return;
    }

    stopLearning();
    m_learningRow = rowIndex;
    m_rows[rowIndex].button->setText(tr("Нажми клавишу…"));
    m_hotkeys->learnKey();
}

void ShortcutsPage::stopLearning()
{
    if (m_learningRow < 0) {
        return;
    }

    const int row = m_learningRow;
    m_learningRow = -1;
    if (m_hotkeys) {
        m_hotkeys->cancelLearn();
    }
    refreshRow(row);
}

void ShortcutsPage::applyBinding(int rowIndex, const QString &combo)
{
    const QString actionId = m_rows.at(rowIndex).actionId;

    if (combo.isEmpty()) {
        m_bindings.remove(actionId);
    } else {
        // Одна клавиша — одно действие. Иначе нажатие делало бы два дела
        // сразу, и разобраться, почему, было бы нечем.
        for (auto it = m_bindings.begin(); it != m_bindings.end();) {
            it = (it.value() == combo && it.key() != actionId) ? m_bindings.erase(it) : ++it;
        }
        m_bindings.insert(actionId, combo);
    }

    m_settings->setHotkeyBindings(m_bindings);
    Q_EMIT bindingsChanged();

    for (int i = 0; i < m_rows.size(); ++i) {
        refreshRow(i);
    }
    // Клавишу могли отобрать у звука — список внизу об этом ещё не знает.
    refreshSoundList();
}

void ShortcutsPage::refreshRow(int rowIndex)
{
    const Row     &row   = m_rows.at(rowIndex);
    const QString  combo = m_bindings.value(row.actionId);

    int code = 0;
    int mods = 0;
    if (!combo.isEmpty() && parseCombo(combo, &code, &mods)) {
        row.button->setText(comboName(code, mods));
    } else {
        row.button->setText(tr("не назначена"));
    }
    row.clear->setEnabled(!combo.isEmpty());
}

void ShortcutsPage::refreshStatus()
{
    const bool installed = HotkeyClient::serviceInstalled();
    const bool live      = m_hotkeys && m_hotkeys->isConnected();

    m_installHint->setVisible(!installed);
    m_numLockBox->setEnabled(live);
    m_bindingArea->setEnabled(live);
    m_soundGroup->setEnabled(live);

    if (live) {
        m_status->setText(tr("Служба работает. Клавиши срабатывают и при этом "
                             "продолжают печататься."));
    } else if (installed) {
        m_status->setText(tr("Служба установлена, но не отвечает. Проверь: "
                             "systemctl status pipecast-hotkeyd"));
    } else {
        m_status->setText(tr("Без службы глобальные клавиши не работают — "
                             "внутри окна остаётся всё, что перечислено выше."));
    }

    setControlsEnabled(live);
}

void ShortcutsPage::setControlsEnabled(bool enabled)
{
    for (const Row &row : m_rows) {
        row.button->setEnabled(enabled);
        row.clear->setEnabled(enabled && !m_bindings.value(row.actionId).isEmpty());
    }
}

} // namespace sp
