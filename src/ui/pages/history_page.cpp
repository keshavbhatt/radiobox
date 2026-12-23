#include "ui/pages/history_page.h"

#include "tk/ui/buttons.h"
#include "tk/ui/choices.h"
#include "tk/ui/fields.h"
#include "tk/ui/overlays.h"
#include "tk/ui/progress.h"
#include "tk/ui/style.h"
#include "tk/ui/surfaces.h"
#include "tk/ui/text.h"
#include "ui/parts/recycle_list.h"
#include "ui/parts/rows.h"
#include "ui/parts/shelf.h"
#include "ui/parts/station_art.h"
#include "ui/player/player_text.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QFontMetrics>
#include <QLocale>
#include <QMenu>
#include <QPushButton>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobox::ui {

namespace {

/// Reading the history longer than this shows that it is under way.
constexpr int kReadingAfterMs = 300;

/// The search field in the head, at the base text size, as the mock draws it.
constexpr int kSearchWide = 220;
/// The station's name on the button that shows every station's songs again, at most this wide.
constexpr int kStationNameWide = 200;
/// The kinds of rows: the first day's heading, the other days' (with the room between days),
/// a song and a station.
enum Kind : std::uint8_t
{
    kFirstDay,
    kDay,
    kSong,
    kStation,
};
constexpr int kMinutesInHour = 60;
constexpr int kSecondsInMinute = 60;

QString lengthText(int seconds)
{
    const int minutes = std::max(1, (seconds + (kSecondsInMinute / 2)) / kSecondsInMinute);
    if (minutes < kMinutesInHour) {
        return HistoryPage::tr("%1 min").arg(minutes);
    }
    const int hours = minutes / kMinutesInHour;
    const int rest = minutes % kMinutesInHour;
    return rest == 0 ? HistoryPage::tr("%1 h").arg(hours) : HistoryPage::tr("%1 h %2 min").arg(hours).arg(rest);
}

} // namespace

