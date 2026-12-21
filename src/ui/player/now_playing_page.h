#pragma once

#include "ui/model/playing_state.h"
#include "ui/pages/page.h"

class QComboBox;
class QHBoxLayout;
class QLabel;
class QMenu;
class QPushButton;
class QSpacerItem;
class QToolButton;
class QVBoxLayout;

namespace tk::ui {
class SegmentBox;
class StatusLine;
} // namespace tk::ui

namespace radiobox::ui {
class Line;
class RecordingMark;
class StationArt;
namespace model {
class Library;
class Player;
class PlayerTools;
} // namespace model
} // namespace radiobox::ui

namespace radiobox::ui::player {

class NowArt;
class NowBackdrop;
class VisualizerFeed;
class VisualizerView;

/// Now playing, opened over any place from the playing bar: the song's picture, the station and
/// the song, what the station is and how it is heard (its streams to choose from), Record and
/// the song's actions, the songs heard before on this station, and the visualizer under it all.
class NowPlayingPage : public Page
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(NowPlayingPage)

public:
    NowPlayingPage(model::Player& player, model::Library& library, model::PlayerTools& tools, VisualizerFeed& feed,
                   QWidget* parent = nullptr);
    ~NowPlayingPage() override;

    void setNarrow(bool narrow) override;

    [[nodiscard]] tk::ui::SegmentBox* visualizerChoice() const { return m_choice; }
    /// The same choice as a drop-down, shown instead of the segments in the narrowest windows.
    [[nodiscard]] QComboBox* visualizerList() const { return m_choiceList; }
    [[nodiscard]] QToolButton* fullScreenButton() const { return m_fullScreen; }
    [[nodiscard]] QPushButton* streamButton() const { return m_stream; }
    [[nodiscard]] QPushButton* recordButton() const { return m_record; }
    [[nodiscard]] QToolButton* moreButton() const { return m_more; }
    [[nodiscard]] VisualizerView* visualizer() const { return m_viz; }
    /// The cover's colours behind the page, for the window's ground to paint.
    [[nodiscard]] NowBackdrop* backdrop() const { return m_backdrop; }
    /// Whether the page takes the cover's colours (Settings, Appearance).
    void setCoverColours(bool on);
    /// The streams' choice, opened under its button.
    QMenu* openStreams();
    /// How many earlier songs it lists.
    [[nodiscard]] int earlierCount() const;

Q_SIGNALS:
    void backRequested();
    void fullScreenRequested();
    /// More: the station's menu, with the actions the narrow page has no room for.
    void moreRequested(QWidget* anchor);
    void copyRequested(const radiobox::ui::model::Song& song);
    void searchWebRequested(const radiobox::ui::model::Song& song);
    void websiteRequested(const radiobox::ui::model::Station& station);
    /// Show all beside the earlier songs: every song the station played, in History.
    void allSongsRequested(const radiobox::ui::model::Station& station);

protected:
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    /// Follows the song's part as it grows or shrinks, for fitShortVisualizer().
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void buildHead();
    void buildBody();
    void refresh();
    void refreshFacts();
    void refreshEarlier();
    /// Takes away the earlier songs' rows from `index` on.
    void takeEarlierFrom(int index);
    void fit();
    /// The earlier songs in the right column, or under the visualizer in a short window.
    void placeEarlier(bool under);
    void fitHead();
    /// Where the earlier songs go and how tall the visualizer is, from the room the page has:
    /// when the song with its earlier songs beside it leaves no room for the visualizer in sight,
    /// the earlier songs go under it and it takes the room left under the song, so a window of
    /// any height, or a song that brings more (a cover and its note), never pushes it past the
    /// bottom. `rebuild` lists the earlier songs again even where they stay.
    void fitRoom(bool rebuild);
    /// How the visualizer choices fit beside the title: all, without their "Visualizer" label,
    /// or folded into the drop-down, so the title is never cut.
    enum class ChoiceRoom { All, NoLabel, Folded };
    [[nodiscard]] ChoiceRoom choiceRoom() const;

    model::Player& m_player;
    model::Library& m_library;
    model::PlayerTools& m_tools;
    model::PlayingState m_state;
    NowBackdrop* m_backdrop = nullptr;

    QLabel* m_choiceLabel = nullptr;
    tk::ui::SegmentBox* m_choice = nullptr;
    QComboBox* m_choiceList = nullptr;
    QToolButton* m_fullScreen = nullptr;

    QWidget* m_main = nullptr;
    NowArt* m_art = nullptr;
    QLabel* m_coverNote = nullptr;
    StationArt* m_stationArt = nullptr;
    Line* m_stationName = nullptr;
    RecordingMark* m_recMark = nullptr;
    Line* m_title = nullptr;
    Line* m_artist = nullptr;
    Line* m_noSong = nullptr;
    QList<QWidget*> m_facts;
    QPushButton* m_stream = nullptr;
    QPushButton* m_record = nullptr;
    QPushButton* m_copy = nullptr;
    QPushButton* m_searchWeb = nullptr;
    QPushButton* m_website = nullptr;
    QToolButton* m_more = nullptr;
    QWidget* m_earlier = nullptr;
    QVBoxLayout* m_earlierRows = nullptr;
    tk::ui::StatusLine* m_noEarlier = nullptr;
    /// "Show all 23", when History keeps more of the station's songs than are listed.
    QPushButton* m_allSongs = nullptr;
    VisualizerView* m_viz = nullptr;
    QWidget* m_vizHolder = nullptr;
    QSpacerItem* m_vizAbove = nullptr;
    QSpacerItem* m_vizBelow = nullptr;
    QHBoxLayout* m_columns = nullptr;
    QVBoxLayout* m_upper = nullptr;
    QVBoxLayout* m_right = nullptr;
    QVBoxLayout* m_earlierHead = nullptr;
    QString m_earlierFor;
    /// How many songs History keeps from the station, asked once for each song.
    int m_earlierKept = 0;
    /// Whether the station m_namesFor named a song before (then a missing name is a wait).
    QString m_namesFor;
    bool m_names = false;
    /// The earlier songs are under the visualizer.
    bool m_short = false;
    /// The window is short enough that they go there whatever the room.
    bool m_shortWindow = false;
    /// The song's part as tall as it was measured with the earlier songs beside it, for this song.
    int m_besideHigh = 0;
    QString m_besideFor;
    QPushButton* m_back = nullptr;
};

} // namespace radiobox::ui::player
