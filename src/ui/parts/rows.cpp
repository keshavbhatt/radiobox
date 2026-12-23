#include "ui/parts/rows.h"

#include "tk/ui/buttons.h"
#include "tk/ui/icons.h"
#include "tk/ui/progress.h"
#include "tk/ui/style.h"
#include "tk/ui/text.h"
#include "tk/ui/tokens.h"
#include "ui/parts/controls.h"
#include "ui/parts/station_art.h"
#include "ui/parts/text_lines.h"

#include <QContextMenuEvent>
#include <QEvent>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QShortcut>
#include <QTime>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobox::ui {

namespace {

// In px at the base text size, as the mocks draw a row.
constexpr int kRowPadY = 8;
constexpr int kArt = 40;
constexpr int kArtAfter = 2;
/// How much nearer the drag handle sits to the edge and to the picture.
constexpr int kGripPull = 4;
constexpr int kDeadGlyph = 13;
constexpr int kDeadGap = 5;
constexpr int kPin = 13;
constexpr int kPinGap = 5;
constexpr int kStationColumn = 150;
constexpr qreal kFaded = 0.5;

QVBoxLayout* words(QWidget* first, QWidget* second)
{
    auto* column = new QVBoxLayout;
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(gap::small());
    column->addWidget(first);
    column->addWidget(second);
    return column;
}

QLabel* meta(const QString& text, QWidget* parent)
{
    QLabel* out = label(text, Role::Small, Tone::Muted, parent);
    out->setFont(numeric(out->font()));
    return out;
}

/// Keeps a time of day as wide as the widest the locale writes ("12:58 pm", "23:58"), so the
/// columns before it line up from row to row, at every text size.
class TimeWidth : public QObject
{
public:
    explicit TimeWidth(QLabel* time)
        : QObject(time)
    {
        time->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        time->installEventFilter(this);
        fit(time);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::FontChange) {
            fit(static_cast<QLabel*>(watched));
        }
        return false;
    }

private:
    static void fit(QLabel* time)
    {
        constexpr int kHours = 24;
        constexpr int kWideMinute = 58;
        const QFontMetricsF metrics(time->font());
        qreal widest = 0;
        for (int hour = 0; hour < kHours; ++hour) {
            const QString text = timeOfDay(QTime(hour, kWideMinute));
            widest = std::max(widest, metrics.horizontalAdvance(text));
        }
        // Up to the next pixel and one more: the label rounds its own measure on its own.
        const QMargins margins = time->contentsMargins();
        time->setMinimumWidth(static_cast<int>(std::ceil(widest)) + 1 + margins.left() + margins.right() +
                              (2 * time->margin()));
    }
};

} // namespace

RowFrame::RowFrame(QWidget* parent)
    : QAbstractButton(parent)
    , m_row(new QHBoxLayout(this))
{
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_Hover);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    m_row->setContentsMargins(pad::row(), scaled(kRowPadY), pad::row(), scaled(kRowPadY));
    m_row->setSpacing(gap::items());
}

RowFrame::~RowFrame() = default;

void RowFrame::setCurrent(bool current)
{
    m_current = current;
    update();
}

void RowFrame::setForcedHover(bool hover)
{
    m_forcedHover = hover;
    update();
}

QSize RowFrame::sizeHint() const
{
    const QSize hint = m_row->sizeHint();
    return {hint.width(), std::max(hint.height(), size::row())};
}

QSize RowFrame::minimumSizeHint() const
{
    return {m_row->minimumSize().width(), sizeHint().height()};
}

bool RowFrame::event(QEvent* event)
{
    if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverLeave) {
        update();
    }
    if (isMenuKey(event)) {
        Q_EMIT menuRequested(nullptr, mapToGlobal(rect().center()));
        return true;
    }
    return QAbstractButton::event(event);
}

void RowFrame::contextMenuEvent(QContextMenuEvent* event)
{
    Q_EMIT menuRequested(nullptr, event->globalPos());
}

void RowFrame::paintEvent(QPaintEvent* /*event*/)
{
    const Tokens& t = tokens(this);
    QColor ground;
    if (m_current) {
        ground = t.accentSoft;
    } else if (isDown()) {
        ground = t.pressed;
    } else if (m_forcedHover || underMouse()) {
        ground = t.hover;
    }
    if (!ground.isValid()) {
        return;
    }
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath box;
    box.addRoundedRect(QRectF(rect()), radius::control, radius::control);
    p.fillPath(box, ground);
}

MarkedName::MarkedName(QWidget* parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    setFont(tk::ui::font(Role::BodyStrong));
    connect(notifier(), &StyleNotifier::scaleChanged, this, [this] { setFont(tk::ui::font(Role::BodyStrong)); });
}

