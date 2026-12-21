#include "ui/player/player_parts.h"

#include "tk/ui/icons.h"
#include "tk/ui/style.h"
#include "tk/ui/text.h"
#include "tk/ui/tokens.h"
#include "ui/parts/art_fade.h"
#include "ui/parts/station_art.h"
#include "ui/parts/text_lines.h"

#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWidgetAction>

#include <algorithm>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobox::ui::player {

namespace {

// In px at the base text size, as the mocks draw them.
constexpr int kWideLetters = 44;
constexpr int kFactGap = 5;
constexpr int kBandWidth = 30;
constexpr int kBandTrack = 4;
constexpr int kBandHeight = 120;
constexpr int kKnob = 12;
constexpr int kPageStep = 3;
constexpr int kDayWidth = 36;
constexpr int kDayGap = 6;
constexpr int kDaysInWeek = 7;
constexpr int kNoteTop = 8;
constexpr int kNoteBottom = 4;

} // namespace

// ---- NowArt ----

NowArt::NowArt(int side, QWidget* parent)
    : QWidget(parent)
    , m_side(side)
    , m_fade(new ArtFade(this))
{
    setObjectName(u"nowArt"_s);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    connect(notifier(), &StyleNotifier::scaleChanged, this, &QWidget::updateGeometry);
}

NowArt::~NowArt() = default;

void NowArt::setSide(int side)
{
    if (side != m_side) {
        m_side = side;
        updateGeometry();
    }
}

void NowArt::setArt(const model::Station& station, const model::Song& song, bool songPicture)
{
    // A song with no cover (yet, or at all) shows the station's picture: the cover fades in over
    // it when it is found, and nothing jumps to a made-up picture in between. The player's state
    // comes many times a second: only another picture fades in.
    const QString cover = songPicture ? song.coverFile : QString();
    const QString shown = station.id + u'\n' + station.logoFile + u'\n' + station.logoAddress + u'\n' + cover;
    if (shown != m_shown) {
        if (!m_shown.isEmpty()) {
            m_fade->from();
        }
        m_shown = shown;
    }
    m_station = station;
    m_cover = cover;
    update();
}

QSize NowArt::sizeHint() const
{
    const int side = scaled(m_side);
    return {side, side};
}

