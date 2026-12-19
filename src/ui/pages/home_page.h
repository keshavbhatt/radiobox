#pragma once

#include <QHash>

#include "ui/model/search.h"
#include "ui/model/station.h"
#include "ui/pages/page.h"

namespace radiobox::ui {

namespace model {
class Catalogue;
class Library;
} // namespace model

class Shelf;

/// Home: Favourites, Recently played, what is popular in the user's country and what is
/// trending. On the first start, with no favourites and no history, it opens on popular stations
/// and styles.
class HomePage : public Page
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(HomePage)

public:
    HomePage(model::Catalogue& catalogue, model::Library& library, QWidget* parent = nullptr);
    ~HomePage() override;

    void setNarrow(bool narrow) override;
    /// Marks the card of the station that plays; empty for none.
    void setPlaying(const QString& stationId);
    [[nodiscard]] QList<Shelf*> shelves() const;
    [[nodiscard]] bool isFirstStart() const { return m_firstStart; }
    /// "Setting up the station list...", shown while the list that comes with the app is put in.
    [[nodiscard]] QWidget* settingUpLine() const { return m_settingUp; }

Q_SIGNALS:
    void playRequested(const radiobox::ui::model::Station& station);
    void stationMenuRequested(const radiobox::ui::model::Station& station, QWidget* anchor, const QPoint& globalPos);
    void historyRequested();
    void favouritesRequested();
    void browseRequested();
    /// Show all beside Popular in or Trending worldwide: the whole list behind the shelf.
    void listRequested(const radiobox::ui::model::SearchQuery& query);
    void styleRequested(const QString& style);

protected:
    void fitColumns() override;

private:
    void rebuild();
    /// The shelf for `key`, made the first time, at its place among the shelves shown.
    [[nodiscard]] Shelf* shelfFor(const QString& key, const QString& title, const QString& link);
    [[nodiscard]] int columns() const;

    model::Catalogue& m_catalogue;
    model::Library& m_library;
    QList<Shelf*> m_shelves;
    QHash<QString, Shelf*> m_byKey;
    QString m_playing;
    bool m_firstStart = false;
    QWidget* m_settingUp = nullptr;
};

} // namespace radiobox::ui
