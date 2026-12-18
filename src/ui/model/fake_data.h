#pragma once

#include "ui/model/sources.h"

#include <QStringList>

namespace radiobird::ui::model {

/// Invented stations, the same ones the approved mocks draw, so a grab of the window can be laid
/// beside its mock. Stands in for the services until they are wired in.
class FakeCatalogue : public Catalogue
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FakeCatalogue)

public:
    using Catalogue::Catalogue;
    ~FakeCatalogue() override;

    [[nodiscard]] int stationCount() const override;
    [[nodiscard]] QString homeCountry() const override;
    [[nodiscard]] Stations popularIn(const QString& country, int count) const override;
    [[nodiscard]] Stations trending(int count) const override;
    [[nodiscard]] QList<Style> topStyles(int count) const override;

    /// The first start orders India's popular stations differently in the mocks.
    void setFirstStart(bool firstStart);

private:
    bool m_firstStart = false;
};

class FakeLibrary : public Library
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FakeLibrary)

public:
    explicit FakeLibrary(QObject* parent = nullptr);
    ~FakeLibrary() override;

    [[nodiscard]] Stations favourites() const override;
    [[nodiscard]] bool isFavourite(const QString& stationId) const override;
    void setFavourite(const Station& station, bool favourite) override;
    [[nodiscard]] Stations recentlyPlayed(int count) const override;

    /// No favourites and no history, as at the first start.
    void clear();

private:
    QStringList m_favourites;
    QStringList m_recent;
};

class FakePlayer : public Player
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FakePlayer)

public:
    explicit FakePlayer(const FakeLibrary& library, QObject* parent = nullptr);
    ~FakePlayer() override;

    [[nodiscard]] PlayingState state() const override { return m_state; }
    void play(const Station& station) override;
    void stop() override;
    void playOrStop() override;
    void retry() override;
    void playPreviousFavourite() override;
    void playNextFavourite() override;
    void setVolume(int volume) override;
    void setMuted(bool muted) override;
    void setRecording(bool recording) override;

    /// Puts the whole state at once, for the named states below.
    void setState(const PlayingState& state);

private:
    void step(int by);

    const FakeLibrary& m_library;
    PlayingState m_state;
};

/// The three stand-ins together, with the named states the debug hooks and the tests set.
class FakeData
{
public:
    FakeData();

    [[nodiscard]] FakeCatalogue* catalogue() { return &m_catalogue; }
    [[nodiscard]] FakeLibrary* library() { return &m_library; }
    [[nodiscard]] FakePlayer* player() { return &m_player; }

    /// The station the mocks call by `key` ("jazz", "gold", ...); invalid for an unknown key.
    [[nodiscard]] static Station station(const QString& key);
    /// The states of the playing bar, by the names `bar:<name>` takes: nothing, stopped,
    /// connecting, playing, nosong, reconnecting, error, recording, sleep, equalizer, rec-other,
    /// muted.
    [[nodiscard]] static QStringList barStates();
    /// Sets `bar:<name>` or `home:first-start`; false for a name it does not know.
    bool apply(const QString& name);

private:
    FakeCatalogue m_catalogue;
    FakeLibrary m_library;
    FakePlayer m_player;
};

} // namespace radiobird::ui::model
