#pragma once

#include "tk/ui/overlays.h"

class QMenu;
class QSpinBox;

namespace radiobird::ui::model {
class PlayerTools;
} // namespace radiobird::ui::model

namespace radiobird::ui::player {

/// The minutes the sleep timer's menu offers, before Another time.
inline constexpr std::array<int, 5> kSleepChoices{15, 30, 45, 60, 120};

/// The sleep timer's menu: stop playing after a time, the time chosen ticked while the timer
/// runs, Another time, and Turn the timer off while it runs. `another` opens Another time.
QMenu* sleepMenu(model::PlayerTools& tools, QWidget* parent, std::function<void()> another);

/// Another time: the minutes, for a timer the menu does not offer.
class SleepTimeSheet : public tk::ui::Sheet
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(SleepTimeSheet)

public:
    SleepTimeSheet(model::PlayerTools& tools, QWidget* parent = nullptr);
    ~SleepTimeSheet() override;

    [[nodiscard]] QSpinBox* minutes() const { return m_minutes; }

private:
    model::PlayerTools& m_tools;
    QSpinBox* m_minutes;
};

} // namespace radiobird::ui::player
