#include "ui/pages/home_page.h"

#include "tk/ui/progress.h"
#include "tk/ui/style.h"
#include "ui/model/sources.h"
#include "ui/parts/shelf.h"
#include "ui/parts/station_card.h"

#include <QApplication>
#include <QPushButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace radiobox::ui {

namespace {

/// Enough for a full row at any width, so the row never has gaps.
constexpr int kShelfStations = 12;

} // namespace

HomePage::HomePage(model::Catalogue& catalogue, model::Library& library, QWidget* parent)
    : Page(tr("Home"), parent)
    , m_catalogue(catalogue)
    , m_library(library)
{
    setObjectName(u"homePage"_s);
    // The first start's two seconds: the shelves show what is in, and this says more is coming.
    m_settingUp = tk::ui::busyLine(tr("Setting up the station list. More stations appear in a moment."), false, this);
    m_settingUp->setObjectName(u"settingUp"_s);
    setHeadLine(m_settingUp);
    connect(&m_catalogue, &model::Catalogue::changed, this, &HomePage::rebuild);
    connect(&m_library, &model::Library::favouritesChanged, this, &HomePage::rebuild);
    connect(&m_library, &model::Library::historyChanged, this, &HomePage::rebuild);
    rebuild();
}

HomePage::~HomePage() = default;

int HomePage::columns() const
{
    return cardColumns();
}

void HomePage::setNarrow(bool narrow)
{
    Page::setNarrow(narrow);
    for (Shelf* shelf : std::as_const(m_shelves)) {
        shelf->setColumns(columns());
    }
}

void HomePage::fitColumns()
{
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

Shelf* HomePage::shelfFor(const QString& key, const QString& title, const QString& link)
{
    Shelf* shelf = m_byKey.value(key);
    if (shelf == nullptr) {
        const bool styles = key == u"styles"_s;
        shelf = new Shelf(title, link, styles ? Shelf::Kind::Styles : Shelf::Kind::Stations, widget());
        shelf->setColumns(columns());
        if (styles) {
            connect(shelf, &Shelf::styleClicked, this, &HomePage::styleRequested);
            connect(shelf, &Shelf::linkClicked, this, &HomePage::browseRequested);
        } else {
            shelf->setPlaying(m_playing);
            connect(shelf, &Shelf::stationClicked, this, &HomePage::playRequested);
            connect(shelf, &Shelf::stationMenuRequested, this, &HomePage::stationMenuRequested);
            if (key == u"favourites"_s) {
                connect(shelf, &Shelf::linkClicked, this, &HomePage::favouritesRequested);
            } else if (key == u"recent"_s) {
                connect(shelf, &Shelf::linkClicked, this, &HomePage::historyRequested);
            } else if (key == u"popular"_s) {
                connect(shelf, &Shelf::linkClicked, this, [this] {
                    model::SearchQuery query;
                    query.country = m_catalogue.homeCountryCode();
                    query.sort = model::Sort::Popular;
                    Q_EMIT listRequested(query);
                });
            } else if (key == u"trending"_s) {
                connect(shelf, &Shelf::linkClicked, this, [this] {
                    model::SearchQuery query;
                    query.sort = model::Sort::Trending;
                    Q_EMIT listRequested(query);
                });
            } else {
                connect(shelf, &Shelf::linkClicked, this, &HomePage::browseRequested);
            }
        }
        m_byKey.insert(key, shelf);
    }
    shelf->setTitle(title);
    // In the order they are asked for this time.
    body()->removeWidget(shelf);
    body()->insertWidget(static_cast<int>(m_shelves.size()), shelf);
    shelf->show();
    m_shelves << shelf;
    return shelf;
}

void HomePage::rebuild()
{
    if (body()->count() == 0) {
        body()->addStretch(1);
    }
    // The shelves stay and their cards are filled again; only a shelf no longer wanted goes.
    m_settingUp->setVisible(m_catalogue.isSettingUp());
    const QList<Shelf*> before = m_shelves;
    m_shelves.clear();
    const model::Stations favourites = m_library.favourites();
    const model::Stations recent = m_library.recentlyPlayed(kShelfStations);
    m_firstStart = favourites.isEmpty() && recent.isEmpty();
    const QString country = m_catalogue.homeCountry();
    if (!favourites.isEmpty()) {
        shelfFor(u"favourites"_s, tr("Favourites"), tr("Show all"))->setStations(favourites.mid(0, kShelfStations));
    }
    if (!recent.isEmpty()) {
        shelfFor(u"recent"_s, tr("Recently played"), tr("Show all"))->setStations(recent);
    }
    // A shelf with nothing on it is not shown: a heading over an empty row (the moment before
    // the station list is read at the first start) looks broken.
    if (const model::Stations popular = country.isEmpty() ? model::Stations() : m_catalogue.popularIn(country, kShelfStations);
        !popular.isEmpty()) {
        shelfFor(u"popular"_s, tr("Popular in %1").arg(country), tr("Show all"))->setStations(popular);
    }
    if (const model::Stations trending = m_catalogue.trending(kShelfStations); !trending.isEmpty()) {
        shelfFor(u"trending"_s, tr("Trending worldwide"), tr("Show all"))->setStations(trending);
    }
    if (const QList<model::Style> styles = m_firstStart ? m_catalogue.topStyles(kShelfStations) : QList<model::Style>();
        !styles.isEmpty()) {
        shelfFor(u"styles"_s, tr("By style"), tr("All styles"))->setStyles(styles);
    }
    for (Shelf* gone : before) {
        if (m_shelves.contains(gone)) {
            continue;
        }
        // A card that goes away must not hand the focus on as Tab would, ringing a part
        // elsewhere: the first card takes it, the ring only if the old one showed it.
        QWidget* focus = QApplication::focusWidget();
        if (focus != nullptr && gone->isAncestorOf(focus)) {
            const bool ringed = tk::ui::showsFocusRing(focus);
            focus->clearFocus();
            if (!m_shelves.isEmpty() && !m_shelves.constFirst()->cards().isEmpty()) {
                m_shelves.constFirst()->cards().constFirst()->setFocus(ringed ? Qt::TabFocusReason
                                                                               : Qt::OtherFocusReason);
            }
        }
        m_byKey.remove(m_byKey.key(gone));
        gone->hide();
        gone->deleteLater();
    }
}

} // namespace radiobox::ui