void NowArt::paintEvent(QPaintEvent* /*event*/)
{
    QPainter p(this);
    p.setOpacity(m_fade->paintBefore(&p));
    const QRectF box(0, 0, width(), height());
    const qreal corner = radius::card();
    if (!m_cover.isEmpty()) {
        const qreal dpr = devicePixelRatioF();
        const QSize want = (box.size() * dpr).toSize();
        if (m_scaledFrom != m_cover || m_scaledFor != want) {
            QImageReader reader(m_cover);
            m_scaled = reader.read();
            m_scaledFrom = m_cover;
            m_scaledFor = want;
            if (!m_scaled.isNull()) {
                m_scaled = m_scaled.scaled(want, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
                m_scaled.setDevicePixelRatio(dpr);
            }
        }
        const QImage& cover = m_scaled;
        if (!cover.isNull()) {
            p.setRenderHint(QPainter::Antialiasing);
            QPainterPath shape;
            shape.addRoundedRect(box, corner, corner);
            p.setClipPath(shape);
            // Cut to a square from the middle.
            const QSizeF size = cover.deviceIndependentSize();
            p.drawImage(QPointF(box.center().x() - (size.width() / 2), box.center().y() - (size.height() / 2)), cover);
            return;
        }
    }
    paintStationArt(&p, box, m_station, corner, ArtLook{.letters = kWideLetters, .song = false});
}

// ---- facts ----

QWidget* factLine(const QString& icon, const QString& text, QWidget* parent)
{
    auto* fact = new QWidget(parent);
    fact->setObjectName(u"fact"_s);
    auto* row = new QHBoxLayout(fact);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(scaled(kFactGap));
    row->addWidget(new Icon(icon, Tone::Muted, size::icon(), fact));
    auto* words = new Line(text, Role::Small, Tone::Muted, leading::kBody, fact);
    words->setObjectName(u"factText"_s);
    words->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    row->addWidget(words);
    fact->setAccessibleName(text);
    return fact;
}

// ---- BandSlider ----

BandSlider::BandSlider(QWidget* parent)
    : QAbstractSlider(parent)
{
    setOrientation(Qt::Vertical);
    setRange(-12, 12);
    setSingleStep(1);
    setPageStep(kPageStep);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    connect(notifier(), &StyleNotifier::scaleChanged, this, &QWidget::updateGeometry);
}

BandSlider::~BandSlider() = default;

void BandSlider::setQuiet(bool quiet)
{
    m_quiet = quiet;
    update();
}

void BandSlider::setShortenedBy(int pixels)
{
    // At least half its drawn length stays, so a band can still be set by hand.
    const int most = scaled(kBandHeight) / 2;
    const int by = std::clamp(pixels, 0, most);
    if (by != m_shortenedBy) {
        m_shortenedBy = by;
        updateGeometry();
    }
}

QSize BandSlider::sizeHint() const
{
    return {scaled(kBandWidth), scaled(kBandHeight) - m_shortenedBy};
}

QRectF BandSlider::track() const
{
    const qreal w = scaled(kBandTrack);
    return {(width() - w) / 2, 0, w, static_cast<qreal>(height())};
}

int BandSlider::valueAt(qreal y) const
{
    // The knob's centre travels between half a knob from each end, so it is whole at both.
    const qreal knob = scaled(kKnob);
    const qreal travel = std::max(1.0, track().height() - knob);
    const qreal share = 1.0 - std::clamp((y - (knob / 2)) / travel, 0.0, 1.0);
    return minimum() + qRound(share * (maximum() - minimum()));
}

void BandSlider::paintEvent(QPaintEvent* /*event*/)
{
    const Tokens& t = tokens(this);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    const QRectF line = track();
    const qreal corner = line.width() / 2;
    p.setBrush(t.track);
    p.drawRoundedRect(line, corner, corner);
    const qreal span = maximum() - minimum();
    const qreal share = span > 0 ? (value() - minimum()) / span : 0.5;
    const qreal knob = scaled(kKnob);
    const qreal y = line.bottom() - (knob / 2) - (share * std::max(0.0, line.height() - knob));
    const qreal middle = line.center().y();
    const bool faint = m_quiet || !isEnabled();
    p.setBrush(faint ? t.faint : t.accent);
    p.drawRoundedRect(QRectF(line.left(), std::min(y, middle), line.width(), std::abs(middle - y)), corner, corner);
    p.setBrush(faint ? t.faint : t.text);
    p.drawEllipse(QPointF(line.center().x(), y), knob / 2, knob / 2);
}

void BandSlider::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) {
        QAbstractSlider::mousePressEvent(event);
        return;
    }
    setSliderDown(true);
    setValue(valueAt(event->position().y()));
    event->accept();
}

void BandSlider::mouseMoveEvent(QMouseEvent* event)
{
    if (isSliderDown()) {
        setValue(valueAt(event->position().y()));
    }
    event->accept();
}

void BandSlider::mouseReleaseEvent(QMouseEvent* event)
{
    setSliderDown(false);
    event->accept();
}

// ---- days ----

DayButton::DayButton(const QString& shortName, const QString& name, QWidget* parent)
    : QAbstractButton(parent)
{
    setText(shortName);
    setCheckable(true);
    setToolTip(tk::ui::plainTip(name));
    setAccessibleName(name);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    connect(notifier(), &StyleNotifier::scaleChanged, this, &QWidget::updateGeometry);
}

DayButton::~DayButton() = default;

QSize DayButton::sizeHint() const
{
    return {scaled(kDayWidth), size::control()};
}

void DayButton::paintEvent(QPaintEvent* /*event*/)
{
    const Tokens& t = tokens(this);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    const QRectF box(0, 0, width(), height());
    const qreal corner = box.height() / 2;
    QColor fill = isChecked() ? t.accentStrong : t.fill;
    if (isDown()) {
        fill = isChecked() ? t.accentPressed : over(t.pressed, t.bg);
    } else if (underMouse()) {
        fill = isChecked() ? t.accentHover : over(t.hover, over(t.fill, t.bg));
    }
    p.setBrush(fill);
    p.drawRoundedRect(box, corner, corner);
    QFont f = tk::ui::font(isChecked() ? Role::BodyStrong : Role::Body);
    f.setPointSizeF(tk::ui::font(Role::Small).pointSizeF());
    p.setFont(f);
    p.setPen(isChecked() ? t.accentText : t.muted);
    p.drawText(box, Qt::AlignCenter, text());
}