HistoryPage::HistoryPage(model::Library& library, model::Player& player, QWidget* parent)
    : Page(tr("History"), parent)
    , m_library(library)
    , m_player(player)
    , m_search(searchField(tr("Search stations"), {}, this))
    , m_searchButton(iconButton(u"search"_s, tr("Search stations"), QKeySequence(Qt::CTRL | Qt::Key_F),
                                tk::ui::Kind::Flat, Size::Default, this))
    , m_export(button(tr("Export..."), tk::ui::Kind::Default, Size::Default, u"upload"_s, this))
    , m_more(iconButton(u"ellipsis"_s, tr("More"), {}, tk::ui::Kind::Default, Size::Default, this))
    , m_clear(button(tr("Clear history..."), tk::ui::Kind::Default, Size::Default, u"trash"_s, this))
    , m_views(new SegmentBox({tr("Stations"), tr("Songs")}, 0, nullptr, widget()))
    , m_list(new QWidget(widget()))
    , m_rows(new RecycleList([this](int kind, QWidget* holder) { return makeRow(kind, holder); },
                             [this](QWidget* row, int index) { fillRow(row, index); }, m_list))
    , m_empty(new EmptyState(u"list-music"_s, tr("No songs yet"),
                             tr("Radiobox notes each song a station plays, so you can find it again. The list "
                                "stays on this computer."),
                             EmptyKind::Neutral, widget()))
    , m_emptyStations(new EmptyState(u"radio"_s, tr("No stations yet"),
                                     tr("Radiobox keeps the stations you play, so you can go back to one. The list "
                                        "stays on this computer."),
                                     EmptyKind::Neutral, widget()))
    , m_stationButton(button({}, tk::ui::Kind::Default, Size::Small, u"radio"_s, widget()))
    , m_nothingHolder(new QWidget(widget()))
{
    setObjectName(u"historyPage"_s);
    m_search->setFixedWidth(scaled(kSearchWide));
    m_export->setToolTip(tr("Save the list as a text or CSV file"));
    m_clear->setToolTip(tr("Forget the stations played. Favourites stay"));
    head()->addAction(m_search);
    head()->addAction(m_searchButton);
    head()->addAction(m_export);
    head()->addAction(m_more);
    head()->addAction(m_clear);
    connect(m_search, &QLineEdit::textChanged, this, &HistoryPage::rebuild);
    connect(m_searchButton, &QToolButton::clicked, this, [this] {
        m_searchButton->hide();
        m_search->show();
        m_search->setFocus();
    });
    connect(m_search, &QLineEdit::editingFinished, this, &HistoryPage::fitSearch);
    connect(m_export, &QPushButton::clicked, this, &HistoryPage::exportRequested);
    connect(m_more, &QToolButton::clicked, this, &HistoryPage::openMoreMenu);
    connect(m_clear, &QPushButton::clicked, this, &HistoryPage::clearStationsRequested);

    auto* bar = new QHBoxLayout;
    bar->setContentsMargins(Shelf::bleed(), 0, Shelf::bleed(), 0);
    bar->addWidget(m_views);
    bar->addWidget(m_stationButton);
    bar->addStretch(1);
    // The songs of one station (Now playing's Show all): its name, and an x to show every station's.
    m_stationButton->setObjectName(u"historyStation"_s);
    m_stationButton->setProperty("trail", u"x"_s);
    m_stationButton->setToolTip(plainTip(tr("Show the songs of every station")));
    m_stationButton->hide();
    connect(m_stationButton, &QPushButton::clicked, this, [this] { showStation({}); });
    auto* nothing = new QVBoxLayout(m_nothingHolder);
    nothing->setContentsMargins(0, 0, 0, 0);
    m_nothingHolder->hide();
    m_views->setAccessibleName(tr("Show"));
    connect(m_views, &SegmentBox::currentChanged, this,
            [this](int index) { setView(index == 0 ? View::Stations : View::Songs); });

    auto* holder = new QVBoxLayout(m_list);
    holder->setContentsMargins(Shelf::bleed(), 0, Shelf::bleed(), 0);
    holder->addWidget(m_rows);
    m_rows->setKinds([this](int index) { return m_shown.entries.value(index).kind; });

    for (EmptyState* empty : {m_emptyStations, m_empty}) {
        QPushButton* browse = button(tr("Browse stations"), tk::ui::Kind::Primary, Size::Default, u"compass"_s);
        connect(browse, &QPushButton::clicked, this, &HistoryPage::browseRequested);
        empty->addAction(browse);
    }

    body()->addLayout(bar);
    body()->addWidget(m_list);
    body()->addWidget(m_empty, 1);
    body()->addWidget(m_emptyStations, 1);
    body()->addWidget(m_nothingHolder, 1);
    body()->addStretch(0);

    connect(&m_library, &model::Library::historyDaysAnswered, this, &HistoryPage::takeDays);
    connect(&m_library, &model::Library::historyPageAnswered, this, &HistoryPage::takePage);
    connect(&m_library, &model::Library::historyChanged, this, &HistoryPage::rebuild);
    // A heart or the station playing changes the rows in sight, not what the list holds.
    connect(&m_library, &model::Library::favouritesChanged, this, [this] {
        if (m_view == View::Stations) {
            m_rows->refill();
        }
    });
    connect(&m_player, &model::Player::stateChanged, this, [this] {
        if (m_view == View::Stations) {
            m_rows->refill();
        }
    });
    // Nothing, not "No songs yet", until the history is read; past 300 ms, a ring with words.
    m_empty->hide();
    m_emptyStations->hide();
    m_reading = busyLine(tr("Reading your history..."), true, widget());
    m_reading->hide();
    body()->addWidget(m_reading, 1);
    QTimer::singleShot(kReadingAfterMs, this, [this] { m_reading->setVisible(!m_known); });
    rebuild();
}

HistoryPage::~HistoryPage() = default;

