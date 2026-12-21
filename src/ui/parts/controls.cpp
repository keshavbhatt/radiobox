#include "ui/parts/controls.h"

#include "tk/ui/icons.h"
#include "tk/ui/progress.h"
#include "tk/ui/style.h"
#include "tk/ui/tokens.h"

#include <QApplication>
#include <QCoreApplication>
#include <QEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QVariantAnimation>
#include <QWheelEvent>
#include <QToolButton>

#include <algorithm>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobox::ui {

namespace {

// In px at the base text size, as the mocks draw them.
constexpr int kRingOut = 5;
constexpr qreal kRingWidth = 2.5;
constexpr qreal kRingTrack = 0.26;
/// The lit part of the ring, bright at its head and fading along its tail.
constexpr qreal kRingArc = 140;
constexpr int kTurnMs = 1000;
constexpr qreal kStillTurn = 40.0;
constexpr int kPlayGlyph = 20;
constexpr int kTrack = 4;
constexpr int kKnob = 12;
constexpr int kSliderHeight = 20;
constexpr qreal kHoverMix = 0.12;
constexpr int kFullCircle = 360;

const char* const kHeartOn = "rbHeartOn";

} // namespace

QToolButton* heartButton(Size size, QWidget* parent)
{
    QToolButton* heart = iconButton(u"heart"_s, QCoreApplication::translate("radiobox::ui", "Add to Favourites"), {},
                                    tk::ui::Kind::Flat, size, parent);
    setHeart(heart, false);
    return heart;
}

void setHeart(QToolButton* heart, bool favourite)
{
    const QString name = favourite ? QCoreApplication::translate("radiobox::ui", "Remove from Favourites")
                                   : QCoreApplication::translate("radiobox::ui", "Add to Favourites");
    heart->setProperty(kHeartOn, favourite);
    heart->setToolTip(tipWithKey(name, QKeySequence(Qt::CTRL | Qt::Key_D)));
    heart->setAccessibleName(name);
    setButtonIcon(heart, u"heart"_s, favourite ? std::optional<Tone>(Tone::Accent) : std::nullopt);
}

bool isHeartOn(const QToolButton* heart)
{
    return heart->property(kHeartOn).toBool();
}

bool isMenuKey(const QEvent* event)
{
    if (event->type() != QEvent::KeyPress) {
        return false;
    }
    const auto* key = static_cast<const QKeyEvent*>(event);
    return key->key() == Qt::Key_Menu || (key->key() == Qt::Key_F10 && key->modifiers() == Qt::ShiftModifier);
}

void setFavouriteStep(QAbstractButton* button, bool next, int kept, const QString& station)
{
    const QString name = next ? QCoreApplication::translate("radiobox::ui", "Next favourite")
                              : QCoreApplication::translate("radiobox::ui", "Previous favourite");
    QString tip = name;
    if (kept == 0) {
        tip = next ? QCoreApplication::translate("radiobox::ui", "Next favourite, once you keep one")
                   : QCoreApplication::translate("radiobox::ui", "Previous favourite, once you keep one");
    } else if (!station.isEmpty()) {
        tip = QCoreApplication::translate("radiobox::ui", "%1: %2").arg(name, station);
    }
    button->setAccessibleName(name);
    button->setToolTip(tipWithKey(tip, QKeySequence(Qt::CTRL | (next ? Qt::Key_Right : Qt::Key_Left))));
}

void setLit(QAbstractButton* button, bool lit)
{
    setButtonIcon(button, button->property("glyph").toString(), lit ? std::optional<Tone>(Tone::Accent) : std::nullopt);
}

namespace {

void handKeyboard(QWidget* part, QWidget* heir)
{
    const QWidget* now = QApplication::focusWidget();
    if (now == nullptr || (now != part && !part->isAncestorOf(now))) {
        return;
    }
    QWidget* to = heir != nullptr && heir->isVisible() && heir->isEnabled() ? heir : part->parentWidget();
    if (to != nullptr && to != part) {
        to->setFocus(tk::ui::focusReasonNow());
    }
}

} // namespace

