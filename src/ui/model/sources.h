#pragma once

#include "ui/model/playing_state.h"
#include "ui/model/search.h"
#include "ui/model/station.h"

#include <QObject>
#include <QStringList>

/// What the interface needs from the services, and nothing more. The services implement these
/// (or adapters over them do); the interface holds only these pointers. No call blocks: what is
/// not known yet comes later with a changed signal.
namespace radiobird::ui::model {

/// The station directory: what is popular, what is new, what there is to browse.
class Catalogue : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Catalogue)

public:
    using QObject::QObject;
    ~Catalogue() override = default;

    /// How many stations the list holds.
    [[nodiscard]] virtual int stationCount() const = 0;
    /// The country Home shows popular stations from: the user's choice, else the desktop's
    /// region. Never looked up from the network.
    [[nodiscard]] virtual QString homeCountry() const = 0;
    /// The most played stations of `country`, best first, at most `count`.
    [[nodiscard]] virtual Stations popularIn(const QString& country, int count) const = 0;
    /// The stations played most worldwide lately, at most `count`.
    [[nodiscard]] virtual Stations trending(int count) const = 0;
    /// The styles with the most stations, at most `count`.
    [[nodiscard]] virtual QList<Style> topStyles(int count) const = 0;
    /// The stations with the most votes, at most `count`.
    [[nodiscard]] virtual Stations topVoted(int count) const = 0;

    /// The countries, languages, styles or formats, those with the most stations first; all of
    /// them when `count` is negative.
    [[nodiscard]] virtual QList<Choice> choices(ChoiceKind kind, int count = -1) const = 0;
    /// How many countries, languages, styles or formats there are.
    [[nodiscard]] virtual int choiceCount(ChoiceKind kind) const = 0;

    /// The stations a query finds in the list on this computer, at most `count`, from `offset`.
    [[nodiscard]] virtual Stations search(const SearchQuery& query, int count, int offset = 0) const = 0;
    /// How many stations the query finds, without a limit.
    [[nodiscard]] virtual int searchCount(const SearchQuery& query) const = 0;
    /// Searches to offer when `text` finds nothing, each of which finds something.
    [[nodiscard]] virtual QStringList suggestions(const QString& text) const = 0;

    /// Sends the query to the online list too, after a short pause in typing; what it finds
    /// comes with onlineSearchFinished(). A newer call replaces an older one.
    virtual void searchOnline(const SearchQuery& query) = 0;
    virtual void cancelOnlineSearch() = 0;

    /// "Vote for this station".
    virtual void vote(const Station& station) = 0;
    /// "Never show this station".
    virtual void hide(const Station& station) = 0;

Q_SIGNALS:
    /// The list was updated: everything above may answer differently.
    void changed();
    /// The online list is being asked for `text` (after the typing pause).
    void onlineSearchStarted(const QString& text);
    /// The online list answered for `text`; `added` are the stations it had that this computer
    /// did not, now kept here too.
    void onlineSearchFinished(const QString& text, const radiobird::ui::model::Stations& added);
    /// The online list could not be reached: the results are the saved list's alone.
    void onlineSearchUnavailable(const QString& text);
};

/// The user's own stations: favourites and what was played.
class Library : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Library)

public:
    using QObject::QObject;
    ~Library() override = default;

    /// Every favourite in the user's order, pinned ones first.
    [[nodiscard]] virtual Stations favourites() const = 0;
    [[nodiscard]] virtual bool isFavourite(const QString& stationId) const = 0;
    virtual void setFavourite(const Station& station, bool favourite) = 0;
    /// The stations played, latest first, each once, at most `count`.
    [[nodiscard]] virtual Stations recentlyPlayed(int count) const = 0;

Q_SIGNALS:
    void favouritesChanged();
    void historyChanged();
};

/// The player, as far as the playing bar and the places see it.
class Player : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Player)

public:
    using QObject::QObject;
    ~Player() override = default;

    [[nodiscard]] virtual PlayingState state() const = 0;

    virtual void play(const Station& station) = 0;
    virtual void stop() = 0;
    /// Stops what plays, or plays the last station again.
    virtual void playOrStop() = 0;
    /// Tries a station that did not answer once more.
    virtual void retry() = 0;
    virtual void playPreviousFavourite() = 0;
    virtual void playNextFavourite() = 0;
    /// 0 to 100.
    virtual void setVolume(int volume) = 0;
    virtual void setMuted(bool muted) = 0;
    /// Records the station that plays, or stops recording it.
    virtual void setRecording(bool recording) = 0;

Q_SIGNALS:
    /// Any part of state() changed.
    void stateChanged();
};

} // namespace radiobird::ui::model
