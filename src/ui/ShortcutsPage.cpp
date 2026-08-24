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

/// What works inside the window and needs no setting up. The list is
/// written by hand rather than gathered from QShortcut: half the rows are
/// about the mouse, and there is nowhere to get those automatically
/// anyway.
const Gesture kCheatSheet[] = {
    {QT_TRANSLATE_NOOP("ShortcutsPage", "Space"),
     QT_TRANSLATE_NOOP("ShortcutsPage", "Play the selected sound, or pause it if it is already playing")},
    {QT_TRANSLATE_NOOP("ShortcutsPage", "Esc"),
     QT_TRANSLATE_NOOP("ShortcutsPage", "Stop everything")},
    {QT_TRANSLATE_NOOP("ShortcutsPage", "F2"),
     QT_TRANSLATE_NOOP("ShortcutsPage", "Rename the selected sound")},
    {QT_TRANSLATE_NOOP("ShortcutsPage", "Ctrl + F"),
     QT_TRANSLATE_NOOP("ShortcutsPage", "Jump to the search box")},
    {QT_TRANSLATE_NOOP("ShortcutsPage", "Double click"),
     QT_TRANSLATE_NOOP("ShortcutsPage", "Play the sound")},
    {QT_TRANSLATE_NOOP("ShortcutsPage", "Right button"),
     QT_TRANSLATE_NOOP("ShortcutsPage", "Listen in your own headphones without sending it to the other end")},
    {QT_TRANSLATE_NOOP("ShortcutsPage", "Ctrl + wheel"),
     QT_TRANSLATE_NOOP("ShortcutsPage", "The volume of the sound under the cursor, in steps of 5 %")},
    {QT_TRANSLATE_NOOP("ShortcutsPage", "↑ in the speech bar"),
     QT_TRANSLATE_NOOP("ShortcutsPage", "Bring back the phrase spoken last")},
    {QT_TRANSLATE_NOOP("ShortcutsPage", "Dragging"),
     QT_TRANSLATE_NOOP("ShortcutsPage", "Rearrange a tile — in editing mode")},
};

struct Action {
    const char *id;
    const char *title;
    const char *hint;
};