void HistoryPage::setNarrow(bool narrow)
{
    Page::setNarrow(narrow);
    m_export->setText(narrow ? QString() : tr("Export..."));
    // Its name stays for a screen reader when only its icon shows.
    m_export->setAccessibleName(tr("Export..."));
    fitSearch();
}

void HistoryPage::fitSearch()
{
    // A narrow window keeps only the search's button until it is used.
    const bool field = !isNarrow() || !m_search->text().isEmpty() || m_search->hasFocus();
    m_search->setVisible(!m_none && field);
    m_searchButton->setVisible(!m_none && !field);
}

void HistoryPage::setView(View view)
{
    if (view == m_view) {
        return;
    }
    m_view = view;
    m_views->setCurrent(view == View::Stations ? 0 : 1);
    m_search->clear();
    if (view == View::Stations) {
        // The stations played are every station's: the narrowing ends here.
        m_station = {};
        m_stationButton->hide();
    }
    m_search->setPlaceholderText(view == View::Stations ? tr("Search stations")
                                 : m_station.isValid()  ? tr("Search these songs")
                                                        : tr("Search songs"));
    m_searchButton->setToolTip(tk::ui::plainTip(m_search->placeholderText()));
    rebuild();
    Q_EMIT viewChanged(view);
}

void HistoryPage::showStation(const model::Station& station)
{
    const bool same = station.id == m_station.id;
    m_station = station.isValid() ? station : model::Station{};
    if (m_station.isValid()) {
        const QFontMetrics metrics(m_stationButton->font());
        m_stationButton->setText(metrics.elidedText(m_station.name, Qt::ElideRight, scaled(kStationNameWide)));
        m_stationButton->setAccessibleName(tr("Songs from %1: show every station's").arg(m_station.name));
    }
    m_stationButton->setVisible(m_station.isValid());
    if (m_view != View::Songs) {
        // Songs, read once, narrowed.
        setView(View::Songs);
        return;
    }
    // Opened again for the station: from the start. Every station's again: the words stay, so the
    // search looks among them all.
    if (m_station.isValid()) {
        m_search->clear();
    }
    m_search->setPlaceholderText(m_station.isValid() ? tr("Search these songs") : tr("Search songs"));
    m_searchButton->setToolTip(tk::ui::plainTip(m_search->placeholderText()));
    if (!same || m_station.isValid()) {
        rebuild();
    }
}

QString HistoryPage::dayText(const QDate& day, const QDate& today)
{
    if (day == today) {
        return tr("Today");
    }
    if (day == today.addDays(-1)) {
        return tr("Yesterday");
    }
    return QLocale().toString(day, u"dddd d MMMM"_s);
}

QString HistoryPage::playedText(const model::StationPlay& play, bool playing)
{
    const QString at = player::timeText(play.startedAt.time());
    if (playing) {
        return tr("since %1").arg(at);
    }
    if (play.seconds <= 0) {
        return at;
    }
    return tr("%1 · %2").arg(at, lengthText(play.seconds));
}

void HistoryPage::rebuild()
{
    const QString search = m_search->text().trimmed();
    const bool songs = m_view == View::Songs;
    m_export->setVisible(songs && !m_none);
    m_more->setVisible(songs && !m_none);
    m_clear->setVisible(!songs && !m_none);
    // The list shown stays until the new one can be shown: its days, and the plays in sight.
    m_next.reset();
    m_nextWaiting.clear();
    m_daysTicket = m_library.requestHistoryDays(songs, search, songs ? m_station.id : QString());
}