MarkedName::~MarkedName() = default;

void MarkedName::setName(const QString& name, const QString& match)
{
    m_name = name;
    m_match = match;
    setAccessibleName(name);
    updateGeometry();
    update();
}

void MarkedName::setPinned(bool pinned)
{
    m_pinned = pinned;
    setAccessibleDescription(pinned ? tr("Pinned to the top") : QString());
    update();
}

int MarkedName::pinRoom() const
{
    return m_pinned ? scaled(kPin) + scaled(kPinGap) : 0;
}

bool MarkedName::isCut() const
{
    return fontMetrics().horizontalAdvance(m_name) > width() - pinRoom();
}

QSize MarkedName::sizeHint() const
{
    return {pinRoom() + fontMetrics().horizontalAdvance(m_name), lineBox(font())};
}

QSize MarkedName::minimumSizeHint() const
{
    return {0, lineBox(font())};
}

void MarkedName::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        updateGeometry();
    }
}

void MarkedName::paintEvent(QPaintEvent* /*event*/)
{
    const Tokens& t = tokens(this);
    QPainter p(this);
    p.setOpacity(isEnabled() ? 1.0 : kFaded);
    QRectF box(rect());
    if (m_pinned) {
        const int pin = scaled(kPin);
        p.drawPixmap(QPointF(0, (height() - pin) / 2.0), icons::pixmap(u"pin"_s, t.accent, pin, devicePixelRatioF()));
        box.setLeft(pinRoom());
    }
    const QFontMetrics fm(font());
    const QString shown = fm.elidedText(m_name, Qt::ElideRight, qFloor(box.width()));
    const QString tip = shown != m_name ? tk::ui::plainTip(m_name) : QString();
    if (toolTip() != tip) {
        setToolTip(tip);
    }
    const auto [at, end] = matchIn(m_name, m_match);
    // The words up to the cut keep their places, so the marked part is drawn where it stands.
    const qsizetype kept = shown == m_name ? m_name.size() : std::max<qsizetype>(0, shown.size() - 1);
    qreal x = box.left();
    const auto draw = [&](qsizetype from, qsizetype to, const QColor& ink) {
        if (to <= from) {
            return;
        }
        const QString piece = m_name.mid(from, to - from);
        p.setPen(ink);
        p.drawText(QRectF(x, box.top(), box.right() - x, box.height()), Qt::AlignLeft | Qt::AlignVCenter, piece);
        x += fm.horizontalAdvance(piece);
    };
    if (hasRightToLeft(shown) || layoutDirection() == Qt::RightToLeft) {
        // Drawn whole in its own direction: pieces placed one after another from the left would
        // put an Arabic or Hebrew name's words in the wrong order.
        p.setPen(t.text);
        p.drawText(box, Qt::AlignLeft | Qt::AlignVCenter, isolated(shown));
        return;
    }
    if (at < 0) {
        draw(0, kept, t.text);
    } else {
        draw(0, std::min(at, kept), t.text);
        draw(std::min(at, kept), std::min(end, kept), t.accent);
        draw(std::min(end, kept), kept, t.text);
    }
    if (kept < m_name.size()) {
        p.setPen(t.text);
        p.drawText(QRectF(x, box.top(), box.right() - x, box.height()), Qt::AlignLeft | Qt::AlignVCenter,
                   QString(QChar(0x2026)));
    }
}

