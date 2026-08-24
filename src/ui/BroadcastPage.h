#pragma once

#include <QHash>
#include <QSet>
#include <QWidget>

class QCheckBox;
class QLabel;
class QPushButton;
class QSlider;
class QToolButton;
class QVBoxLayout;

namespace sp {

class BroadcastRouter;
class SourceCard;

/// The relay page: what goes from the computer into the microphone.
class BroadcastPage : public QWidget {
    Q_OBJECT

public:
    explicit BroadcastPage(BroadcastRouter *router, QWidget *parent = nullptr);

private Q_SLOTS:
    void refreshApps();
    void refreshState();

private:
    BroadcastRouter *m_router = nullptr;

    QPushButton *m_toggle      = nullptr;
    QLabel      *m_state       = nullptr;
    QLabel      *m_volumeLabel = nullptr;
    QLabel      *m_volumeValue = nullptr;
    QWidget     *m_volumeBar   = nullptr;
    QWidget     *m_lamp        = nullptr;
    QWidget     *m_meter       = nullptr;
    QSlider     *m_levelSlider = nullptr;
    QToolButton *m_resetButton = nullptr;
    QLabel      *m_empty       = nullptr;
    QVBoxLayout *m_appList     = nullptr;

    /// The cards live for as long as the application is sounding and are
    /// updated in place — otherwise the list twitches under the cursor.
    QHash<QString, SourceCard *> m_cards;
};

} // namespace sp
