#include "ui/player/alarm_sheet.h"

#include "tk/ui/buttons.h"
#include "tk/ui/choices.h"
#include "tk/ui/fields.h"
#include "tk/ui/icons.h"
#include "tk/ui/style.h"
#include "tk/ui/text.h"
#include "ui/parts/controls.h"
#include "ui/parts/text_lines.h"
#include "ui/player/player_parts.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QSignalBlocker>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobox::ui::player {

namespace {

// In px at the base text size, as the mock draws the sheet.
constexpr int kSheetWidth = 460;
constexpr int kTimeWidth = 84;
constexpr int kLoudnessWidth = 220;
constexpr int kLoudnessStep = 5;
constexpr int kLastHour = 23;
constexpr int kHalfDay = 12;
constexpr int kLastMinute = 59;

} // namespace

TwoDigitSpin::~TwoDigitSpin() = default;

QString TwoDigitSpin::textFromValue(int value) const
{
    return u"%1"_s.arg(value, 2, 10, QChar(u'0'));
}

HourSpin::~HourSpin() = default;

void HourSpin::setTwelveHours(bool twelve)
{
    m_twelve = twelve;
    // Writes the hour again in the new form.
    setValue(value());
    lineEdit()->setText(textFromValue(value()));
}

QString HourSpin::textFromValue(int value) const
{
    if (!m_twelve) {
        return u"%1"_s.arg(value, 2, 10, QChar(u'0'));
    }
    const int onClock = value % kHalfDay;
    return QString::number(onClock == 0 ? kHalfDay : onClock);
}

int HourSpin::valueFromText(const QString& text) const
{
    if (!m_twelve) {
        return QSpinBox::valueFromText(text);
    }
    const int onClock = text.trimmed().toInt() % kHalfDay;
    return onClock + (value() >= kHalfDay ? kHalfDay : 0);
}

QValidator::State HourSpin::validate(QString& input, int& pos) const
{
    if (!m_twelve) {
        return QSpinBox::validate(input, pos);
    }
    const QString text = input.trimmed();
    if (text.isEmpty()) {
        return QValidator::Intermediate;
    }
    bool number = false;
    const int n = text.toInt(&number);
    if (!number || text.size() > 2) {
        return QValidator::Invalid;
    }
    if (n >= 1 && n <= kHalfDay) {
        return QValidator::Acceptable;
    }
    return n == 0 ? QValidator::Intermediate : QValidator::Invalid;
}

