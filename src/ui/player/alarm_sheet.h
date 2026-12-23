#pragma once

#include "tk/ui/overlays.h"
#include "ui/model/player_tools.h"
#include "ui/model/station.h"

#include <QSpinBox>

class QComboBox;
class QLabel;

namespace tk::ui {
class SegmentBox;
class Switch;
} // namespace tk::ui

namespace radiobox::ui {
class LineSlider;
} // namespace radiobox::ui

namespace radiobox::ui::player {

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

/// The alarm's hour, 0 to 23 as a value. On a 12-hour clock it shows 12, 1 to 11, and what is
/// typed keeps the half of the day it is in; the am/pm choice beside it moves between halves.
class HourSpin : public QSpinBox
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(HourSpin)

public:
    using QSpinBox::QSpinBox;
    ~HourSpin() override;

    void setTwelveHours(bool twelve);
    [[nodiscard]] bool twelveHours() const { return m_twelve; }

protected:
    [[nodiscard]] QString textFromValue(int value) const override;
    [[nodiscard]] int valueFromText(const QString& text) const override;
    QValidator::State validate(QString& input, int& pos) const override;

private:
    bool m_twelve = false;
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

    [[nodiscard]] HourSpin* hour() const { return m_hour; }
    /// am or pm, on a 12-hour clock only; null otherwise.
    [[nodiscard]] tk::ui::SegmentBox* half() const { return m_half; }
    [[nodiscard]] QSpinBox* minute() const { return m_minute; }
    [[nodiscard]] DayPicker* days() const { return m_days; }
    [[nodiscard]] QComboBox* station() const { return m_station; }
    [[nodiscard]] LineSlider* loudness() const { return m_loudness; }
    [[nodiscard]] tk::ui::Switch* rampUp() const { return m_ramp; }
    [[nodiscard]] QPushButton* turnOff() const { return m_turnOff; }

Q_SIGNALS:
    /// Set alarm or Save.
    void set(const radiobox::ui::model::AlarmState& alarm);
    void turnedOff();

private:
    void check();

    model::PlayerTools& m_tools;
    model::Stations m_stations;
    HourSpin* m_hour;
    TwoDigitSpin* m_minute;
    /// Made right after the minute, so Tab reaches it next.
    tk::ui::SegmentBox* m_half;
    DayPicker* m_days;
    QComboBox* m_station;
    LineSlider* m_loudness;
    QLabel* m_loudnessWords;
    tk::ui::Switch* m_ramp;
    QPushButton* m_turnOff = nullptr;
};

} // namespace radiobox::ui::player