void setShown(QWidget* part, bool shown, QWidget* heir)
{
    if (!shown) {
        handKeyboard(part, heir);
    }
    part->setVisible(shown);
}

void setUsable(QWidget* part, bool usable, QWidget* heir)
{
    if (!usable) {
        handKeyboard(part, heir);
    }
    part->setEnabled(usable);
}

PlayButton::PlayButton(int side, QWidget* parent)
    : QAbstractButton(parent)
    , m_side(side)
    , m_spin(new QVariantAnimation(this))
{
    setObjectName(u"playButton"_s);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_Hover);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_spin->setStartValue(0.0);
    m_spin->setEndValue(static_cast<qreal>(kFullCircle));
    m_spin->setDuration(kTurnMs);
    m_spin->setLoopCount(-1);
    connect(m_spin, &QVariantAnimation::valueChanged, this, [this](const QVariant& turn) {
        m_turn = turn.toReal();
        update();
    });
    connect(notifier(), &StyleNotifier::scaleChanged, this, &QWidget::updateGeometry);
    setStop(false);
}

PlayButton::~PlayButton() = default;

void PlayButton::setStop(bool stop, const QString& station)
{
    m_stop = stop;
    const QString name = stop ? tr("Stop") : station.isEmpty() ? tr("Play") : tr("Play %1").arg(station);
    setToolTip(tipWithKey(name, QKeySequence(Qt::Key_Space)));
    setAccessibleName(stop ? tr("Stop") : tr("Play"));
    update();
}

void PlayButton::setWaiting(bool waiting)
{
    m_waiting = waiting;
    setAccessibleDescription(waiting ? tr("Waiting for the station") : QString());
    if (waiting && duration(kTurnMs) > 0) {
        if (m_spin->state() != QAbstractAnimation::Running) {
            m_spin->start();
        }
    } else {
        m_spin->stop();
        m_turn = kStillTurn;
    }
    update();
}

QSize PlayButton::sizeHint() const
{
    const int side = scaled(m_side + (2 * kRingOut));
    return {side, side};
}

bool PlayButton::event(QEvent* event)
{
    if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverLeave) {
        update();
    }
    return QAbstractButton::event(event);
}

void PlayButton::paintEvent(QPaintEvent* /*event*/)
{
    const Tokens& t = tokens(this);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF all(rect());
    const qreal out = scaled(kRingOut);
    const QRectF disc = all.adjusted(out, out, -out, -out);
    p.setPen(Qt::NoPen);
    QColor face = isEnabled() ? t.text : t.fill;
    if (isEnabled() && (isDown() || underMouse())) {
        face = mix(t.text, t.bg, isDown() ? 2 * kHoverMix : kHoverMix);
    }
    p.setBrush(face);
    p.drawEllipse(disc);
    const int glyph = scaled(kPlayGlyph);
    p.drawPixmap(QPointF(disc.center().x() - (glyph / 2.0), disc.center().y() - (glyph / 2.0)),
                 icons::pixmap(m_stop ? u"square-filled"_s : u"play-filled"_s, isEnabled() ? t.bg : t.faint, glyph,
                               devicePixelRatioF()));
    if (!m_waiting) {
        return;
    }
    const qreal width = kRingWidth * textScale();
    const QRectF ring = all.adjusted(width / 2, width / 2, -width / 2, -width / 2);
    QColor track = t.accent;
    track.setAlphaF(static_cast<float>(kRingTrack));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(track, width));
    p.drawEllipse(ring);
    // The lit part turns clockwise; its head is full colour, its tail fades into the track. A
    // path, so the ends fall between whole degrees and the turning is even.
    const qreal head = 90.0 - (kRingArc / 2.0) - m_turn;
    QConicalGradient tail(ring.center(), head);
    QColor faded = t.accent;
    faded.setAlphaF(0);
    tail.setColorAt(0, t.accent);
    tail.setColorAt(kRingArc / kFullCircle, faded);
    // Just behind the head (round its cap) the colour is full again.
    tail.setColorAt(1 - (6.0 / kFullCircle), faded);
    tail.setColorAt(1, t.accent);
    QPainterPath lit;
    lit.arcMoveTo(ring, head + kRingArc);
    lit.arcTo(ring, head + kRingArc, -kRingArc);
    p.setPen(QPen(QBrush(tail), width, Qt::SolidLine, Qt::RoundCap));
    p.drawPath(lit);
}

