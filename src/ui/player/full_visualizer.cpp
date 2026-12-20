#include "ui/player/full_visualizer.h"

#include "tk/ui/buttons.h"
#include "tk/ui/choices.h"
#include "tk/ui/style.h"
#include "tk/ui/text.h"
#include "tk/ui/tokens.h"
#include "ui/model/player_tools.h"
#include "ui/parts/text_lines.h"
#include "ui/player/player_parts.h"
#include "ui/player/visualizer_view.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobox::ui::player {

namespace {

// In px at the base text size, as the mock draws the full screen.
constexpr int kBars = 120;
constexpr int kArt = 72;
constexpr int kSongGap = 16;

} // namespace

FullVisualizer::FullVisualizer(model::PlayerTools& tools, VisualizerFeed& feed, QWidget* parent)
    : QWidget(parent)
    , m_tools(tools)
    , m_top(new QWidget(this))
    , m_back(button(tr("Back"), tk::ui::Kind::Flat, Size::Default, u"arrow-left"_s, m_top))
    , m_choiceLabel(label(tr("Visualizer"), Role::Small, Tone::Muted, m_top))
    , m_choice(segmentBox({tr("Bars"), tr("Wave"), tr("Mirror"), tr("Glow"), tr("Ring"), tr("Lights"), tr("Fade"), tr("Off")}, static_cast<int>(tools.visualizerMode()), nullptr, m_top))
    , m_view(new VisualizerView(feed, kBars, this))
    , m_art(new NowArt(kArt, this))
    , m_title(new Line({}, Role::Title, Tone::Text, leading::kTitle, this))
    , m_sub(new Line({}, Role::Body, Tone::Muted, leading::kBody, this))
{
    setObjectName(u"fullVisualizer"_s);
    // It stands over the whole window on purpose. It paints all of itself, so what is under
    // it (Now playing) is not painted again each time the visualizer moves.
    setProperty("floating", true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAccessibleName(tr("Visualizer full screen"));
    setFocusPolicy(Qt::StrongFocus);
    m_back->setObjectName(u"back"_s);
    m_back->setToolTip(tipWithKey(tr("Leave full screen"), QKeySequence(Qt::Key_Escape)));
    m_choice->setAccessibleName(tr("Visualizer"));
    auto* top = new QHBoxLayout(m_top);
    top->setContentsMargins(0, 0, 0, 0);
    top->setSpacing(gap::items());
    top->addWidget(m_back);
    top->addStretch(1);
    top->addWidget(m_choiceLabel);
    top->addWidget(m_choice);
    QSizePolicy keep = m_top->sizePolicy();
    keep.setRetainSizeWhenHidden(true);
    m_top->setSizePolicy(keep);

    auto* song = new QHBoxLayout;
    song->setSpacing(scaled(kSongGap));
    song->addWidget(m_art);
    auto* words = new QVBoxLayout;
    words->setSpacing(gap::small());
    words->addWidget(m_title);
    words->addWidget(m_sub);
    song->addLayout(words, 1);
    song->setAlignment(words, Qt::AlignVCenter);

    auto* column = new QVBoxLayout(this);
    column->setSpacing(gap::groups());
    column->addWidget(m_top);
    m_below = new QVBoxLayout;
    m_below->setSpacing(gap::groups());
    m_below->addWidget(m_view, 1);
    m_below->addLayout(song);
    column->addLayout(m_below, 1);

    m_idle.setSingleShot(true);
    m_idle.setInterval(kRestMs);
    connect(&m_idle, &QTimer::timeout, this, &FullVisualizer::rest);
    connect(m_back, &QPushButton::clicked, this, &FullVisualizer::leaveRequested);
    connect(m_choice, &SegmentBox::currentChanged, this,
            [this](int index) { m_tools.setVisualizerMode(static_cast<model::VisualizerMode>(index)); });
    connect(&m_tools, &model::PlayerTools::visualizerModeChanged, this, [this] {
        const QSignalBlocker quiet(m_choice);
        m_choice->setCurrent(static_cast<int>(m_tools.visualizerMode()));
    });
    connect(notifier(), &StyleNotifier::scaleChanged, this, &FullVisualizer::fit);
    fit();
    hide();
}

FullVisualizer::~FullVisualizer()
{
    if (m_rest) {
        QApplication::restoreOverrideCursor();
    }
}

void FullVisualizer::fit()
{
    // Back stands out by its own padding, so its arrow lines up with the song's picture, as in
    // Now playing; a layout takes no margin below 0, so the rest takes it back.
    const int pad = pad::page();
    layout()->setContentsMargins(pad - pad::control(), pad, pad, pad);
    m_below->setContentsMargins(pad::control(), 0, 0, 0);
}

void FullVisualizer::setState(const model::PlayingState& state)
{
    const bool withSong = !state.song.isEmpty();
    // The song's cover, as Now playing shows it.
    m_art->setArt(state.station, state.song, withSong);
    if (withSong) {
        m_title->setText(state.song.title.isEmpty() ? state.song.artist : state.song.title);
        const QString artist = state.song.title.isEmpty() ? QString() : state.song.artist;
        m_sub->setText(artist.isEmpty() ? state.station.name : tr("%1 · %2").arg(artist, state.station.name));
    } else {
        m_title->setText(state.station.name);
        m_sub->setText(state.station.placeAndStyle());
    }
}

void FullVisualizer::rest()
{
    if (m_rest || !isVisible()) {
        return;
    }
    m_rest = true;
    m_top->hide();
    QApplication::setOverrideCursor(Qt::BlankCursor);
}

void FullVisualizer::wake()
{
    if (m_rest) {
        m_rest = false;
        m_top->show();
        QApplication::restoreOverrideCursor();
    }
    if (isVisible()) {
        m_idle.start();
    }
}

void FullVisualizer::paintEvent(QPaintEvent* /*event*/)
{
    QPainter p(this);
    p.fillRect(rect(), tokens().bg);
}

void FullVisualizer::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    qApp->installEventFilter(this);
    setFocus(Qt::OtherFocusReason);
    wake();
}

void FullVisualizer::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    qApp->removeEventFilter(this);
    m_idle.stop();
    if (m_rest) {
        m_rest = false;
        m_top->show();
        QApplication::restoreOverrideCursor();
    }
}

void FullVisualizer::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier) {
        Q_EMIT leaveRequested();
        event->accept();
        return;
    }
    // A key brings Back and the choice back too, then goes on to the window (Space plays or stops).
    wake();
    QWidget::keyPressEvent(event);
}

bool FullVisualizer::eventFilter(QObject* watched, QEvent* event)
{
    switch (event->type()) {
    case QEvent::MouseMove:
    case QEvent::MouseButtonPress:
    case QEvent::Wheel:
        wake();
        break;
    case QEvent::KeyPress:
        if (static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape && isVisible()) {
            Q_EMIT leaveRequested();
            return true;
        }
        wake();
        break;
    default:
        break;
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace radiobox::ui::player
