#include "ui/shell/playing_bar.h"

#include "tk/ui/buttons.h"
#include "tk/ui/icons.h"
#include "tk/ui/progress.h"
#include "tk/ui/style.h"
#include "tk/ui/surfaces.h"
#include "tk/ui/text.h"
#include "tk/ui/tokens.h"
#include "ui/parts/controls.h"
#include "ui/parts/station_art.h"
#include "ui/parts/text_lines.h"
#include "ui/player/player_text.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QToolButton>
#include <QToolTip>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace tk::ui;
using Phase = radiobox::ui::model::PlayingState::Phase;

namespace radiobox::ui {

namespace {

// In px at the base text size, as the mocks draw the bar.
constexpr int kHeight = 80;
constexpr int kPadX = 16;
constexpr int kArt = 48;
constexpr int kLinesGap = 5;
constexpr int kAlertGap = 6;
constexpr int kMidGap = 7;
constexpr int kPlay = 44;
constexpr int kVolume = 110;
constexpr int kSecondsInMinute = 60;
constexpr int kSecondsInHour = 3600;

QString clock(int seconds)
{
    const int h = seconds / kSecondsInHour;
    const int m = (seconds % kSecondsInHour) / kSecondsInMinute;
    const int s = seconds % kSecondsInMinute;
    const QString ms = u"%1:%2"_s.arg(m, 2, 10, QChar(u'0')).arg(s, 2, 10, QChar(u'0'));
    return h > 0 ? u"%1:%2"_s.arg(h).arg(ms) : ms;
}

QToolButton* flat(const QString& icon, const QString& tip, const QKeySequence& key, QWidget* parent)
{
    return iconButton(icon, tip, key, tk::ui::Kind::Flat, Size::Default, parent);
}

void retip(QAbstractButton* button, const QString& icon, const QString& name, const QKeySequence& key)
{
    button->setToolTip(tipWithKey(name, key));
    button->setAccessibleName(name);
    setButtonIcon(button, icon);
}

// The speaker draws the level: no wave when quiet, one in the middle, two when loud, the X when
// muted or at nothing (owner, 2026-12-21).
QString volumeGlyph(int volume, bool muted)
{
    if (muted || volume <= 0) {
        return u"volume-x"_s;
    }
    if (volume <= 33) {
        return u"volume"_s;
    }
    return volume <= 66 ? u"volume-1"_s : u"volume-2"_s;
}

QHBoxLayout* rowOf(QWidget* holder, int spacing)
{
    auto* row = new QHBoxLayout(holder);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(spacing);
    return row;
}

} // namespace

PlayingBar::PlayingBar(QWidget* parent)
    : QWidget(parent)
    , m_who(new QWidget(this))
    , m_mid(new QWidget(this))
    , m_ext(new QWidget(this))
{
    setObjectName(u"playingBar"_s);
    setAccessibleName(tr("Playing"));
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    buildWho();
    buildMid();
    buildExt();
    connect(notifier(), &StyleNotifier::scaleChanged, this, [this] {
        updateGeometry();
        place();
    });
    refresh();
}

PlayingBar::~PlayingBar() = default;

void PlayingBar::buildWho()
{
    QHBoxLayout* row = rowOf(m_who, gap::items());
    m_idleTile = new IconTile(u"radio"_s, kArt, false, m_who);
    m_art = new StationArt(kArt, m_who);
    m_name = new Line({}, Role::BodyStrong, Tone::Text, leading::kBar, m_who);
    m_sub = new Line({}, Role::Small, Tone::Muted, leading::kBar, m_who);
    for (Line* line : {m_name, m_sub}) {
        line->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    }
    m_alert = new Icon(u"circle-alert"_s, Tone::Danger, size::icon(), m_who);
    auto* second = new QHBoxLayout;
    second->setSpacing(scaled(kAlertGap));
    second->addWidget(m_alert);
    second->addWidget(m_sub, 1);
    auto* lines = new QVBoxLayout;
    lines->setSpacing(scaled(kLinesGap));
    lines->addWidget(m_name);
    lines->addLayout(second);
    m_heart = heartButton(Size::Default, m_who);
    m_tryAgain = button(tr("Try again"), tk::ui::Kind::Default, Size::Small, {}, m_who);
    row->addWidget(m_idleTile);
    row->addWidget(m_art);
    row->addLayout(lines, 0);
    // The two lines stay together in the middle, the mock's gap apart, however tall the bar.
    row->setAlignment(lines, Qt::AlignVCenter);
    row->addWidget(m_heart);
    row->addWidget(m_tryAgain);
    row->addStretch(1);
    connect(m_heart, &QToolButton::clicked, this, [this] { Q_EMIT favouriteToggled(!isHeartOn(m_heart)); });
    connect(m_tryAgain, &QPushButton::clicked, this, &PlayingBar::retryRequested);
}

void PlayingBar::buildMid()
{
    QHBoxLayout* row = rowOf(m_mid, scaled(kMidGap));
    m_previous = flat(u"skip-back"_s, tr("Previous favourite"), QKeySequence(Qt::CTRL | Qt::Key_Left), m_mid);
    m_previous->setObjectName(u"previousFavourite"_s);
    m_play = new PlayButton(kPlay, m_mid);
    m_next = flat(u"skip-forward"_s, tr("Next favourite"), QKeySequence(Qt::CTRL | Qt::Key_Right), m_mid);
    m_next->setObjectName(u"nextFavourite"_s);
    row->addWidget(m_previous);
    row->addWidget(m_play);
    row->addWidget(m_next);
    connect(m_previous, &QToolButton::clicked, this, &PlayingBar::previousRequested);
    connect(m_next, &QToolButton::clicked, this, &PlayingBar::nextRequested);
    connect(m_play, &PlayButton::clicked, this, &PlayingBar::playOrStopRequested);
}

void PlayingBar::buildExt()
{
    QHBoxLayout* row = rowOf(m_ext, gap::small());
    m_recMark = new RecordingMark(m_ext);
    m_saving = new QWidget(m_ext);
    QHBoxLayout* saving = rowOf(m_saving, gap::small());
    auto* ring = new tk::ui::BusyRing(false, m_saving);
    m_savingWords = new QLabel(tr("Saving the recording..."), m_saving);
    tk::ui::setRole(m_savingWords, tk::ui::Role::Small);
    setTone(m_savingWords, Tone::Muted);
    ring->setLineOf(m_savingWords);
    saving->addWidget(ring);
    saving->addWidget(m_savingWords);
    m_record = flat(u"circle-dot"_s, tr("Record"), QKeySequence(Qt::CTRL | Qt::Key_R), m_ext);
    m_sleep = flat(u"timer"_s, tr("Sleep timer"), {}, m_ext);
    m_sleepOn = new TimeButton(u"timer"_s, m_ext);
    m_equalizer = flat(u"sliders-vertical"_s, tr("Equalizer"), QKeySequence(Qt::CTRL | Qt::Key_E), m_ext);
    m_mute = flat(u"volume-2"_s, tr("Mute"), QKeySequence(Qt::Key_M), m_ext);
    m_mute->setObjectName(u"muteButton"_s);
    m_volume = new LineSlider(kVolume, m_ext);
    m_volume->setAccessibleName(tr("Volume"));
    QToolButton* small = flat(u"picture-in-picture-2"_s, tr("Small player"), QKeySequence(Qt::CTRL | Qt::Key_M), m_ext);
    m_nowPlaying = flat(u"chevron-up"_s, tr("Now playing"), QKeySequence(Qt::CTRL | Qt::Key_L), m_ext);
    for (QWidget* part : std::initializer_list<QWidget*>{m_recMark, m_saving, m_record, m_sleep, m_sleepOn,
                                                        m_equalizer, m_mute, m_volume, small, m_nowPlaying}) {
        row->addWidget(part);
    }
    connect(m_record, &QToolButton::clicked, this, [this] { Q_EMIT recordingToggled(!m_state.recording); });
    connect(m_sleep, &QToolButton::clicked, this, [this] { Q_EMIT sleepTimerRequested(m_sleep); });
    connect(m_sleepOn, &TimeButton::clicked, this, [this] { Q_EMIT sleepTimerRequested(m_sleepOn); });
    connect(m_equalizer, &QToolButton::clicked, this, [this] { Q_EMIT equalizerRequested(m_equalizer); });
    connect(m_mute, &QToolButton::clicked, this, [this] { Q_EMIT mutedToggled(!m_state.muted); });
    m_mute->installEventFilter(this);
    // The picture opens Now playing, and closes it again, as the arrow at the end does.
    m_art->setCursor(Qt::PointingHandCursor);
    m_art->installEventFilter(this);
    connect(m_volume, &LineSlider::valueChanged, this, [this](int value) {
        m_volume->setToolTip(tk::ui::plainTip(tr("Volume %1%").arg(value)));
        // At once while the slider moves, before the player answers.
        setButtonIcon(m_mute, volumeGlyph(value, false));
        if (value != m_state.volume || m_state.muted) {
            Q_EMIT volumeChanged(value);
        }
    });
    connect(small, &QToolButton::clicked, this, &PlayingBar::smallPlayerRequested);
    connect(m_nowPlaying, &QToolButton::clicked, this, &PlayingBar::nowPlayingRequested);
}

void PlayingBar::mousePressEvent(QMouseEvent* event)
{
    // Only presses no control took reach the bar: its background and the name lines.
    m_pressed = event->button() == Qt::LeftButton;
    event->setAccepted(m_pressed);
}

void PlayingBar::mouseReleaseEvent(QMouseEvent* event)
{
    // A double click's second release finds m_pressed clear, so it does not close again.
    const bool click = m_pressed && event->button() == Qt::LeftButton && rect().contains(mapFromGlobal(event->globalPosition().toPoint()));
    m_pressed = false;
    if (click) {
        Q_EMIT nowPlayingRequested();
    }
    event->accept();
}

void PlayingBar::mouseDoubleClickEvent(QMouseEvent* event)
{
    m_pressed = false;
    event->accept();
}

bool PlayingBar::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_art && event->type() == QEvent::MouseButtonRelease) {
        const auto* click = static_cast<QMouseEvent*>(event);
        if (click->button() == Qt::LeftButton && m_art->rect().contains(click->position().toPoint())) {
            Q_EMIT nowPlayingRequested();
            return true;
        }
    }
    if (watched != m_mute || event->type() != QEvent::Wheel) {
        return QWidget::eventFilter(watched, event);
    }
    auto* wheel = static_cast<QWheelEvent*>(event);
    const int notches = wheelNotches(wheel, m_wheelRest);
    wheel->accept();
    if (notches == 0) {
        return true;
    }
    int volume = m_state.volume;
    if (m_state.muted) {
        // Turned up, the sound comes back where it was; turned down, it stays off.
        if (notches > 0) {
            Q_EMIT mutedToggled(false);
        }
    } else {
        volume = std::clamp(m_state.volume + (notches * m_volume->singleStep()), 0, 100);
        if (volume != m_state.volume) {
            Q_EMIT volumeChanged(volume);
        }
    }
    // Said where the pointer is, as the line's own tip, since the line may not be there.
    QToolTip::showText(wheel->globalPosition().toPoint(),
                       m_state.muted ? tr("Sound off") : tr("Volume %1%").arg(m_state.volume), m_mute);
    return true;
}

