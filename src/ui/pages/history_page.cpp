#include "ui/pages/history_page.h"

#include "tk/ui/buttons.h"
#include "tk/ui/choices.h"
#include "tk/ui/fields.h"
#include "tk/ui/lists.h"
#include "tk/ui/overlays.h"
#include "tk/ui/style.h"
#include "tk/ui/surfaces.h"
#include "tk/ui/text.h"
#include "ui/parts/rows.h"
#include "ui/parts/shelf.h"
#include "ui/parts/station_art.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobird::ui {

namespace {

/// The search field in the head, at the base text size, as the mock draws it.
constexpr int kSearchWide = 220;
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
    , m_search(searchField(tr("Search songs"), {}, this))
    , m_searchButton(iconButton(u"search"_s, tr("Search songs"), QKeySequence(Qt::CTRL | Qt::Key_F),
                                tk::ui::Kind::Flat, Size::Default, this))
    , m_export(button(tr("Export..."), tk::ui::Kind::Default, Size::Default, u"upload"_s, this))
    , m_more(iconButton(u"ellipsis"_s, tr("More"), {}, tk::ui::Kind::Default, Size::Default, this))
    , m_clear(button(tr("Clear history..."), tk::ui::Kind::Default, Size::Default, u"trash"_s, this))
    , m_views(new SegmentBox({tr("Songs"), tr("Stations")}, 0, nullptr, widget()))
    , m_list(new QWidget(widget()))
    , m_empty(new EmptyState(u"list-music"_s, tr("No songs yet"),
                             tr("Radiobird notes each song a station plays, so you can find it again. The list "
                                "stays on this computer."),
                             EmptyKind::Neutral, widget()))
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
    bar->addStretch(1);
    m_views->setAccessibleName(tr("Show"));
    connect(m_views, &SegmentBox::currentChanged, this,
            [this](int index) { setView(index == 0 ? View::Songs : View::Stations); });

    auto* holder = new QVBoxLayout(m_list);
    holder->setContentsMargins(0, 0, 0, 0);

    QPushButton* browse = button(tr("Browse stations"), tk::ui::Kind::Primary, Size::Default, u"compass"_s);
    connect(browse, &QPushButton::clicked, this, &HistoryPage::browseRequested);
    m_empty->addAction(browse);

    body()->addLayout(bar);
    body()->addWidget(m_list);
    body()->addWidget(m_empty, 1);
    body()->addStretch(0);

    connect(&m_library, &model::Library::historyChanged, this, &HistoryPage::rebuild);
    connect(&m_library, &model::Library::favouritesChanged, this, &HistoryPage::rebuild);
    connect(&m_player, &model::Player::stateChanged, this, [this] {
        if (m_view == View::Stations) {
            rebuild();
        }
    });
    rebuild();
}

HistoryPage::~HistoryPage() = default;

void HistoryPage::setNarrow(bool narrow)
{
    Page::setNarrow(narrow);
    m_export->setText(narrow ? QString() : tr("Export..."));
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
    m_views->setCurrent(view == View::Songs ? 0 : 1);
    m_search->clear();
    m_search->setPlaceholderText(view == View::Songs ? tr("Search songs") : tr("Search stations"));
    m_searchButton->setToolTip(m_search->placeholderText());
    rebuild();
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
    const QString at = QLocale().toString(play.startedAt.time(), u"HH:mm"_s);
    if (playing) {
        return tr("since %1").arg(at);
    }
    if (play.seconds <= 0) {
        return at;
    }
    return tr("%1 · %2").arg(at, lengthText(play.seconds));
}

QVBoxLayout* HistoryPage::daySection(const QString& day)
{
    auto* section = new QVBoxLayout;
    section->setContentsMargins(0, 0, 0, 0);
    section->setSpacing(gap::items());
    auto* heading = new QHBoxLayout;
    heading->setContentsMargins(Shelf::bleed(), 0, Shelf::bleed(), 0);
    heading->addWidget(sectionLabel(day, m_days));
    section->addLayout(heading);
    auto* rows = new QVBoxLayout;
    rows->setContentsMargins(Shelf::bleed(), 0, Shelf::bleed(), 0);
    rows->setSpacing(gap::tight());
    section->addLayout(rows);
    m_listColumn->addLayout(section);
    return rows;
}