DayPicker::DayPicker(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(u"dayPicker"_s);
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(scaled(kDayGap));
    const std::array<std::pair<const char*, const char*>, kDaysInWeek> kDays{{
        {QT_TRANSLATE_NOOP("radiobox::ui::player", "Mo"), QT_TRANSLATE_NOOP("radiobox::ui::player", "Monday")},
        {QT_TRANSLATE_NOOP("radiobox::ui::player", "Tu"), QT_TRANSLATE_NOOP("radiobox::ui::player", "Tuesday")},
        {QT_TRANSLATE_NOOP("radiobox::ui::player", "We"), QT_TRANSLATE_NOOP("radiobox::ui::player", "Wednesday")},
        {QT_TRANSLATE_NOOP("radiobox::ui::player", "Th"), QT_TRANSLATE_NOOP("radiobox::ui::player", "Thursday")},
        {QT_TRANSLATE_NOOP("radiobox::ui::player", "Fr"), QT_TRANSLATE_NOOP("radiobox::ui::player", "Friday")},
        {QT_TRANSLATE_NOOP("radiobox::ui::player", "Sa"), QT_TRANSLATE_NOOP("radiobox::ui::player", "Saturday")},
        {QT_TRANSLATE_NOOP("radiobox::ui::player", "Su"), QT_TRANSLATE_NOOP("radiobox::ui::player", "Sunday")},
    }};
    for (const auto& [shortName, name] : kDays) {
        auto* day = new DayButton(QCoreApplication::translate("radiobox::ui::player", shortName),
                                  QCoreApplication::translate("radiobox::ui::player", name), this);
        m_days << day;
        row->addWidget(day);
        connect(day, &DayButton::toggled, this, [this] { Q_EMIT daysChanged(days()); });
    }
    row->addStretch(1);
    connect(notifier(), &StyleNotifier::scaleChanged, this, [row] { row->setSpacing(scaled(kDayGap)); });
}

DayPicker::~DayPicker() = default;

quint8 DayPicker::days() const
{
    quint8 out = 0;
    for (int i = 0; i < m_days.size(); ++i) {
        if (m_days.at(i)->isChecked()) {
            out = static_cast<quint8>(out | (1U << i));
        }
    }
    return out;
}

void DayPicker::setDays(quint8 days)
{
    for (int i = 0; i < m_days.size(); ++i) {
        const QSignalBlocker quiet(m_days.at(i));
        m_days.at(i)->setChecked((days & (1U << i)) != 0);
    }
    Q_EMIT daysChanged(this->days());
}

// ---- menus ----

void setMenuBoxWidth(QMenu* menu, int px)
{
    const QMargins shadow = shadowMargins();
    menu->setMinimumWidth(scaled(px) + shadow.left() + shadow.right());
    menu->setProperty("boxWidth", px);
}

void addMenuNote(QMenu* menu, const QString& text)
{
    auto* note = new QWidget(menu);
    note->setObjectName(u"menuNote"_s);
    auto* column = new QVBoxLayout(note);
    column->setContentsMargins(0, gap::small(), 0, 0);
    column->setSpacing(0);
    column->addWidget(hairline(note));
    auto* words = new Paragraph(text, note);
    setRole(words, Role::Small);
    setTone(words, Tone::Muted);
    words->setContentsMargins(pad::list() + gap::small(), scaled(kNoteTop), pad::list(), scaled(kNoteBottom));
    // A menu sizes its parts by their size hints: the words are told their width, so they ask for
    // the lines they take at it.
    if (const int box = menu->property("boxWidth").toInt(); box > 0) {
        words->setFixedWidth(scaled(box) - (2 * gap::small()));
    }
    column->addWidget(words);
    auto* item = new QWidgetAction(menu);
    item->setDefaultWidget(note);
    item->setEnabled(false);
    menu->addAction(item);
}

} // namespace radiobox::ui::player