QAbstractButton* PlayingBar::sleepButton() const
{
    return m_state.sleepSecondsLeft >= 0 ? static_cast<QAbstractButton*>(m_sleepOn) : m_sleep;
}

void PlayingBar::setState(const model::PlayingState& state, bool favourite)
{
    m_state = state;
    m_favourite = favourite;
    refresh();
}

void PlayingBar::setNarrow(bool narrow)
{
    if (narrow != m_narrow) {
        m_narrow = narrow;
        refresh();
    }
}

void PlayingBar::setNowPlayingOpen(bool open)
{
    m_nowPlayingOpen = open;
    refresh();
}

void PlayingBar::setFavouriteSteps(int kept, const QString& previous, const QString& next)
{
    const bool any = kept > 0;
    setFavouriteStep(m_previous, false, kept, previous);
    setFavouriteStep(m_next, true, kept, next);
    // A grey button hands the keyboard to Play beside it.
    setUsable(m_previous, any, m_play);
    setUsable(m_next, any, m_play);
}

void PlayingBar::setEqualizerOpen(bool open)
{
    m_equalizerOpen = open;
    m_equalizer->setDown(open);
    setLit(m_equalizer, m_state.equalizerOn && !open);
}

void PlayingBar::refresh()
{
    const model::PlayingState& s = m_state;
    const bool any = s.hasStation();
    const bool withSong = !s.song.isEmpty() && (s.phase == Phase::Playing);

    m_idleTile->setVisible(!any);
    m_art->setVisible(any);
    m_mid->setVisible(any);
    m_ext->setVisible(any);
    m_art->setStation(s.station);
    m_art->setSong(withSong);
    m_art->setCover(withSong ? s.song.coverFile : QString());

    QString sub;
    Tone tone = Tone::Muted;
    switch (s.phase) {
    case Phase::Nothing:
        sub = tr("Click a station to start.");
        break;
    case Phase::Stopped:
        sub = s.stoppedBySleep ? tr("Stopped by the sleep timer") : tr("Played last");
        break;
    case Phase::Connecting:
        sub = tr("Connecting...");
        break;
    case Phase::Playing:
        sub = withSong ? s.song.line() : s.station.placeAndStyle();
        break;
    case Phase::Reconnecting:
        sub = tr("The station dropped out. Reconnecting...");
        tone = Tone::Warning;
        break;
    case Phase::NotAnswering:
        sub = player::notAnsweringText(s.why);
        tone = Tone::Danger;
        break;
    }
    m_name->setText(any ? s.station.name : tr("Nothing is playing"));
    m_sub->setText(sub);
    setTone(m_sub, tone);
    // Parts that give way to others hand the keyboard on (setShown).
    const bool failed = s.phase == Phase::NotAnswering;
    m_alert->setVisible(failed);
    setShown(m_tryAgain, failed, m_heart);
    setShown(m_heart, any && !failed, m_tryAgain);
    setHeart(m_heart, m_favourite);

    m_play->setStop(s.isActive(), s.station.name);
    m_play->setWaiting(s.isWaiting());

    const QString time = clock(s.recordedSeconds);
    m_recMark->setVisible(s.recording);
    m_recMark->setText(m_narrow ? time : tr("Recording %1").arg(time));
    m_recMark->setWaiting(s.recordingWaits);
    const bool saving = !s.savingRecording.isEmpty() && !s.recording;
    m_saving->setVisible(saving);
    m_savingWords->setVisible(!m_narrow);
    m_saving->setToolTip(saving ? tk::ui::plainTip(tr("Saving the recording of %1").arg(s.savingRecording)) : QString());
    m_saving->setAccessibleName(m_saving->toolTip());
    const bool canRecord = s.phase == Phase::Playing || s.phase == Phase::Reconnecting;
    if (s.recording) {
        retip(m_record, u"circle-stop"_s, tr("Stop recording"), QKeySequence(Qt::CTRL | Qt::Key_R));
    } else {
        // Grey while nothing plays, and says why.
        retip(m_record, u"circle-dot"_s, canRecord ? tr("Record") : tr("Record, once a station plays"),
              QKeySequence(Qt::CTRL | Qt::Key_R));
    }
    setUsable(m_record, canRecord, m_play);

    const bool sleeping = s.sleepSecondsLeft >= 0;
    QWidget* timer = sleeping ? static_cast<QWidget*>(m_sleepOn) : m_sleep;
    QWidget* other = sleeping ? static_cast<QWidget*>(m_sleep) : m_sleepOn;
    timer->setVisible(true);
    setShown(other, false, timer);
    if (sleeping) {
        // The last minute: the sound gets quieter while the volume does not move, so say why.
        m_sleepOn->setText(s.sleepFading ? tr("Fading out %1").arg(clock(s.sleepSecondsLeft))
                                         : clock(s.sleepSecondsLeft));
        const QString left =
            s.sleepFading ? tr("The sound fades out and stops in %Ln second(s). Click to turn the timer off", nullptr,
                               s.sleepSecondsLeft)
                          : player::sleepTip(s.sleepSecondsLeft);
        m_sleepOn->setToolTip(tk::ui::plainTip(left));
        m_sleepOn->setAccessibleName(left);
        m_sleepOn->updateGeometry();
    }
    setLit(m_equalizer, s.equalizerOn && !m_equalizerOpen);
    if (s.muted) {
        retip(m_mute, u"volume-x"_s, tr("Sound on"), QKeySequence(Qt::Key_M));
    } else {
        retip(m_mute, volumeGlyph(s.volume, false), tr("Mute"), QKeySequence(Qt::Key_M));
    }
    {
        const QSignalBlocker quiet(m_volume);
        m_volume->setValue(s.muted ? 0 : s.volume);
    }
    m_volume->setQuiet(s.muted);
    m_volume->setToolTip(tk::ui::plainTip(tr("Volume %1%").arg(s.volume)));
    m_volume->setVisible(!m_narrow);
    if (m_nowPlayingOpen) {
        retip(m_nowPlaying, u"chevron-down"_s, tr("Close Now playing"), QKeySequence(Qt::CTRL | Qt::Key_L));
    } else {
        retip(m_nowPlaying, u"chevron-up"_s, tr("Now playing"), QKeySequence(Qt::CTRL | Qt::Key_L));
    }
    setLit(m_nowPlaying, m_nowPlayingOpen);
    // The picture and the bar's empty parts open it too, and say so.
    const QString door = tk::ui::plainTip(m_nowPlayingOpen ? tr("Close Now playing") : tr("Now playing"));
    m_art->setToolTip(door);
    setToolTip(door);
    place();
}

