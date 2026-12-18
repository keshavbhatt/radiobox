#pragma once

#include "ui/model/playing_state.h"
#include "ui/model/station.h"

#include <QObject>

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

Q_SIGNALS:
    /// The list was updated: everything above may answer differently.
    void changed();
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
