#include "ui/pages/home_page.h"

#include "tk/ui/style.h"
#include "ui/model/sources.h"
#include "ui/parts/shelf.h"
#include "ui/parts/station_card.h"

#include <QApplication>
#include <QPushButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace radiobird::ui {

namespace {

constexpr int kColumns = 6;
constexpr int kColumnsNarrow = 5;
/// Enough for a full row at any width, so the row never has gaps.
constexpr int kShelfStations = 12;

} // namespace

HomePage::HomePage(model::Catalogue& catalogue, model::Library& library, QWidget* parent)
    : Page(tr("Home"), parent)
    , m_catalogue(catalogue)
    , m_library(library)
{
    setObjectName(u"homePage"_s);
    connect(&m_catalogue, &model::Catalogue::changed, this, &HomePage::rebuild);
    connect(&m_library, &model::Library::favouritesChanged, this, &HomePage::rebuild);
    connect(&m_library, &model::Library::historyChanged, this, &HomePage::rebuild);
    rebuild();
}

HomePage::~HomePage() = default;

int HomePage::columns() const
{
    return isNarrow() ? kColumnsNarrow : kColumns;
}

void HomePage::setNarrow(bool narrow)
{
    Page::setNarrow(narrow);
    for (Shelf* shelf : std::as_const(m_shelves)) {
        shelf->setColumns(columns());
    }
}

void HomePage::setPlaying(const QString& stationId)
{
    m_playing = stationId;
    for (Shelf* shelf : std::as_const(m_shelves)) {
        shelf->setPlaying(stationId);
    }
}

QList<Shelf*> HomePage::shelves() const
{
    return m_shelves;
}

Shelf* HomePage::addShelf(const QString& title, const QString& link)
{
    auto* shelf = new Shelf(title, link, Shelf::Kind::Stations, widget());
    shelf->setColumns(columns());
    shelf->setPlaying(m_playing);
    connect(shelf, &Shelf::stationClicked, this, &HomePage::playRequested);
    connect(shelf, &Shelf::stationMenuRequested, this, &HomePage::stationMenuRequested);
    body()->insertWidget(body()->count() - 1, shelf);
    m_shelves << shelf;
    return shelf;
}

void HomePage::rebuild()
{
    // A card that goes away must not hand the focus on as Tab would, ringing a part elsewhere: the
    // first new card takes it, the ring only if the old one showed it.
    QWidget* focus = QApplication::focusWidget();
    const bool hadFocus = focus != nullptr && widget()->isAncestorOf(focus);
    const bool ringed = hadFocus && tk::ui::showsFocusRing(focus);
    if (hadFocus) {
        focus->clearFocus();
    }
    for (Shelf* shelf : std::as_const(m_shelves)) {
        shelf->hide();
        shelf->deleteLater();
    }
    m_shelves.clear();
    if (body()->count() == 0) {
        body()->addStretch(1);
    }
    const model::Stations favourites = m_library.favourites();
    const model::Stations recent = m_library.recentlyPlayed(kShelfStations);
    m_firstStart = favourites.isEmpty() && recent.isEmpty();
    const QString country = m_catalogue.homeCountry();
    if (!favourites.isEmpty()) {
        Shelf* shelf = addShelf(tr("Favourites"), tr("Show all"));
        shelf->setStations(favourites);
        connect(shelf, &Shelf::linkClicked, this, &HomePage::favouritesRequested);
    }
    if (!recent.isEmpty()) {
        Shelf* shelf = addShelf(tr("Recently played"), tr("Show all"));
        shelf->setStations(recent);
        connect(shelf, &Shelf::linkClicked, this, &HomePage::historyRequested);
    }
    if (!country.isEmpty()) {
        Shelf* shelf = addShelf(tr("Popular in %1").arg(country), tr("Show all"));
        shelf->setStations(m_catalogue.popularIn(country, kShelfStations));
        connect(shelf, &Shelf::linkClicked, this, &HomePage::browseRequested);
    }
    Shelf* trending = addShelf(tr("Trending worldwide"), tr("Show all"));
    trending->setStations(m_catalogue.trending(kShelfStations));
    connect(trending, &Shelf::linkClicked, this, &HomePage::browseRequested);
    if (m_firstStart) {
        auto* styles = new Shelf(tr("By style"), tr("All styles"), Shelf::Kind::Styles, widget());
        styles->setColumns(columns());
        styles->setStyles(m_catalogue.topStyles(kShelfStations));
        connect(styles, &Shelf::styleClicked, this, &HomePage::styleRequested);
        connect(styles, &Shelf::linkClicked, this, &HomePage::browseRequested);
        body()->insertWidget(body()->count() - 1, styles);
        m_shelves << styles;
    }
    if (hadFocus && !m_shelves.isEmpty() && !m_shelves.constFirst()->cards().isEmpty()) {
        m_shelves.constFirst()->cards().constFirst()->setFocus(ringed ? Qt::TabFocusReason : Qt::OtherFocusReason);
    }
}

} // namespace radiobird::ui