/// The actions that can be bound to a global key.
/// The ids match the ones MainWindow parses.
const Action kActions[] = {
    {"stop-all", QT_TRANSLATE_NOOP("ShortcutsPage", "Stop all sounds"),
     QT_TRANSLATE_NOOP("ShortcutsPage",
        "The one action worth binding to a bare key: if it fires in the middle "
        "of typing, nothing terrible happens.")},
    // "Play the selected sound" was deliberately taken out of here: a
    // global key is wanted when the Pipecast window is out of sight, and
    // then so is whatever is selected in it. Keys bound to particular
    // sounds are there for that.
    {"pause-resume", QT_TRANSLATE_NOOP("ShortcutsPage", "Pause and resume"), ""},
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
    auto *group  = new QGroupBox(tr("Controls"), this);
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
    auto *group  = new QGroupBox(tr("Global keys"), this);
    auto *layout = new QVBoxLayout(group);

    // Num Lock. At the /dev/input level its state does not affect the key
    // code — "0 or Insert" is decided by a layer above. So without this
    // check box the numpad would fire sounds in games too, where it is
    // used for steering with Num Lock off.
    m_numLockBox = new QCheckBox(tr("Numeric keypad — only with Num Lock on"), group);
    m_numLockBox->setChecked(m_settings->numpadNeedsNumLock());
    m_numLockBox->setToolTip(
        tr("People steer with the numpad in games — a helicopter, for instance — and "
           "Num Lock is off there.\n"
           "With this ticked, sounds do not fire at such moments."));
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
        tr("Useful if you play using the numpad: games steer with it, and Num Lock "
           "is off there — without this, every movement would fire a sound.\n\n"
           "The state is read from the light on the keyboard. Now and then it "
           "disagrees with the system, and the keys then stay silent for no visible "
           "reason. Pressing Num Lock twice cures it."), group));
    numLockLayout->addStretch(1);
    layout->addWidget(numLockRow);

    m_status = new QLabel(group);
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    m_installHint = new QLabel(group);
    m_installHint->setWordWrap(true);
    m_installHint->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_installHint->setText(
        tr("The service is not installed. It can be installed like this:\n"
           "    sudo ./scripts/install-hotkeyd.sh\n\n"
           "It reads the keyboard, so it runs as root — but the only keys it gives "
           "out are the ones you assign here."));
    layout->addWidget(m_installHint);

    auto *line = new QFrame(group);
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    layout->addWidget(line);

    // The list of assignments has a container of its own: the whole thing
    // goes dim when the service does not answer — there is nothing to
    // assign at that point.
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
        clear->setToolTip(tr("Remove the key"));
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
    auto *group = new HelpGroupBox(tr("Keys bound to sounds"),
        tr("They are bound in editing mode: right-click a tile → "
           "\"Hotkey…\".\n\n"
           "A key fires in any window and carries on typing at the same time — "
           "those are two sides of one thing. So take the numeric keypad or a "
           "combination with Ctrl: bind a sound to a bare letter and you will "
           "fire it every time you type that letter."),
        this);
    m_soundGroup = group;
    auto *layout = new QVBoxLayout(group);

    m_soundEmpty = new QLabel(tr("None yet."), group);
    layout->addWidget(m_soundEmpty);

    m_soundList = new QWidget(group);
    new QVBoxLayout(m_soundList);
    m_soundList->layout()->setContentsMargins(0, 0, 0, 0);

    // The list deliberately has no scrolling of its own. It did have,
    // with a ceiling of 180 pixels, and two bindings fitted into it: past
    // that you had to scroll a tiny window inside the window. The page
    // scrolls as a whole — one bar instead of two nested ones.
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

        // We show the file name rather than the whole path: it is long
        // and does not fit in the window.
        auto *title = new QLabel(QFileInfo(path).completeBaseName(), row);
        title->setToolTip(path);

        auto *keyLabel = new QLabel(comboName(code, mods), row);
        QFont bold = keyLabel->font();
        bold.setBold(true);
        keyLabel->setFont(bold);

        auto *drop = new QPushButton(QStringLiteral("✕"), row);
        drop->setFixedWidth(32);
        drop->setToolTip(tr("Remove the key"));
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
        QMessageBox::information(parent, tr("The service is not answering"),
            tr("Pass-through keys require pipecast-hotkeyd.\n"
               "Switch it on and check it under Settings → Keys."));
        return {};
    }

    QDialog dialog(parent);
    dialog.setWindowTitle(tr("Press a key"));

    auto *layout = new QVBoxLayout(&dialog);
    auto *label  = new QLabel(tr("Press the key you want to assign.\n"
                                 "Ten seconds, then the window closes by itself."), &dialog);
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

    // One key, one action — otherwise a press would do two things at
    // once.
    for (auto it = bindings.begin(); it != bindings.end();) {
        it = (it.value() == combo && it.key() != actionId) ? bindings.erase(it) : ++it;
    }
    bindings.insert(actionId, combo);
    settings->setHotkeyBindings(bindings);

    int code = 0;
    int mods = 0;
    parseCombo(combo, &code, &mods);
    QMessageBox::information(parent, tr("Assigned"),
        tr("\"%1\" now plays on %2.").arg(title, comboName(code, mods)));

    return true;
}

void ShortcutsPage::startLearning(int rowIndex)
{
    if (!m_hotkeys || !m_hotkeys->isConnected()) {
        return;
    }

    stopLearning();
    m_learningRow = rowIndex;
    m_rows[rowIndex].button->setText(tr("Press a key…"));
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
        // One key, one action. Otherwise a press would do two things at
        // once, with nothing to work out why with.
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
    // A key may have been taken away from a sound — the list below does
    // not know about it yet.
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
        row.button->setText(tr("not assigned"));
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
        m_status->setText(tr("The service is running. The keys fire and carry on "
                             "typing at the same time."));
    } else if (installed) {
        m_status->setText(tr("The service is installed but is not answering. Check: "
                             "systemctl status pipecast-hotkeyd"));
    } else {
        m_status->setText(tr("Without the service the global keys do not work — "
                             "everything listed above still works inside the window."));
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
