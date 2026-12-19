#pragma once

#include "tk/ui/overlays.h"
#include "ui/model/player_tools.h"
#include "ui/model/station.h"

#include <QSpinBox>

class QComboBox;
class QLabel;

namespace tk::ui {
class Switch;
} // namespace tk::ui

namespace radiobird::ui {
class LineSlider;
} // namespace radiobird::ui

namespace radiobird::ui::player {

class DayPicker;

/// A spin box that writes its number with two digits: "06".
class TwoDigitSpin : public QSpinBox
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(TwoDigitSpin)

public:
    using QSpinBox::QSpinBox;
    ~TwoDigitSpin() override;

protected:
    [[nodiscard]] QString textFromValue(int value) const override;
};

/// Wake me with a station: the time, the days, the station, how loud, and the slow start.
/// Set alarm for a new one; Save and Turn off for one that is set.
class AlarmSheet : public tk::ui::Sheet
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(AlarmSheet)

public:
    /// `stations` to choose from; `station`, when valid, is the one chosen (Wake me with this
    /// station).
    AlarmSheet(model::PlayerTools& tools, const model::Stations& stations, const model::Station& station,
               QWidget* parent = nullptr);
    ~AlarmSheet() override;

    /// What the sheet holds now, as it would be set.
    [[nodiscard]] model::AlarmState chosen() const;

    [[nodiscard]] QSpinBox* hour() const { return m_hour; }
    [[nodiscard]] QSpinBox* minute() const { return m_minute; }
    [[nodiscard]] DayPicker* days() const { return m_days; }
    [[nodiscard]] QComboBox* station() const { return m_station; }
    [[nodiscard]] LineSlider* loudness() const { return m_loudness; }
    [[nodiscard]] tk::ui::Switch* rampUp() const { return m_ramp; }
    [[nodiscard]] QPushButton* turnOff() const { return m_turnOff; }

Q_SIGNALS:
    /// Set alarm or Save.
    void set(const radiobird::ui::model::AlarmState& alarm);
    void turnedOff();

private:
    void check();

    model::PlayerTools& m_tools;
    model::Stations m_stations;
    TwoDigitSpin* m_hour;
    TwoDigitSpin* m_minute;
    DayPicker* m_days;
    QComboBox* m_station;
    LineSlider* m_loudness;
    QLabel* m_loudnessWords;
    tk::ui::Switch* m_ramp;
    QPushButton* m_turnOff = nullptr;
};

} // namespace radiobird::ui::player