TimeButton::TimeButton(const QString& glyph, QWidget* parent)
    : QAbstractButton(parent)
    , m_glyph(glyph)
{
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_Hover);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    connect(notifier(), &StyleNotifier::scaleChanged, this, &QWidget::updateGeometry);
}

TimeButton::~TimeButton() = default;

QFont TimeButton::digits() const
{
    return numeric(tk::ui::font(Role::BodyStrong));
}

QSize TimeButton::sizeHint() const
{
    const int wide = pad::control() + size::icon() + gap::related() +
                     QFontMetrics(digits()).horizontalAdvance(text()) + pad::control();
    return {wide, size::control()};
}

bool TimeButton::event(QEvent* event)
{
    if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverLeave) {
        update();
    }
    if (event->type() == QEvent::FontChange) {
        updateGeometry();
    }
    return QAbstractButton::event(event);
}

void TimeButton::paintEvent(QPaintEvent* /*event*/)
{
    const Tokens& t = tokens(this);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF box(rect());
    if (isDown() || underMouse()) {
        p.setPen(Qt::NoPen);
        p.setBrush(isDown() ? t.pressed : t.hover);
        p.drawRoundedRect(box, box.height() / 2, box.height() / 2);
    }
    const int glyph = size::icon();
    const qreal x = pad::control();
    // Lit while the timer runs; pressed, in the text's colour, while its menu is open.
    const QColor ink = isDown() ? t.text : t.accent;
    p.drawPixmap(QPointF(x, (height() - glyph) / 2.0), icons::pixmap(m_glyph, ink, glyph, devicePixelRatioF()));
    p.setFont(digits());
    p.setPen(ink);
    p.drawText(box.adjusted(x + glyph + gap::related(), 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, text());
}

LineSlider::LineSlider(int width, QWidget* parent)
    : QAbstractSlider(parent)
    , m_width(width)
{
    setOrientation(Qt::Horizontal);
    setRange(0, 100);
    setSingleStep(5);
    setPageStep(10);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    connect(notifier(), &StyleNotifier::scaleChanged, this, &QWidget::updateGeometry);
}

LineSlider::~LineSlider() = default;

void LineSlider::setQuiet(bool quiet)
{
    m_quiet = quiet;
    update();
}

QSize LineSlider::sizeHint() const
{
    return {scaled(m_width), scaled(kSliderHeight)};
}

int LineSlider::valueAt(qreal x) const
{
    // The knob's centre travels between half a knob from each end, so it is whole at both.
    const qreal knob = scaled(kKnob);
    const qreal travel = std::max(1.0, width() - knob);
    const qreal share = std::clamp((x - (knob / 2)) / travel, 0.0, 1.0);
    return minimum() + qRound(share * (maximum() - minimum()));
}

void LineSlider::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) {
        QAbstractSlider::mousePressEvent(event);
        return;
    }
    setSliderDown(true);
    setValue(valueAt(event->position().x()));
}

void LineSlider::mouseMoveEvent(QMouseEvent* event)
{
    if (isSliderDown()) {
        setValue(valueAt(event->position().x()));
    }
}

void LineSlider::mouseReleaseEvent(QMouseEvent* event)
{
    if (isSliderDown()) {
        setValue(valueAt(event->position().x()));
        setSliderDown(false);
    }
}

int wheelNotches(const QWheelEvent* event, int& rest)
{
    constexpr int kNotch = 120;
    const QPoint turn = event->angleDelta();
    // A sideways turn counts too, for touchpads and mice that only have one.
    int delta = std::abs(turn.y()) >= std::abs(turn.x()) ? turn.y() : -turn.x();
    if (event->inverted()) {
        delta = -delta;
    }
    rest += delta;
    const int notches = rest / kNotch;
    rest -= notches * kNotch;
    return notches;
}