void HistoryPage::rebuild()
{
    // A row may be the one whose click led here: the old rows go once it has returned.
    if (m_days != nullptr) {
        m_days->hide();
        m_days->setParent(nullptr);
        m_days->deleteLater();
    }
    m_days = new QWidget(m_list);
    m_listColumn = new QVBoxLayout(m_days);
    m_listColumn->setContentsMargins(0, 0, 0, 0);
    m_listColumn->setSpacing(gap::sections());
    m_list->layout()->addWidget(m_days);
    const QString search = m_search->text().trimmed();
    const bool songs = m_view == View::Songs;
    m_export->setVisible(songs);
    m_more->setVisible(songs);
    m_clear->setVisible(!songs);
    if (songs) {
        fillSongs(search);
        const int count = m_library.songHistoryCount(search);
        setSubtitle(count == 0 && search.isEmpty() ? QString()
                    : count == 1 ? tr("1 song in the last %1 days").arg(model::kHistoryDays)
                                 : tr("%1 songs in the last %2 days").arg(count).arg(model::kHistoryDays));
    } else {
        fillStations(search);
        const int count = m_library.stationHistoryCount();
        setSubtitle(count == 0 ? QString()
                    : count == 1 ? tr("1 station in the last %1 days").arg(model::kHistoryDays)
                                 : tr("%1 stations in the last %2 days").arg(count).arg(model::kHistoryDays));
    }
    const bool none = m_listColumn->count() == 0 && search.isEmpty();
    m_empty->setVisible(none);
    m_list->setVisible(!none);
    // With nothing kept there is nothing to search, save or clear.
    m_none = none;
    if (none) {
        m_export->hide();
        m_more->hide();
        m_clear->hide();
    }
    fitSearch();
}

void HistoryPage::fillSongs(const QString& search)
{
    const QDate today = QDate::currentDate();
    QDate day;
    QVBoxLayout* rows = nullptr;
    for (const model::SongPlay& play : m_library.songHistory(search)) {
        if (rows == nullptr || play.playedAt.date() != day) {
            day = play.playedAt.date();
            rows = daySection(dayText(day, today));
        }
        SongRow::Options options;
        options.station = play.station.name;
        options.hue = hueOf(play.station);
        options.time = QLocale().toString(play.playedAt.time(), u"HH:mm"_s);
        options.playAction = play.station.isValid();
        auto* row = new SongRow(play.song, options, m_days);
        const model::SongPlay kept = play;
        connect(row, &SongRow::copyRequested, this, [this, kept] { Q_EMIT copyRequested(kept.song); });
        connect(row, &SongRow::searchRequested, this, [this, kept] { Q_EMIT searchWebRequested(kept.song); });
        connect(row, &SongRow::playRequested, this, [this, kept] { Q_EMIT playRequested(kept.station); });
        connect(row, &SongRow::clicked, this, [this, kept] {
            if (kept.station.isValid()) {
                Q_EMIT playRequested(kept.station);
            }
        });
        rows->addWidget(row);
    }
}

void HistoryPage::fillStations(const QString& search)
{
    const QDate today = QDate::currentDate();
    const model::PlayingState now = m_player.state();
    QDate day;
    QVBoxLayout* rows = nullptr;
    for (const model::StationPlay& play : m_library.stationHistory(search)) {
        if (rows == nullptr || play.startedAt.date() != day) {
            day = play.startedAt.date();
            rows = daySection(dayText(day, today));
        }
        const bool playing = play.seconds == 0 && now.isActive() && now.station.id == play.station.id;
        auto* row = new StationRow(play.station, m_days);
        row->setFavourite(m_library.isFavourite(play.station.id));
        row->setPlaying(playing);
        row->setMeta(playedText(play, playing));
        connect(row, &StationRow::clicked, this, [this, row] { Q_EMIT playRequested(row->station()); });
        connect(row, &StationRow::menuRequested, this, [this, row](QWidget* anchor, const QPoint& at) {
            Q_EMIT stationMenuRequested(row->station(), anchor, at);
        });
        connect(row, &StationRow::favouriteToggled, this,
                [this, row](bool favourite) { Q_EMIT favouriteChangeRequested(row->station(), favourite); });
        rows->addWidget(row);
    }
}

QList<SongRow*> HistoryPage::songRows() const
{
    return m_list->findChildren<SongRow*>();
}

QList<StationRow*> HistoryPage::stationRows() const
{
    return m_list->findChildren<StationRow*>();
}

bool HistoryPage::isEmpty() const
{
    return m_empty->isVisibleTo(this);
}

void HistoryPage::openMoreMenu()
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    connect(addDangerItem(menu, u"trash"_s, tr("Clear song history...")), &QAction::triggered, this,
            &HistoryPage::clearSongsRequested);
    popUnder(menu, m_more);
}

} // namespace radiobird::ui