StationRow::StationRow(const model::Station& station, QWidget* parent)
    : RowFrame(parent)
    , m_station(station)
    , m_art(new StationArt(kArt, this))
    , m_name(new MarkedName(this))
    , m_place(new Line(station.placeAndStyle(), Role::Small, Tone::Muted, leading::kBody, this))
    , m_dead(new QWidget(this))
    , m_new(badge(tr("New"), BadgeKind::Success, this))
    , m_live(new Icon(u"audio-lines"_s, Tone::Accent, size::icon(), this))
    , m_meta(meta(station.format(), this))
    , m_try(button(tr("Try anyway"), tk::ui::Kind::Default, Size::Small, {}, this))
    , m_heart(heartButton(Size::Small, this))
    , m_more(iconButton(u"ellipsis"_s, tr("More"), {}, tk::ui::Kind::Flat, Size::Small, this))
{
    setObjectName(u"stationRow"_s);
    setAccessibleName(station.name);
    m_art->setStation(station);
    m_name->setName(station.name);
    m_place->setToolTip(tk::ui::plainTip(station.placeAndStyle()));
    m_live->setToolTip(tr("Playing"));
    m_try->setToolTip(tr("Play it now: it may answer again"));

    auto* dead = new QHBoxLayout(m_dead);
    dead->setContentsMargins(0, 0, 0, 0);
    dead->setSpacing(scaled(kDeadGap));
    dead->addWidget(new Icon(u"circle-alert"_s, Tone::Muted, scaled(kDeadGlyph), m_dead));
    dead->addWidget(new Line(tr("Not answering lately"), Role::Small, Tone::Muted, leading::kBody, m_dead), 1);

    auto* second = new QWidget(this);
    auto* stack = new QHBoxLayout(second);
    stack->setContentsMargins(0, 0, 0, 0);
    stack->addWidget(m_place, 1);
    stack->addWidget(m_dead, 1);

    QHBoxLayout* r = row();
    r->addWidget(m_art);
    r->addSpacing(scaled(kArtAfter));
    QVBoxLayout* lines = words(m_name, second);
    r->addLayout(lines, 1);
    r->setAlignment(lines, Qt::AlignVCenter);
    r->addWidget(m_new);
    r->addWidget(m_live);
    r->addWidget(m_meta);
    auto* actions = new QHBoxLayout;
    actions->setSpacing(gap::small());
    actions->addWidget(m_try);
    actions->addWidget(m_heart);
    actions->addWidget(m_more);
    r->addLayout(actions);

    connect(m_heart, &QToolButton::clicked, this, [this] { Q_EMIT favouriteToggled(!isHeartOn(m_heart)); });
    connect(m_more, &QToolButton::clicked, this, [this] { Q_EMIT menuRequested(m_more, {}); });
    connect(m_try, &QPushButton::clicked, this, &QAbstractButton::click);
    m_live->hide();
    refresh();
}

StationRow::~StationRow() = default;

void StationRow::setStation(const model::Station& station)
{
    m_station = station;
    setAccessibleName(station.name);
    m_art->setStation(station);
    m_name->setName(station.name);
    m_name->setPinned(m_pinShown && station.pinned);
    m_place->setText(station.placeAndStyle());
    m_place->setToolTip(tk::ui::plainTip(station.placeAndStyle()));
    m_meta->setText(station.format());
    refresh();
    const bool blank = !station.isValid();
    m_heart->setVisible(!blank);
    m_more->setVisible(!blank);
    if (blank) {
        m_new->hide();
        m_try->hide();
        m_dead->hide();
    }
}

void StationRow::setMatch(const QString& match)
{
    m_name->setName(m_station.name, match);
}

void StationRow::setFavourite(bool favourite)
{
    setHeart(m_heart, favourite);
}

void StationRow::setPlaying(bool playing)
{
    setCurrent(playing);
    m_live->setVisible(playing);
}

void StationRow::setMeta(const QString& meta)
{
    m_meta->setText(meta.isEmpty() ? m_station.format() : meta);
}

void StationRow::setGripShown(bool shown)
{
    if (shown == (m_grip != nullptr)) {
        return;
    }
    if (!shown) {
        delete m_grip;
        m_grip = nullptr;
        return;
    }
    auto* grip = new Icon(u"grip-vertical"_s, Tone::Faint, size::icon(), this);
    grip->setToolTip(tr("Drag to reorder"));
    grip->setCursor(Qt::OpenHandCursor);
    // An icon lets the pointer through to its row; the grip is held and carried itself.
    grip->setAttribute(Qt::WA_TransparentForMouseEvents, false);
    // The handle's dots sit in the middle of its glyph: it takes less room than the glyph, so it
    // comes nearer the edge and the picture than the row's gaps.
    grip->setFixedWidth(size::icon() - (2 * scaled(kGripPull)));
    row()->insertWidget(0, grip);
    m_grip = grip;
}

void StationRow::setPinShown(bool shown)
{
    m_pinShown = shown;
    m_name->setPinned(shown && m_station.pinned);
}

void StationRow::refresh()
{
    const bool dead = !m_station.answering;
    m_art->setFaded(dead);
    m_name->setEnabled(!dead);
    m_place->setVisible(!dead);
    m_dead->setVisible(dead);
    m_try->setVisible(dead);
    m_new->setVisible(m_station.isNew);
    setAccessibleDescription(dead ? tr("Not answering lately") : m_station.placeAndStyle());
}

