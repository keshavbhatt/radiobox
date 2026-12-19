#include "ui/parts/station_card.h"

#include "tk/ui/icons.h"
#include "tk/ui/style.h"
#include "tk/ui/text.h"
#include "tk/ui/tokens.h"
#include "ui/parts/controls.h"
#include "ui/parts/picture_button.h"
#include "ui/parts/station_art.h"
#include "ui/parts/text_lines.h"

#include <QContextMenuEvent>
#include <QEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobird::ui {

namespace {

// In px at the base text size, as the mocks draw a card.
constexpr int kArtCorner = 8;
constexpr int kArtToName = 13;
constexpr int kNameToPlace = 5;
constexpr int kLetters = 44;
constexpr int kInset = 8;
constexpr int kPillHeight = 24;
constexpr int kPillPad = 8;
constexpr int kPillGap = 4;
constexpr int kPillGlyph = 14;
constexpr int kGo = 44;
constexpr int kGoDrop = 6;
constexpr int kGoBlur = 16;
constexpr int kMore = 24;
constexpr int kMoreInset = 6;
constexpr int kPin = 13;
constexpr int kPinGap = 5;
constexpr int kLeastWidth = 120;

QFont nameFont()
{
    return tk::ui::font(Role::BodyStrong);
}

QFont placeFont()
{
    return tk::ui::font(Role::Small);
}

/// The app colour as it is on a dark ground, whatever the theme: what stands on the dark pill.
QColor brightAccent()
{
    return deriveAccent(config().brand, true, config().mood).accent;
}

} // namespace

StationCard::StationCard(const model::Station& station, QWidget* parent)
    : QAbstractButton(parent)
    , m_more(new PictureButton(u"ellipsis"_s, tr("More"), kMore, this))
    , m_grip(new PictureButton(u"grip-vertical"_s, tr("Drag to reorder"), kMore, this))
{
    setObjectName(u"stationCard"_s);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_Hover);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_more->hide();
    m_grip->hide();
    m_grip->setFocusPolicy(Qt::NoFocus);
    m_grip->setCursor(Qt::OpenHandCursor);
    connect(m_more, &QAbstractButton::clicked, this, [this] { Q_EMIT menuRequested(m_more, {}); });
    connect(notifier(), &StyleNotifier::scaleChanged, this, [this] {
        updateGeometry();
        refresh();
    });
    setStation(station);
}

StationCard::~StationCard() = default;

void StationCard::setStation(const model::Station& station)
{
    m_station = station;
    setToolTip(tk::ui::plainTip(station.name));
    setAccessibleName(station.name);
    refresh();
}

void StationCard::setPlaying(bool playing)
{
    if (playing != m_playing) {
        m_playing = playing;
        refresh();
    }
}

void StationCard::setPinShown(bool shown)
{
    m_pinShown = shown;
    update();
}

void StationCard::setGripShown(bool shown)
{
    m_gripShown = shown;
    refresh();
}

QAbstractButton* StationCard::gripButton() const
{
    return m_grip;
}

void StationCard::setForcedHover(bool hover)
{
    m_forcedHover = hover;
    refresh();
}

bool StationCard::looksHovered() const
{
    return m_forcedHover || underMouse() || m_more->hasFocus();
}

QAbstractButton* StationCard::moreButton() const
{
    return m_more;
}

void StationCard::refresh()
{
    const QString place = m_station.placeAndStyle();
    setAccessibleDescription(m_playing ? tr("Playing. %1").arg(place) : place);
    m_more->setVisible(looksHovered() || hasFocus());
    const QRectF art = artRect();
    const int inset = scaled(kMoreInset);
    m_more->resize(m_more->sizeHint());
    m_more->move(qRound(art.right()) - inset - m_more->width(), qRound(art.top()) + inset);
    m_grip->setVisible(m_gripShown && looksHovered());
    m_grip->resize(m_grip->sizeHint());
    m_grip->move(qRound(art.left()) + inset, qRound(art.top()) + inset);
    update();
}

QRectF StationCard::artRect() const
{
    const int pad = pad::row();
    const qreal side = std::max(0, width() - (2 * pad));
    return {static_cast<qreal>(pad), static_cast<qreal>(pad), side, side};
}

int StationCard::heightForWidth(int width) const
{
    const int pad = pad::row();
    return pad + std::max(0, width - (2 * pad)) + scaled(kArtToName) + lineBox(nameFont()) + scaled(kNameToPlace) +
           lineBox(placeFont()) + pad;
}

QSize StationCard::sizeHint() const
{
    const int w = scaled(kLeastWidth);
    return {w, heightForWidth(w)};
}

QSize StationCard::minimumSizeHint() const
{
    return sizeHint();
}

bool StationCard::event(QEvent* event)
{
    switch (event->type()) {
    case QEvent::HoverEnter:
    case QEvent::HoverLeave:
    case QEvent::Leave:
        refresh();
        break;
    default:
        break;
    }
    if (isMenuKey(event)) {
        Q_EMIT menuRequested(nullptr, mapToGlobal(rect().center()));
        return true;
    }
    return QAbstractButton::event(event);
}

