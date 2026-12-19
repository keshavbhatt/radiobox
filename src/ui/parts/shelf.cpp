#include "ui/parts/shelf.h"

#include "tk/ui/buttons.h"
#include "tk/ui/style.h"
#include "tk/ui/text.h"
#include "ui/parts/station_art.h"
#include "ui/parts/station_card.h"
#include "ui/parts/text_lines.h"

#include <QHBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobird::ui {

namespace {

// In px at the base text size, as the mocks draw a style tile.
constexpr int kTileHeight = 72;
constexpr int kTilePadX = 14;
constexpr int kTilePadY = 12;
constexpr int kTileShift = 30;
constexpr qreal kTileFrom[] = {0.56, 0.40};
constexpr qreal kTileTo[] = {0.54, 0.24};
constexpr qreal kTileAngle = 140;
constexpr int kTileLeastWidth = 96;
constexpr int kCardGap = 4;
constexpr int kTileGap = 12;

} // namespace

EvenRow::EvenRow(int gap, QWidget* parent)
    : QWidget(parent)
    , m_gap(gap)
{
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    connect(notifier(), &StyleNotifier::scaleChanged, this, [this] {
        updateGeometry();
        place();
    });
}

EvenRow::~EvenRow() = default;

void EvenRow::addPart(QWidget* part)
{
    part->setParent(this);
    m_parts << part;
    updateGeometry();
    place();
}

void EvenRow::clear()
{
    for (QWidget* part : std::as_const(m_parts)) {
        part->hide();
        part->deleteLater();
    }
    m_parts.clear();
    updateGeometry();
}

void EvenRow::truncate(int count)
{
    while (m_parts.size() > std::max(0, count)) {
        QWidget* part = m_parts.takeLast();
        part->hide();
        part->deleteLater();
    }
    updateGeometry();
    place();
}

void EvenRow::setColumns(int columns)
{
    if (columns != m_columns) {
        m_columns = std::max(1, columns);
        updateGeometry();
        place();
    }
}

void EvenRow::setRows(int rows)
{
    if (rows != m_rows) {
        m_rows = std::max(0, rows);
        updateGeometry();
        place();
    }
}

int EvenRow::rowsShown() const
{
    const int needed = static_cast<int>((m_parts.size() + m_columns - 1) / m_columns);
    return m_rows == 0 ? needed : std::min(m_rows, std::max(1, needed));
}

int EvenRow::rowHeight(int column) const
{
    int high = 0;
    for (const QWidget* part : m_parts) {
        const int own = part->heightForWidth(column);
        high = std::max(high, own > 0 ? own : part->sizeHint().height());
    }
    return high;
}

int EvenRow::columnWidth(int width) const
{
    const int gap = scaled(m_gap);
    return std::max(0, (width - ((m_columns - 1) * gap)) / m_columns);
}

int EvenRow::heightForWidth(int width) const
{
    const int rows = rowsShown();
    if (rows <= 0) {
        return 0;
    }
    return (rows * rowHeight(columnWidth(width))) + ((rows - 1) * scaled(m_gap));
}

QSize EvenRow::sizeHint() const
{
    int wide = 0;
    for (const QWidget* part : m_parts) {
        wide = std::max(wide, part->sizeHint().width());
    }
    const int width = (m_columns * wide) + ((m_columns - 1) * scaled(m_gap));
    return {width, heightForWidth(width)};
}

QSize EvenRow::minimumSizeHint() const
{
    return {0, heightForWidth(sizeHint().width())};
}

void EvenRow::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    place();
}

void EvenRow::place()
{
    // As tall as the parts are at this width: a fixed height, so the layouts above need not
    // ask for a height for each width.
    if (const int high = heightForWidth(width()); high != minimumHeight() || high != maximumHeight()) {
        setFixedHeight(high);
    }
    const int gap = scaled(m_gap);
    const int column = columnWidth(width());
    const int high = rowHeight(column);
    const int shown = rowsShown() * m_columns;
    // The pixels the division leaves over go to the first columns, one each.
    const int spare = width() - (m_columns * column) - ((m_columns - 1) * gap);
    for (int i = 0; i < m_parts.size(); ++i) {
        QWidget* part = m_parts.at(i);
        if (i >= shown) {
            part->hide();
            continue;
        }
        const int col = i % m_columns;
        const int row = i / m_columns;
        const int x = (col * (column + gap)) + std::min(col, spare);
        const int wide = column + (col < spare ? 1 : 0);
        part->setGeometry(x, row * (high + gap), wide, high);
        part->show();
    }
}

StyleTile::StyleTile(const model::Style& style, QWidget* parent)
    : QAbstractButton(parent)
    , m_style(style)
{
    setText(style.name);
    setToolTip(tk::ui::plainTip(style.name));
    setAccessibleName(style.name);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
}

StyleTile::~StyleTile() = default;

QSize StyleTile::sizeHint() const
{
    return {scaled(kTileLeastWidth), scaled(kTileHeight)};
}