SongRow::SongRow(const model::Song& song, const Options& options, QWidget* parent)
    : RowFrame(parent)
    , m_song(song)
    , m_title(new Line(song.title, Role::BodyStrong, Tone::Text, leading::kBody, this))
    , m_artist(new Line(song.artist, Role::Small, Tone::Muted, leading::kBody, this))
{
    setObjectName(u"songRow"_s);
    setAccessibleName(song.line());
    QHBoxLayout* r = row();
    if (options.picture) {
        m_art = new StationArt(kArt, this);
        m_art->setSong(true);
        r->addWidget(m_art);
        r->addSpacing(scaled(kArtAfter));
    }
    QVBoxLayout* lines = words(m_title, m_artist);
    r->addLayout(lines, 1);
    r->setAlignment(lines, Qt::AlignVCenter);
    if (!options.station.isEmpty()) {
        m_station = new Line(options.station, Role::Small, Tone::Muted, leading::kBody, this);
        m_station->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        m_station->setFixedWidth(scaled(kStationColumn));
        r->addWidget(m_station);
    }
    if (!options.time.isEmpty()) {
        m_time = meta(options.time, this);
        new TimeWidth(m_time);
        r->addWidget(m_time);
    }
    auto* actions = new QHBoxLayout;
    actions->setSpacing(gap::small());
    QToolButton* copy = iconButton(u"copy"_s, tr("Copy artist and title"), {}, tk::ui::Kind::Flat, Size::Small, this);
    QToolButton* search =
        iconButton(u"search"_s, tr("Search the web for this song"), {}, tk::ui::Kind::Flat, Size::Small, this);
    actions->addWidget(copy);
    actions->addWidget(search);
    connect(copy, &QToolButton::clicked, this, &SongRow::copyRequested);
    connect(search, &QToolButton::clicked, this, &SongRow::searchRequested);
    if (m_station != nullptr) {
        m_play = iconButton(u"play"_s, {}, {}, tk::ui::Kind::Flat, Size::Small, this);
        actions->addWidget(m_play);
        connect(m_play, &QToolButton::clicked, this, &SongRow::playRequested);
    }
    r->addLayout(actions);
    setSong(song, options);
}

void SongRow::setSong(const model::Song& song, const Options& options)
{
    m_song = song;
    setAccessibleName(song.line());
    m_title->setText(song.title);
    m_artist->setText(song.artist);
    if (m_art != nullptr) {
        if (song.coverFile.isEmpty() && options.from.isValid()) {
            // No cover: the station's own picture says more than a made-up one.
            m_art->setSong(false);
            m_art->setStation(options.from);
        } else {
            model::Station tint;
            tint.hue = options.hue;
            m_art->setSong(true);
            m_art->setStation(tint);
        }
        m_art->setCover(song.coverFile);
    }
    if (m_station != nullptr) {
        m_station->setText(options.station);
        m_station->setVisible(options.stationColumn);
    }
    if (m_time != nullptr) {
        m_time->setText(options.time);
    }
    if (m_play != nullptr) {
        const QString tip = tr("Play %1").arg(options.station);
        m_play->setToolTip(tk::ui::plainTip(tip));
        m_play->setAccessibleName(tip);
        m_play->setVisible(options.playAction && !options.station.isEmpty());
    }
}

SongRow::~SongRow() = default;

namespace {

/// As round as a song's picture.
constexpr int kLiveCorner = 8;

/// The mark of the recording being made: a red dot on a soft red square, as large as a picture.
class LiveMark : public QWidget
{
public:
    explicit LiveMark(QWidget* parent)
        : QWidget(parent)
    {
        setFixedSize(scaled(kArt), scaled(kArt));
        auto* centre = new QHBoxLayout(this);
        centre->setContentsMargins(0, 0, 0, 0);
        centre->addWidget(new Icon(u"circle-dot"_s, Tone::Danger, size::icon(), this), 0, Qt::AlignCenter);
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(tokens().dangerSoft);
        const qreal corner = scaled(kLiveCorner);
        p.drawRoundedRect(QRectF(rect()), corner, corner);
    }
};

} // namespace

