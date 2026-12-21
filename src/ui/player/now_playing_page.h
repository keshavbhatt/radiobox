#pragma once

#include "ui/model/playing_state.h"
#include "ui/pages/page.h"

class QComboBox;
class QHBoxLayout;
class QLabel;
class QMenu;
class QPushButton;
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

class BackdropVeil;
class NowArt;
class NowBackdrop;
class VisualizerFeed;
class VisualizerView;

/// Now playing, opened over any place from the playing bar: the song's picture, the station and
/// the song, what the station is and how it is heard (its streams to choose from), Record and
/// the song's actions, and the songs heard before on this station in a column of their own. The
/// cover's colours fill the window behind it all (NowBackdrop), and the visualizer rises faintly
/// behind the lower half of the page, across its whole width, taking room from nothing.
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
    /// The colours behind the page, for the window's ground to paint.
    [[nodiscard]] NowBackdrop* backdrop() const { return m_backdrop; }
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

protected:
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    /// Follows the song's part and the earlier songs as they move, for fitBackdrop() and the
    /// earlier songs' room.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void buildHead();
    void buildBody();
    void refresh();
    void refreshFacts();
    void refreshEarlier();
    void fit();
    /// The earlier songs in their column on the right, or under the song where the page is too
    /// narrow for three columns.
    void placeEarlier(bool under);
    void fitHead();
    /// The visualizer behind the lower part of the page, standing on its foot (the playing bar),
    /// as wide as the page's words, and how strongly it shows. It is not in the page's layout:
    /// it never pushes anything, and nothing pushes it out of sight.
    void fitBackdrop();
    /// How many earlier songs to list: as many as the room under their label holds in sight,
    /// and at least two (the page scrolls to them where they do not fit).
    [[nodiscard]] int earlierRoom() const;
    /// How the visualizer choices fit beside the title: all, without their "Visualizer" label,
    /// or folded into the drop-down, so the title is never cut.
    enum class ChoiceRoom { All, NoLabel, Folded };
    [[nodiscard]] ChoiceRoom choiceRoom() const;

    model::Player& m_player;
    model::Library& m_library;
    model::PlayerTools& m_tools;
    model::PlayingState m_state;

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
    NowBackdrop* m_backdrop = nullptr;
    VisualizerView* m_viz = nullptr;
    QWidget* m_vizHolder = nullptr;
    BackdropVeil* m_veil = nullptr;
    QHBoxLayout* m_columns = nullptr;
    QVBoxLayout* m_upper = nullptr;
    QWidget* m_rightColumn = nullptr;
    QVBoxLayout* m_right = nullptr;
    QVBoxLayout* m_earlierHead = nullptr;
    QString m_earlierFor;
    /// Whether the station m_namesFor named a song before (then a missing name is a wait).
    QString m_namesFor;
    bool m_names = false;
    /// The earlier songs are under the song, not in their column.
    bool m_under = false;
    /// An earlier song's row as tall as it asks to be, measured once a text size.
    mutable int m_rowHigh = 0;
    mutable qreal m_rowHighFor = 0;
    QPushButton* m_back = nullptr;
};

} // namespace radiobox::ui::player