QSize StyleTile::minimumSizeHint() const
{
    return sizeHint();
}

void StyleTile::paintEvent(QPaintEvent* /*event*/)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF box(rect());
    QPainterPath shape;
    shape.addRoundedRect(box, radius::card(), radius::card());
    QLinearGradient fill = cssGradient(box, kTileAngle);
    model::Station named;
    named.name = m_style.name;
    named.hue = m_style.hue;
    const int hue = hueOf(named);
    fill.setColorAt(0, groundColor(hue, kTileFrom[0], kTileFrom[1], kWordsOnGround));
    fill.setColorAt(1, groundColor(hue + kTileShift, kTileTo[0], kTileTo[1], kWordsOnGround));
    p.fillPath(shape, fill);
    const QFont f = tk::ui::font(Role::BodyStrong);
    p.setFont(f);
    p.setPen(color(Tone::White));
    const QRectF words = box.adjusted(scaled(kTilePadX), scaled(kTilePadY), -scaled(kTilePadX), 0);
    p.drawText(QRectF(words.topLeft(), QSizeF(words.width(), lineBox(f))), Qt::AlignLeft | Qt::AlignVCenter,
               isolated(QFontMetrics(f).elidedText(m_style.name, Qt::ElideRight, qFloor(words.width()))));
}

int Shelf::bleed()
{
    return pad::row();
}

Shelf::Shelf(const QString& title, const QString& link, Kind kind, QWidget* parent)
    : QWidget(parent)
    , m_kind(kind)
    , m_title(new Line(title, Role::Heading, Tone::Text, leading::kHeading, this))
    , m_row(new EvenRow(kind == Kind::Stations ? kCardGap : kTileGap, this))
{
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(gap::related());
    auto* head = new QHBoxLayout;
    head->setContentsMargins(bleed(), 0, bleed(), 0);
    head->setSpacing(gap::items());
    head->addWidget(m_title, 1, Qt::AlignVCenter);
    if (!link.isEmpty()) {
        m_link = button(link, tk::ui::Kind::Link, Size::Default, {}, this);
        head->addWidget(m_link, 0, Qt::AlignVCenter);
        connect(m_link, &QPushButton::clicked, this, &Shelf::linkClicked);
    }
    column->addLayout(head);
    if (kind == Kind::Styles) {
        auto* inset = new QHBoxLayout;
        inset->setContentsMargins(bleed(), 0, bleed(), 0);
        inset->addWidget(m_row);
        column->addLayout(inset);
    } else {
        column->addWidget(m_row);
    }
}

Shelf::~Shelf() = default;

void Shelf::setTitle(const QString& title)
{
    static_cast<Line*>(m_title)->setText(title);
}

void Shelf::setStations(const model::Stations& stations)
{
    m_stations = stations;
    showStations();
}

void Shelf::showStations()
{
    const auto all = static_cast<int>(m_stations.size());
    const int shown = m_row->rows() == 0 ? all : std::min(all, m_row->columns() * m_row->rows());
    const QList<StationCard*> made = cards();
    m_row->truncate(shown);
    for (int i = 0; i < shown; ++i) {
        const model::Station& station = m_stations.at(i);
        StationCard* card = made.value(i);
        if (card == nullptr) {
            card = new StationCard(station, m_row);
            connect(card, &StationCard::clicked, this, [this, card] { Q_EMIT stationClicked(card->station()); });
            connect(card, &StationCard::menuRequested, this, [this, card](QWidget* anchor, const QPoint& at) {
                Q_EMIT stationMenuRequested(card->station(), anchor, at);
            });
            m_row->addPart(card);
        } else {
            card->setStation(station);
        }
        card->setPlaying(!m_playing.isEmpty() && station.id == m_playing);
    }
}

void Shelf::setStyles(const QList<model::Style>& styles)
{
    m_row->clear();
    for (const model::Style& style : styles) {
        auto* tile = new StyleTile(style, m_row);
        connect(tile, &StyleTile::clicked, this, [this, name = style.name] { Q_EMIT styleClicked(name); });
        m_row->addPart(tile);
    }
}

void Shelf::setPlaying(const QString& stationId)
{
    m_playing = stationId;
    for (StationCard* card : cards()) {
        card->setPlaying(!stationId.isEmpty() && card->station().id == stationId);
    }
}

void Shelf::setColumns(int columns)
{
    m_row->setColumns(columns);
    if (m_kind == Kind::Stations) {
        showStations();
    }
}

void Shelf::setRows(int rows)
{
    m_row->setRows(rows);
    if (m_kind == Kind::Stations) {
        showStations();
    }
}

QList<StationCard*> Shelf::cards() const
{
    QList<StationCard*> out;
    for (QWidget* part : m_row->parts()) {
        if (auto* card = qobject_cast<StationCard*>(part)) {
            out << card;
        }
    }
    return out;
}

} // namespace radiobird::ui
