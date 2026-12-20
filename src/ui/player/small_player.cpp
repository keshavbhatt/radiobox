#include "ui/player/small_player.h"

#include "tk/ui/buttons.h"
#include "tk/ui/style.h"
#include "tk/ui/tokens.h"
#include "ui/parts/controls.h"
#include "ui/parts/station_art.h"
#include "ui/parts/text_lines.h"
#include "ui/player/player_text.h"

#include <QCloseEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QPainter>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace tk::ui;
using Phase = radiobox::ui::model::PlayingState::Phase;

namespace radiobox::ui::player {

namespace {

// In px at the base text size, as the mock draws the small player.
constexpr int kWidth = 460;
/// Wider while recording, for the time and Stop recording.
constexpr int kWidthRecording = 540;
constexpr int kPad = 12;
constexpr int kArt = 56;
constexpr int kPlay = 36;
constexpr int kLinesGap = 5;

QToolButton* small(const QString& icon, const QString& tip, const QKeySequence& key, QWidget* parent)
{
    return iconButton(icon, tip, key, tk::ui::Kind::Flat, Size::Small, parent);
}

} // namespace

SmallPlayer::SmallPlayer(QWidget* parent)
    : QWidget(parent, Qt::Window | Qt::WindowStaysOnTopHint)
    , m_art(new StationArt(kArt, this))
    , m_name(new Line({}, Role::BodyStrong, Tone::Text, leading::kBar, this))
    , m_sub(new Line({}, Role::Small, Tone::Muted, leading::kBar, this))
    , m_recMark(new RecordingMark(this))
    , m_stopRecording(small(u"circle-stop"_s, tr("Stop recording"), QKeySequence(Qt::CTRL | Qt::Key_R), this))
    , m_heart(heartButton(Size::Small, this))
    , m_play(new PlayButton(kPlay, this))
    , m_back(small(u"maximize-2"_s, tr("Back to the full window"), QKeySequence(Qt::CTRL | Qt::Key_M), this))
{
    setObjectName(u"smallPlayer"_s);
    setWindowTitle(titleWithApp(tr("Small player")));
    setAccessibleName(tr("Small player"));
    auto* row = new QHBoxLayout(this);
    row->addWidget(m_art);
    auto* lines = new QVBoxLayout;
    lines->setSpacing(scaled(kLinesGap));
    for (Line* line : {m_name, m_sub}) {
        line->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        lines->addWidget(line);
    }
    row->addLayout(lines, 1);
    row->setAlignment(lines, Qt::AlignVCenter);
    m_previous = small(u"skip-back"_s, tr("Previous favourite"), QKeySequence(Qt::CTRL | Qt::Key_Left), this);
    m_next = small(u"skip-forward"_s, tr("Next favourite"), QKeySequence(Qt::CTRL | Qt::Key_Right), this);
    QToolButton* back = m_previous;
    QToolButton* next = m_next;
    row->addWidget(m_recMark);
    row->addWidget(m_stopRecording);
    row->addWidget(m_heart);
    row->addWidget(back);
    row->addWidget(m_play);
    row->addWidget(next);
    row->addWidget(m_back);
    m_back->setObjectName(u"backToWindow"_s);
    connect(m_heart, &QToolButton::clicked, this, [this] { Q_EMIT favouriteToggled(!isHeartOn(m_heart)); });
    connect(m_stopRecording, &QToolButton::clicked, this, &SmallPlayer::stopRecordingRequested);
    m_recMark->hide();
    m_stopRecording->hide();
    connect(back, &QToolButton::clicked, this, &SmallPlayer::previousRequested);
    connect(next, &QToolButton::clicked, this, &SmallPlayer::nextRequested);
    connect(m_play, &PlayButton::clicked, this, &SmallPlayer::playOrStopRequested);
    connect(m_back, &QToolButton::clicked, this, &SmallPlayer::backRequested);
    connect(notifier(), &StyleNotifier::scaleChanged, this, &SmallPlayer::fit);
    connect(notifier(), &StyleNotifier::changed, this, qOverload<>(&QWidget::update));
    fit();
}

SmallPlayer::~SmallPlayer() = default;

void SmallPlayer::setFavouriteSteps(int kept, const QString& previous, const QString& next)
{
    setFavouriteStep(m_previous, false, kept, previous);
    setFavouriteStep(m_next, true, kept, next);
    m_previous->setEnabled(kept > 0);
    m_next->setEnabled(kept > 0);
}

void SmallPlayer::fit()
{
    auto* row = static_cast<QHBoxLayout*>(layout());
    const int pad = scaled(kPad);
    row->setContentsMargins(pad, pad, pad, pad);
    row->setSpacing(scaled(kPad));
    setFixedWidth(scaled(m_state.recording ? kWidthRecording : kWidth));
    setFixedHeight(scaled(kArt) + (2 * pad));
}

void SmallPlayer::setState(const model::PlayingState& state, bool favourite)
{
    m_state = state;
    const model::PlayingState& s = state;
    const bool withSong = !s.song.isEmpty() && s.phase == Phase::Playing;
    m_art->setStation(s.station);
    m_art->setSong(withSong);
    m_art->setCover(withSong ? s.song.coverFile : QString());
    m_name->setText(s.hasStation() ? s.station.name : tr("Nothing is playing"));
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
        sub = notAnsweringText(s.why);
        tone = Tone::Danger;
        break;
    }
    m_sub->setText(sub);
    setTone(m_sub, tone);
    setHeart(m_heart, favourite);
    m_heart->setEnabled(s.hasStation());
    m_play->setStop(s.isActive(), s.station.name);
    m_play->setWaiting(s.isWaiting());
    m_play->setEnabled(s.hasStation());
    const bool widthChanges = m_recMark->isVisibleTo(this) != s.recording;
    m_recMark->setVisible(s.recording);
    m_recMark->setText(clockText(s.recordedSeconds));
    m_recMark->setWaiting(s.recordingWaits);
    setShown(m_stopRecording, s.recording, m_play);
    if (widthChanges) {
        fit();
    }
}

void SmallPlayer::paintEvent(QPaintEvent* /*event*/)
{
    QPainter p(this);
    p.fillRect(rect(), tokens().bg);
}

void SmallPlayer::closeEvent(QCloseEvent* event)
{
    QWidget::closeEvent(event);
    if (event->isAccepted()) {
        Q_EMIT backRequested();
    }
}

void SmallPlayer::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Space && event->modifiers() == Qt::NoModifier) {
        Q_EMIT playOrStopRequested();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

} // namespace radiobox::ui::player