RecordingRow::RecordingRow(const QString& name, const QString& line, int hue, const QString& size, QWidget* parent)
    : RowFrame(parent)
    , m_live(false)
{
    m_art = new StationArt(kArt, this);
    model::Station tint;
    tint.hue = hue;
    m_art->setStation(tint);
    m_art->setSong(true);
    row()->addWidget(m_art);
    row()->addSpacing(scaled(kArtAfter));
    build(name, line);
    m_size = meta(size, this);
    row()->addWidget(m_size);
    auto* actions = new QHBoxLayout;
    actions->setSpacing(gap::small());
    QToolButton* play = iconButton(u"play"_s, tr("Play"), {}, tk::ui::Kind::Flat, Size::Small, this);
    QToolButton* show = iconButton(u"folder-open"_s, tr("Show in folder"), {}, tk::ui::Kind::Flat, Size::Small, this);
    QToolButton* remove =
        iconButton(u"trash"_s, tr("Delete"), QKeySequence::Delete, tk::ui::Kind::Flat, Size::Small, this);
    actions->addWidget(play);
    actions->addWidget(show);
    actions->addWidget(remove);
    connect(play, &QToolButton::clicked, this, &RecordingRow::playRequested);
    connect(show, &QToolButton::clicked, this, &RecordingRow::showRequested);
    connect(remove, &QToolButton::clicked, this, &RecordingRow::removeRequested);
    // Delete deletes the row that has the keyboard. Held by every row's button, the key was
    // the window's many times over, so Qt let none of them have it.
    remove->setShortcut({});
    auto* deleteKey = new QShortcut(QKeySequence::Delete, this);
    deleteKey->setContext(Qt::WidgetWithChildrenShortcut);
    connect(deleteKey, &QShortcut::activated, this, &RecordingRow::removeRequested);
    row()->addLayout(actions);
    connect(this, &RowFrame::clicked, this, &RecordingRow::playRequested);
}

RecordingRow::RecordingRow(const QString& name, const QString& line, QWidget* parent, bool saving)
    : RowFrame(parent)
    , m_live(true)
{
    if (saving) {
        // A file about to be: drawn as the files are, not with the recording's red mark.
        m_art = new StationArt(kArt, this);
        m_art->setSong(true);
        row()->addWidget(m_art);
    } else {
        row()->addWidget(new LiveMark(this));
    }
    row()->addSpacing(scaled(kArtAfter));
    build(name, line);
    if (saving) {
        auto* ring = new tk::ui::BusyRing(false, this);
        ring->setToolTip(tr("Saving"));
        row()->addWidget(ring);
        return;
    }
    QPushButton* stop = button(tr("Stop"), tk::ui::Kind::Default, Size::Small, {}, this);
    stop->setToolTip(tr("Stop recording"));
    connect(stop, &QPushButton::clicked, this, &RecordingRow::stopRequested);
    row()->addWidget(stop);
}

RecordingRow::~RecordingRow() = default;

void RecordingRow::build(const QString& name, const QString& line)
{
    setObjectName(m_live ? u"liveRecordingRow"_s : u"recordingRow"_s);
    setAccessibleName(name);
    m_title = new Line(name, Role::BodyStrong, Tone::Text, leading::kBody, this);
    m_title->setToolTip(tk::ui::plainTip(name));
    // Cut with "..." and the whole line in a tooltip: a long station name must not push the
    // recording's length out of sight unmarked.
    m_line = new Line(line, Role::Small, m_live ? Tone::Danger : Tone::Muted, leading::kBody, this);
    m_line->setFont(numeric(m_line->font()));
    QVBoxLayout* lines = words(m_title, m_line);
    row()->addLayout(lines, 1);
    row()->setAlignment(lines, Qt::AlignVCenter);
}

void RecordingRow::setLine(const QString& line)
{
    m_line->setText(line);
}

void RecordingRow::setFile(const QString& name, const QString& line, int hue, const QString& size)
{
    setAccessibleName(name);
    m_title->setText(name);
    m_title->setToolTip(tk::ui::plainTip(name));
    m_line->setText(line);
    if (m_art != nullptr) {
        model::Station tint;
        tint.hue = hue;
        m_art->setStation(tint);
    }
    if (m_size != nullptr) {
        m_size->setText(size);
    }
}

std::pair<qsizetype, qsizetype> matchIn(const QString& name, const QString& match)
{
    // Each letter folded on its own, so every folded letter knows the letter it came from.
    const auto fold = [](const QString& text, QList<qsizetype>* from) {
        QString out;
        for (qsizetype i = 0; i < text.size(); ++i) {
            const QString one = QString(text.at(i)).normalized(QString::NormalizationForm_D).toCaseFolded();
            for (const QChar c : one) {
                if (c.category() == QChar::Mark_NonSpacing) {
                    continue;
                }
                out += c;
                if (from != nullptr) {
                    from->append(i);
                }
            }
        }
        return out;
    };
    QList<qsizetype> from;
    const QString folded = fold(name, &from);
    const QString wanted = fold(match, nullptr);
    const qsizetype at = wanted.isEmpty() ? -1 : folded.indexOf(wanted);
    if (at < 0) {
        return {-1, -1};
    }
    // An accent written after its letter stays with it.
    qsizetype end = from.at(at + wanted.size() - 1) + 1;
    while (end < name.size() && name.at(end).category() == QChar::Mark_NonSpacing) {
        ++end;
    }
    return {from.at(at), end};
}

} // namespace radiobox::ui