void LineSlider::wheelEvent(QWheelEvent* event)
{
    const int notches = wheelNotches(event, m_wheelRest);
    if (notches != 0) {
        setValue(value() + (notches * singleStep()));
        triggerAction(QAbstractSlider::SliderMove);
    }
    event->accept();
}

void LineSlider::paintEvent(QPaintEvent* /*event*/)
{
    const Tokens& t = tokens(this);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    const qreal track = scaled(kTrack);
    const QRectF line(0, (height() - track) / 2, width(), track);
    const qreal corner = track / 2;
    p.setBrush(t.track);
    p.drawRoundedRect(line, corner, corner);
    const qreal span = maximum() - minimum();
    const qreal share = span > 0 ? (value() - minimum()) / span : 0.0;
    const QColor ink = m_quiet || !isEnabled() ? t.faint : t.text;
    p.setBrush(ink);
    // The line runs the full width; the knob stops half its size short of each end, so it is
    // never cut off at the first or the last value.
    const qreal knob = scaled(kKnob);
    const qreal at = (knob / 2) + (std::max(0.0, line.width() - knob) * share);
    p.drawRoundedRect(QRectF(line.left(), line.top(), at, track), corner, corner);
    p.drawEllipse(QPointF(at, line.center().y()), knob / 2, knob / 2);
}

} // namespace radiobox::ui

namespace radiobox::ui {

namespace {

constexpr int kRecDot = 8;
constexpr int kRecGap = 6;

} // namespace

RecordingMark::RecordingMark(QWidget* parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    connect(notifier(), &StyleNotifier::scaleChanged, this, &QWidget::updateGeometry);
}

RecordingMark::~RecordingMark() = default;

QFont RecordingMark::words()
{
    QFont f = tk::ui::font(Role::Small);
    f.setWeight(tk::ui::font(Role::BodyStrong).weight());
    return numeric(f);
}

void RecordingMark::setText(const QString& text)
{
    m_text = text;
    // Drawn, not a label: a screen reader reads the time from its name.
    setAccessibleName(text);
    updateGeometry();
    update();
}

void RecordingMark::setWaiting(bool waiting)
{
    if (waiting == m_waiting) {
        return;
    }
    m_waiting = waiting;
    if (waiting && m_ring == nullptr) {
        m_ring = new tk::ui::BusyRing(false, this);
        m_ring->setTone(tk::ui::Tone::Danger);
    }
    if (m_ring != nullptr) {
        m_ring->setVisible(waiting);
    }
    setToolTip(waiting ? tr("Recording: waiting for the station's sound") : tr("Recording"));
    updateGeometry();
    update();
}

int RecordingMark::lead() const
{
    return m_waiting && m_ring != nullptr ? m_ring->sizeHint().width() : scaled(kRecDot);
}

QSize RecordingMark::sizeHint() const
{
    const QFontMetrics fm(words());
    const int high = m_waiting && m_ring != nullptr ? std::max(fm.height(), m_ring->sizeHint().height()) : fm.height();
    return {lead() + scaled(kRecGap) + fm.horizontalAdvance(m_text), high};
}

void RecordingMark::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if (m_ring != nullptr) {
        const QSize ring = m_ring->sizeHint();
        m_ring->setGeometry(0, (height() - ring.height()) / 2, ring.width(), ring.height());
    }
}

void RecordingMark::paintEvent(QPaintEvent* /*event*/)
{
    const Tokens& t = tokens(this);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (!m_waiting) {
        const qreal dot = scaled(kRecDot);
        p.setPen(Qt::NoPen);
        p.setBrush(t.danger);
        p.drawEllipse(QRectF(0, (height() - dot) / 2, dot, dot));
    }
    p.setFont(words());
    p.setPen(t.danger);
    p.drawText(QRectF(lead() + scaled(kRecGap), 0, width(), height()), Qt::AlignLeft | Qt::AlignVCenter, m_text);
}

} // namespace radiobox::ui