void StationCard::resizeEvent(QResizeEvent* event)
{
    QAbstractButton::resizeEvent(event);
    refresh();
}

void StationCard::focusInEvent(QFocusEvent* event)
{
    QAbstractButton::focusInEvent(event);
    refresh();
}

void StationCard::focusOutEvent(QFocusEvent* event)
{
    QAbstractButton::focusOutEvent(event);
    refresh();
}

void StationCard::contextMenuEvent(QContextMenuEvent* event)
{
    Q_EMIT menuRequested(nullptr, event->globalPos());
}

void StationCard::paintEvent(QPaintEvent* /*event*/)
{
    const Tokens& t = tokens();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const bool hover = looksHovered();
    if (hover || isDown()) {
        QPainterPath box;
        box.addRoundedRect(QRectF(rect()), radius::card(), radius::card());
        p.fillPath(box, t.panel);
    }
    const QRectF art = artRect();
    paintStationArt(&p, art, m_station, scaled(kArtCorner), ArtLook{.letters = kLetters, .song = false});
    if (m_playing) {
        paintPill(&p, art);
    } else if (hover) {
        paintGo(&p, art);
    }
    paintWords(&p, art);
}

void StationCard::paintPill(QPainter* painter, const QRectF& art) const
{
    QFont f = tk::ui::font(Role::Small);
    f.setWeight(tk::ui::font(Role::BodyStrong).weight());
    const QString words = tr("Playing");
    const int glyph = scaled(kPillGlyph);
    const qreal wide = scaled(kPillPad) + glyph + scaled(kPillGap) + QFontMetricsF(f).horizontalAdvance(words) +
                       scaled(kPillPad);
    const qreal high = scaled(kPillHeight);
    const QRectF pill(art.left() + scaled(kInset), art.bottom() - scaled(kInset) - high, wide, high);
    painter->setPen(Qt::NoPen);
    painter->setBrush(onPicture::pill());
    painter->drawRoundedRect(pill, high / 2, high / 2);
    painter->drawPixmap(QPointF(pill.left() + scaled(kPillPad), pill.center().y() - (glyph / 2.0)),
                        icons::pixmap(u"audio-lines"_s, brightAccent(), glyph, devicePixelRatioF()));
    painter->setFont(f);
    painter->setPen(color(Tone::White));
    painter->drawText(pill.adjusted(scaled(kPillPad) + glyph + scaled(kPillGap), 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter,
                      words);
}

void StationCard::paintGo(QPainter* painter, const QRectF& art) const
{
    const Tokens& t = tokens();
    const qreal side = scaled(kGo);
    const QRectF go(art.right() - scaled(kInset) - side, art.bottom() - scaled(kInset) - side, side, side);
    const qreal blur = scaled(kGoBlur);
    QRadialGradient shade(go.center() + QPointF(0, scaled(kGoDrop)), (side / 2) + blur);
    shade.setColorAt((side / 2 - (blur / 2)) / ((side / 2) + blur), onPicture::shadow());
    shade.setColorAt(1, Qt::transparent);
    painter->setPen(Qt::NoPen);
    painter->setBrush(shade);
    painter->drawEllipse(go.center() + QPointF(0, scaled(kGoDrop)), (side / 2) + blur, (side / 2) + blur);
    painter->setBrush(t.accentStrong);
    painter->drawEllipse(go);
    const int glyph = size::icon();
    painter->drawPixmap(QPointF(go.center().x() - (glyph / 2.0), go.center().y() - (glyph / 2.0)),
                        icons::pixmap(u"play"_s, t.accentText, glyph, devicePixelRatioF()));
}

void StationCard::paintWords(QPainter* painter, const QRectF& art) const
{
    const Tokens& t = tokens();
    const QFont name = nameFont();
    const QFont place = placeFont();
    const qreal left = art.left();
    const qreal wide = art.width();
    QRectF nameBox(left, art.bottom() + scaled(kArtToName), wide, lineBox(name));
    if (m_pinShown && m_station.pinned) {
        const int pin = scaled(kPin);
        painter->drawPixmap(QPointF(left, nameBox.center().y() - (pin / 2.0)),
                            icons::pixmap(u"pin"_s, t.accent, pin, devicePixelRatioF()));
        nameBox.setLeft(left + pin + scaled(kPinGap));
    }
    painter->setFont(name);
    painter->setPen(m_playing ? t.accent : t.text);
    painter->drawText(nameBox, Qt::AlignLeft | Qt::AlignVCenter,
                      isolated(QFontMetrics(name).elidedText(m_station.name, Qt::ElideRight, qFloor(nameBox.width()))));
    const QRectF placeBox(left, nameBox.bottom() + scaled(kNameToPlace), wide, lineBox(place));
    painter->setFont(place);
    painter->setPen(t.muted);
    painter->drawText(placeBox, Qt::AlignLeft | Qt::AlignVCenter,
                      isolated(QFontMetrics(place).elidedText(m_station.placeAndStyle(), Qt::ElideRight, qFloor(wide))));
}

} // namespace radiobird::ui