QSize PlayingBar::sizeHint() const
{
    return {m_who->sizeHint().width() + m_mid->sizeHint().width() + m_ext->sizeHint().width(), scaled(kHeight)};
}

QSize PlayingBar::minimumSizeHint() const
{
    return {m_mid->sizeHint().width() + m_ext->sizeHint().width(), scaled(kHeight)};
}

void PlayingBar::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    place();
}

void PlayingBar::place()
{
    // Three columns as the mock's grid: the station takes what is left, Play stays in the middle
    // while the right part has room, and the right part is never squeezed.
    const int pad = scaled(kPadX);
    const int gap = gap::groups();
    const int inner = width() - (2 * pad);
    const int high = height();
    if (!m_mid->isVisibleTo(this)) {
        m_who->setGeometry(pad, 0, inner, high);
        return;
    }
    const int mid = m_mid->sizeHint().width();
    const int side = (inner - mid - (2 * gap)) / 2;
    const int ext = std::max(side, m_ext->sizeHint().width());
    const int who = std::max(0, inner - mid - ext - (2 * gap));
    m_who->setGeometry(pad, 0, who, high);
    m_mid->setGeometry(pad + who + gap, 0, mid, high);
    const int extHint = m_ext->sizeHint().width();
    m_ext->setGeometry(pad + inner - extHint, 0, extHint, high);
}

void PlayingBar::paintEvent(QPaintEvent* /*event*/)
{
    QPainter p(this);
    p.fillRect(rect(), tokens().bar);
}

} // namespace radiobox::ui