void HistoryPage::takeDays(quint64 ticket, const QList<model::HistoryDay>& days)
{
    if (ticket != m_daysTicket) {
        return;
    }
    Shown next;
    next.songs = m_view == View::Songs;
    next.search = m_search->text().trimmed();
    next.station = next.songs ? m_station.id : QString();
    const QDate today = QDate::currentDate();
    for (const model::HistoryDay& day : days) {
        next.entries.append({next.entries.isEmpty() ? kFirstDay : kDay, -1, dayText(day.day, today)});
        for (int i = 0; i < day.count; ++i) {
            next.entries.append({next.songs ? kSong : kStation, next.count++, {}});
        }
    }
    m_next = std::move(next);
    // The pages the rows in sight will show, read before the list changes, so it does not blink.
    const QList<int> inSight = m_rows->rowsInSight().keys();
    int first = 0;
    int last = std::min(m_next->count, kPage) - 1;
    if (m_known && m_shown.songs == m_next->songs && m_shown.search == m_next->search &&
        m_shown.station == m_next->station && !inSight.isEmpty()) {
        first = std::max(0, m_shown.entries.value(inSight.constFirst()).item);
        last = std::max(first, m_shown.entries.value(inSight.constLast()).item);
    }
    for (int page = first / kPage; m_next->count > 0 && page <= std::min(last, m_next->count - 1) / kPage; ++page) {
        m_nextWaiting.insert(page);
        askPage(*m_next, page);
    }
    if (m_nextWaiting.isEmpty()) {
        swapIn();
    }
}

void HistoryPage::askPage(Shown& shown, int page)
{
    if (shown.pagesAsked.contains(page)) {
        return;
    }
    shown.pagesAsked.insert(page);
    const quint64 ticket = m_library.requestHistoryPage(shown.songs, shown.search, page * kPage, kPage, shown.station);
    m_pageTickets.insert(ticket, {page, &shown != &m_shown});
}

void HistoryPage::takePage(quint64 ticket, const QList<model::SongPlay>& songs,
                           const QList<model::StationPlay>& stations)
{
    const auto asked = m_pageTickets.constFind(ticket);
    if (asked == m_pageTickets.cend()) {
        return;
    }
    const auto [page, forNext] = *asked;
    m_pageTickets.erase(asked);
    Shown* into = forNext ? (m_next ? &*m_next : nullptr) : &m_shown;
    if (into == nullptr || !into->pagesAsked.contains(page)) {
        return;
    }
    const int from = page * kPage;
    for (int i = 0; i < songs.size(); ++i) {
        into->songPlays.insert(from + i, songs.at(i));
    }
    for (int i = 0; i < stations.size(); ++i) {
        into->stationPlays.insert(from + i, stations.at(i));
    }
    if (forNext) {
        m_nextWaiting.remove(page);
        if (m_nextWaiting.isEmpty()) {
            swapIn();
        }
        return;
    }
    for (auto it = m_rows->rowsInSight().cbegin(); it != m_rows->rowsInSight().cend(); ++it) {
        if (const int item = m_shown.entries.value(it.key()).item; item >= from && item < from + kPage) {
            fillRow(it.value(), it.key());
        }
    }
}

void HistoryPage::swapIn()
{
    if (!m_next) {
        return;
    }
    m_shown = std::move(*m_next);
    m_next.reset();
    // Tickets for the reading that was shown are dropped; those of this one are now its own.
    for (auto it = m_pageTickets.begin(); it != m_pageTickets.end();) {
        if (!it->second) {
            it = m_pageTickets.erase(it);
        } else {
            it->second = false;
            ++it;
        }
    }
    m_known = true;
    m_reading->hide();
    m_rows->setCount(static_cast<int>(m_shown.entries.size()));
    showCount();
    const bool none = m_shown.entries.isEmpty() && m_shown.search.isEmpty() && m_shown.station.isEmpty();
    const bool nothing = m_shown.entries.isEmpty() && !none;
    m_empty->setVisible(none && m_shown.songs);
    m_emptyStations->setVisible(none && !m_shown.songs);
    m_list->setVisible(!none && !nothing);
    if (nothing) {
        showNothingFound();
    } else {
        m_nothingHolder->hide();
    }
    // With nothing kept there is nothing to search, save or clear.
    m_none = none;
    const bool songs = m_shown.songs;
    m_export->setVisible(songs && !none);
    m_more->setVisible(songs && !none);
    m_clear->setVisible(!songs && !none);
    fitSearch();
}