AlarmSheet::AlarmSheet(model::PlayerTools& tools, const model::Stations& stations,
                       const model::Station& station, QWidget* parent)
    : Sheet(tr("Wake me with a station"), parent)
    , m_tools(tools)
    , m_hour(new HourSpin(this))
    , m_minute(new TwoDigitSpin(this))
    , m_half(new SegmentBox({QLocale().amText(), QLocale().pmText()}, 0, nullptr, this))
    , m_days(new DayPicker(this))
    , m_station(new QComboBox(this))
    , m_loudness(new LineSlider(kLoudnessWidth, this))
    , m_loudnessWords(new NumberLabel({}, Role::Body, this))
    , m_ramp(new Switch(tr("Start quietly and get louder over one minute"), {}, this))
{
    setObjectName(u"alarmSheet"_s);
    setWidthPx(kSheetWidth);
    const model::AlarmState alarm = tools.alarm();

    m_hour->setRange(0, kLastHour);
    m_hour->setWrapping(true);
    m_hour->setValue(alarm.time.hour());
    m_minute->setRange(0, kLastMinute);
    m_minute->setWrapping(true);
    m_minute->setValue(alarm.time.minute());
    auto* time = new QHBoxLayout;
    time->setSpacing(gap::related());
    for (auto [field, spin] : {std::pair<QString, QSpinBox*>{tr("Hour"), m_hour},
                               std::pair<QString, QSpinBox*>{tr("Minute"), m_minute}}) {
        spin->setFixedWidth(scaled(kTimeWidth));
        spin->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        auto* f = new Field(field, spin, this);
        f->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
        time->addWidget(f, 0, Qt::AlignBottom);
    }
    if (clockIn12Hours()) {
        // As the desktop's clock: 12, 1 to 11, then am or pm in its own words.
        m_hour->setTwelveHours(true);
        m_half->setCurrent(alarm.time.hour() >= kHalfDay ? 1 : 0);
        m_half->setAccessibleName(tr("am or pm"));
        time->addWidget(m_half, 0, Qt::AlignBottom);
        connect(m_half, &SegmentBox::currentChanged, this,
                [this](int half) { m_hour->setValue((m_hour->value() % kHalfDay) + (half * kHalfDay)); });
        connect(m_hour, &QSpinBox::valueChanged, this, [this](int hour) {
            const QSignalBlocker quiet(m_half);
            m_half->setCurrent(hour >= kHalfDay ? 1 : 0);
        });
    } else {
        delete m_half;
        m_half = nullptr;
    }
    time->addStretch(1);
    body()->addLayout(time);

    m_days->setDays(alarm.days);
    auto* days = new Field(tr("On"), m_days, this);
    body()->addWidget(days);

    // The alarm's own station first when it is not among the others.
    m_stations = stations;
    const model::Station want = station.isValid() ? station : alarm.station;
    if (want.isValid() && std::none_of(m_stations.cbegin(), m_stations.cend(),
                                       [&want](const model::Station& s) { return s.id == want.id; })) {
        m_stations.prepend(want);
    }
    int at = 0;
    for (int i = 0; i < m_stations.size(); ++i) {
        m_station->addItem(m_stations.at(i).name);
        if (m_stations.at(i).id == want.id) {
            at = i;
        }
    }
    m_station->setCurrentIndex(at);
    styleComboPopup(m_station);
    body()->addWidget(new Field(tr("Station"), m_station, this));

    auto* loudness = new QWidget(this);
    auto* row = new QHBoxLayout(loudness);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(gap::related());
    m_loudness->setRange(0, 100);
    m_loudness->setSingleStep(kLoudnessStep);
    m_loudness->setPageStep(kLoudnessStep * 2);
    m_loudness->setValue(alarm.volume);
    setTone(m_loudnessWords, Tone::Muted);
    row->addWidget(new Icon(u"volume-1"_s, Tone::Text, size::icon(), loudness));
    row->addWidget(m_loudness);
    row->addWidget(m_loudnessWords);
    row->addStretch(1);
    const auto words = [this](int value) {
        m_loudnessWords->setText(u"%1%"_s.arg(value));
        m_loudness->setToolTip(tk::ui::plainTip(u"%1%"_s.arg(value)));
    };
    words(alarm.volume);
    connect(m_loudness, &LineSlider::valueChanged, this, words);
    auto* loudnessField = new Field(tr("Loudness"), loudness, this);
    m_loudness->setAccessibleName(tr("Loudness"));
    body()->addWidget(loudnessField);

    m_ramp->setChecked(alarm.rampUp);
    body()->addWidget(m_ramp);
    body()->addWidget(new NoteBox(State::Note,
                                  tr("Radiobox must be running at that time, in the tray or its window, and the "
                                     "computer awake: it cannot wake a sleeping computer. If the computer wakes "
                                     "within ten minutes of the time, the alarm still rings."),
                                  {}, this));

    const FootButtons foot = setFoot(alarm.enabled ? tr("Save") : tr("Set alarm"));
    if (alarm.enabled) {
        m_turnOff = button(tr("Turn off"), tk::ui::Kind::Link, Size::Default, {}, this);
        m_turnOff->setObjectName(u"turnOff"_s);
        addFootLead(m_turnOff);
        connect(m_turnOff, &QPushButton::clicked, this, [this] {
            model::AlarmState off = m_tools.alarm();
            off.enabled = false;
            m_tools.setAlarm(off);
            Q_EMIT turnedOff();
            finish(true);
        });
    }
    connect(foot.primary, &QPushButton::clicked, this, [this] {
        const model::AlarmState wanted = chosen();
        m_tools.setAlarm(wanted);
        Q_EMIT set(wanted);
        finish(true);
    });
    connect(m_days, &DayPicker::daysChanged, this, &AlarmSheet::check);
    check();
}

AlarmSheet::~AlarmSheet() = default;

model::AlarmState AlarmSheet::chosen() const
{
    model::AlarmState alarm = m_tools.alarm();
    alarm.enabled = true;
    alarm.time = QTime(m_hour->value(), m_minute->value());
    alarm.days = m_days->days();
    alarm.station = m_stations.value(m_station->currentIndex());
    alarm.volume = m_loudness->value();
    alarm.rampUp = m_ramp->isChecked();
    return alarm;
}

void AlarmSheet::check()
{
    QString reason;
    if (m_stations.isEmpty()) {
        reason = tr("Add a favourite to wake with it.");
    } else if (m_days->days() == 0) {
        reason = tr("Choose a day.");
    }
    primaryButton()->setEnabled(reason.isEmpty());
    setFootLine(State::Note, reason);
}

} // namespace radiobox::ui::player