QString HistoryPage::exportTitle() const
{
    if (!exportStation().isEmpty()) {
        return tr("Save the %Ln song(s) from %1", nullptr, m_shown.count).arg(m_station.name);
    }
    return exportSearch().isEmpty() ? tr("Export the song history")
                                    : tr("Save the %Ln song(s) shown", nullptr, m_shown.count);
}

void HistoryPage::showNothingFound()
{
    if (m_nothing != nullptr) {
        m_nothing->hide();
        m_nothing->deleteLater();
    }
    const QString words = QLocale().quoteString(m_shown.search);
    const bool narrowed = m_shown.songs && !m_shown.station.isEmpty();
    QString title;
    QString why;
    if (!m_shown.songs) {
        title = tr("No station matches %1").arg(words);
        why = tr("Try other words: a part of the station's name, its country or its style.");
    } else if (!narrowed) {
        title = tr("No song matches %1").arg(words);
        why = tr("Try other words: a part of the artist, the title or the station's name.");
    } else if (m_shown.search.isEmpty()) {
        title = tr("No songs from %1").arg(m_station.name);
        why = tr("Its songs are no longer in the history. Show every station's songs to see the others.");
    } else {
        title = tr("No song matches %1").arg(words);
        why = tr("Not among the songs from %1. Show every station's songs to look among them all.").arg(m_station.name);
    }
    m_nothing = new EmptyState(narrowed || m_shown.songs ? u"list-music"_s : u"radio"_s, title, why, EmptyKind::Neutral,
                               m_nothingHolder);
    m_nothing->setObjectName(u"historyNothing"_s);
    if (narrowed) {
        QPushButton* every = button(tr("Show every station"), tk::ui::Kind::Default, Size::Default, {}, m_nothing);
        every->setObjectName(u"showEveryStation"_s);
        connect(every, &QPushButton::clicked, this, [this] { showStation({}); });
        m_nothing->addAction(every);
    }
    m_nothingHolder->layout()->addWidget(m_nothing);
    m_nothingHolder->show();
}

void HistoryPage::showCount()
{
    if (m_shown.songs && !m_shown.station.isEmpty()) {
        setSubtitle(tr("%Ln song(s) from %1 in the last %2 days", nullptr, m_shown.count)
                        .arg(m_station.name)
                        .arg(model::kHistoryDays));
    } else if (m_shown.songs) {
        const int count = m_shown.count;
        setSubtitle(count == 0 && m_shown.search.isEmpty() ? QString()
                    : tr("%Ln song(s) in the last %1 days", nullptr, count).arg(model::kHistoryDays));
    } else {
        const int count = m_library.stationHistoryCount();
        setSubtitle(count == 0 ? QString()
                    : tr("%Ln station(s) in the last %1 days", nullptr, count).arg(model::kHistoryDays));
    }
}

bool HistoryPage::hasItem(int item) const
{
    return m_shown.songs ? m_shown.songPlays.contains(item) : m_shown.stationPlays.contains(item);
}

QWidget* HistoryPage::makeRow(int kind, QWidget* parent)
{
    if (kind == kFirstDay || kind == kDay) {
        // Days are a section's gap apart, and their songs an item's gap under them; the list puts
        // a tight gap between all rows.
        auto* heading = new QWidget(parent);
        auto* column = new QVBoxLayout(heading);
        column->setContentsMargins(0, kind == kDay ? gap::sections() - gap::tight() : 0, 0,
                                   gap::items() - gap::tight());
        column->addWidget(sectionLabel({}, heading));
        return heading;
    }
    if (kind == kSong) {
        SongRow::Options shape;
        shape.station = u" "_s;
        shape.time = u" "_s;
        auto* row = new SongRow({}, shape, parent);
        const auto play = [this, row] { return m_shown.songPlays.value(m_itemOf.value(row, -1)); };
        connect(row, &SongRow::copyRequested, this, [this, play] { Q_EMIT copyRequested(play().song); });
        connect(row, &SongRow::searchRequested, this, [this, play] { Q_EMIT searchWebRequested(play().song); });
        connect(row, &SongRow::playRequested, this, [this, play] { Q_EMIT playRequested(play().station); });
        connect(row, &SongRow::clicked, this, [this, play] {
            if (const model::SongPlay kept = play(); kept.station.isValid()) {
                Q_EMIT playRequested(kept.station);
            }
        });
        return row;
    }
    auto* row = new StationRow({}, parent);
    connect(row, &StationRow::clicked, this, [this, row] { Q_EMIT playRequested(row->station()); });
    connect(row, &StationRow::menuRequested, this, [this, row](QWidget* anchor, const QPoint& at) {
        Q_EMIT stationMenuRequested(row->station(), anchor, at);
    });
    connect(row, &StationRow::favouriteToggled, this,
            [this, row](bool favourite) { Q_EMIT favouriteChangeRequested(row->station(), favourite); });
    return row;
}

void HistoryPage::fillRow(QWidget* row, int index)
{
    const Entry entry = m_shown.entries.value(index);
    if (entry.kind == kSong || entry.kind == kStation) {
        m_itemOf.insert(row, entry.item);
        if (!hasItem(entry.item)) {
            // Blank until its page is read.
            askPage(m_shown, entry.item / kPage);
        }
    }
    switch (entry.kind) {
    case kFirstDay:
    case kDay:
        if (auto* label = row->findChild<QLabel*>()) {
            label->setText(entry.day);
        }
        return;
    case kSong: {
        model::SongPlay play = m_shown.songPlays.value(entry.item);
        // The cover kept from when it played, looked for only for the rows in sight.
        if (play.song.coverFile.isEmpty()) {
            play.song.coverFile = m_library.coverFile(play.song);
        }
        SongRow::Options options;
        options.station = play.station.name;
        options.hue = hueOf(play.station);
        options.from = play.station;
        options.time = play.playedAt.isValid() ? player::timeText(play.playedAt.time()) : QString();
        options.playAction = play.station.isValid();
        // Every row is the same station's: its column goes.
        options.stationColumn = m_shown.station.isEmpty();
        static_cast<SongRow*>(row)->setSong(play.song, options);
        return;
    }
    default:
        break;
    }
    const model::StationPlay play = m_shown.stationPlays.value(entry.item);
    const model::PlayingState now = m_player.state();
    const bool playing = play.seconds == 0 && play.station.isValid() && now.isActive() &&
                         now.station.id == play.station.id;
    auto* stationRow = static_cast<StationRow*>(row);
    stationRow->setStation(play.station);
    stationRow->setFavourite(play.station.isValid() && m_library.isFavourite(play.station.id));
    stationRow->setPlaying(playing);
    stationRow->setMeta(play.station.isValid() ? playedText(play, playing) : QString());
}

QList<SongRow*> HistoryPage::songRows() const
{
    QList<SongRow*> rows;
    for (QWidget* row : m_rows->rowsInSight()) {
        if (auto* song = qobject_cast<SongRow*>(row)) {
            rows << song;
        }
    }
    return rows;
}

QList<StationRow*> HistoryPage::stationRows() const
{
    QList<StationRow*> rows;
    for (QWidget* row : m_rows->rowsInSight()) {
        if (auto* station = qobject_cast<StationRow*>(row)) {
            rows << station;
        }
    }
    return rows;
}

bool HistoryPage::isEmpty() const
{
    return m_empty->isVisibleTo(this) || m_emptyStations->isVisibleTo(this);
}

void HistoryPage::openMoreMenu()
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    connect(addDangerItem(menu, u"trash"_s, tr("Clear song history...")), &QAction::triggered, this,
            &HistoryPage::clearSongsRequested);
    // The button stays pressed while its menu is open, as every menu button does.
    m_more->setDown(true);
    connect(menu, &QMenu::aboutToHide, m_more, [this] { m_more->setDown(false); });
    popUnder(menu, m_more);
}

} // namespace radiobox::ui
