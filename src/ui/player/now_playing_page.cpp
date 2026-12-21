#include "ui/player/now_playing_page.h"

#include "tk/ui/buttons.h"
#include "tk/ui/choices.h"
#include "tk/ui/fields.h"
#include "tk/ui/overlays.h"
#include "tk/ui/style.h"
#include "tk/ui/surfaces.h"
#include "tk/ui/text.h"
#include "ui/model/player_tools.h"
#include "ui/model/sources.h"
#include "ui/parts/controls.h"
#include "ui/parts/flow_row.h"
#include "ui/parts/rows.h"
#include "ui/parts/station_art.h"
#include "ui/parts/text_lines.h"
#include "ui/player/now_backdrop.h"
#include "ui/player/player_parts.h"
#include "ui/player/player_text.h"
#include "ui/player/visualizer_view.h"

#include <QAbstractButton>
#include <QAction>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QPushButton>
#include <QResizeEvent>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;
using namespace tk::ui;
using Phase = radiobox::ui::model::PlayingState::Phase;

namespace radiobox::ui::player {

namespace {

// In px at the base text size, as the mock draws Now playing.
constexpr int kArt = 300;
constexpr int kArtLow = 220;
constexpr int kStationArt = 28;
constexpr int kBars = 72;
constexpr int kBarsNarrow = 56;
constexpr int kVizLeast = 64;
/// The least a short window's visualizer gives way to, when the song takes more of the room.
constexpr int kVizSmallest = 32;
/// The Ring is a circle: beside the earlier songs it wants this much at least, or it is a dot.
constexpr int kRingLeast = 120;
constexpr int kVizMost = 160;
/// The Ring needs height more than width: with it the song takes its compact form, and the
/// ring may be this high (owner, 2026-12-20: small and crowded in a window).
constexpr int kRingMost = 340;
/// And in a tall window it may take this share of the window's height, more than the others.
constexpr qreal kRingShare = 0.45;
/// In a tall window the visualizer may take this share of the window's height, so a large
/// screen is not left empty under it.
constexpr qreal kVizShare = 0.3;
/// The visualizer takes the page's spare height first, up to its highest; the spaces round it
/// get the rest.
constexpr int kVizStretch = 1000;
/// Below this many px of window height at the user's text size the picture is smaller and one
/// earlier song is listed; below the second the page scrolls and the earlier songs go under the
/// visualizer.
constexpr int kLowBelow = 700;
constexpr int kShortBelow = 560;
constexpr int kEarlier = 2;
constexpr int kEarlierLow = 1;
/// With the visualizer off: as many as fit, up to this many.
constexpr int kEarlierMost = 8;
constexpr int kStreamsMenu = 280;
/// The song's title stands closer to its own lines than a page title.
constexpr qreal kSongLeading = 1.15;

QPushButton* action(const QString& text, const QString& icon, QWidget* parent)
{
    return button(text, tk::ui::Kind::Default, Size::Default, icon, parent);
}

QHBoxLayout* rowIn(QWidget* holder, int spacing)
{
    auto* row = new QHBoxLayout(holder);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(spacing);
    return row;
}

QString recordClock(int seconds)
{
    return clockText(std::max(0, seconds));
}

} // namespace

NowPlayingPage::NowPlayingPage(model::Player& player, model::Library& library, model::PlayerTools& tools,
                               VisualizerFeed& feed, QWidget* parent)
    : Page(tr("Now playing"), parent)
    , m_player(player)
    , m_library(library)
    , m_tools(tools)
{
    setObjectName(u"nowPlayingPage"_s);
    m_backdrop = new NowBackdrop(this);
    buildHead();
    buildBody();
    body()->setSpacing(gap::sections());
    m_vizHolder = new QWidget(widget());
    m_vizHolder->setObjectName(u"visualizerHolder"_s);
    auto* vizRow = new QHBoxLayout(m_vizHolder);
    m_viz = new VisualizerView(feed, kBars, m_vizHolder);
    m_viz->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    vizRow->addWidget(m_viz);
    // Past its highest, the visualizer leaves the rest of the page empty: above it for the looks
    // that stand on a base (Bars and Glow stand on the playing bar), around it for the others.
    m_vizAbove = new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding);
    m_vizBelow = new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding);
    body()->addSpacerItem(m_vizAbove);
    body()->addWidget(m_vizHolder, kVizStretch);
    body()->addSpacerItem(m_vizBelow);
    m_main->installEventFilter(this);
    // A scroll bar that comes or goes changes the room for the head's choices, without a resize
    // of the page.
    viewport()->installEventFilter(this);
    // A Back flat button stands out by its own padding, so its arrow lines up with the page.
    connect(notifier(), &StyleNotifier::scaleChanged, this, &NowPlayingPage::fitHead);
    fitHead();
    connect(&m_player, &model::Player::stateChanged, this, &NowPlayingPage::refresh);
    connect(&m_tools, &model::PlayerTools::factsChanged, this, &NowPlayingPage::refreshFacts);
    connect(&m_tools, &model::PlayerTools::visualizerModeChanged, this, &NowPlayingPage::fit);
    connect(&m_library, &model::Library::historyChanged, this, [this] {
        m_earlierFor.clear();
        refreshEarlier();
    });
    refresh();
    fit();
}

NowPlayingPage::~NowPlayingPage() = default;

void NowPlayingPage::fitHead()
{
    // A layout takes no margin below 0: the page's margin gives way by the difference, and the
    // body takes it back.
    const int stand = pad::control() - pad::row();
    QMargins outer = widget()->layout()->contentsMargins();
    outer.setLeft(pad::page() - pad::row() - stand);
    widget()->layout()->setContentsMargins(outer);
    QMargins m = head()->layout()->contentsMargins();
    m.setLeft(0);
    head()->layout()->setContentsMargins(m);
    body()->setContentsMargins(stand, 0, 0, 0);
    // The body reaches a row's padding past the page's margin, for the earlier songs' rows; the
    // rest keeps the margin.
    const int row = pad::row();
    m_main->layout()->setContentsMargins(row, 0, 0, 0);
    m_columns->setSpacing(gap::sections() - row);
    m_upper->setContentsMargins(row, 0, row, 0);
    m_earlierHead->setContentsMargins(row, 0, row, 0);
    m_vizHolder->layout()->setContentsMargins(row, 0, row, 0);
}

void NowPlayingPage::buildHead()
{
    QPushButton* back = button(tr("Back"), tk::ui::Kind::Flat, Size::Default, u"arrow-left"_s, this);
    back->setObjectName(u"back"_s);
    back->setToolTip(tipWithKey(tr("Back to where you were"), QKeySequence(Qt::Key_Escape)));
    back->setShortcut(QKeySequence(Qt::Key_Escape));
    head()->setBack(back);
    m_back = back;
    connect(back, &QPushButton::clicked, this, &NowPlayingPage::backRequested);

    m_choiceLabel = label(tr("Visualizer"), Role::Small, Tone::Muted, this);
    const QStringList looks{tr("Bars"), tr("Wave"), tr("Mirror"), tr("Glow"), tr("Ring"), tr("Lights"), tr("Fade"), tr("Off")};
    m_choice = segmentBox(looks, static_cast<int>(m_tools.visualizerMode()), nullptr, this);
    m_choice->setObjectName(u"visualizerChoice"_s);
    m_choice->setAccessibleName(tr("Visualizer"));
    m_choiceList = new QComboBox(this);
    m_choiceList->setObjectName(u"visualizerList"_s);
    m_choiceList->addItems(looks);
    m_choiceList->setCurrentIndex(static_cast<int>(m_tools.visualizerMode()));
    m_choiceList->setAccessibleName(tr("Visualizer"));
    m_choiceList->setToolTip(tr("Visualizer"));
    m_choiceList->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    styleComboPopup(m_choiceList);
    m_choiceList->hide();
    m_fullScreen = iconButton(u"audio-waveform"_s, tr("Visualizer full screen"), QKeySequence(Qt::Key_F11),
                              tk::ui::Kind::Flat, Size::Default, this);
    // F11 belongs to the window, which opens the full screen from any place.
    m_fullScreen->setShortcut({});
    m_fullScreen->setObjectName(u"fullScreen"_s);
    head()->addAction(m_choiceLabel);
    head()->addAction(m_choice);
    head()->addAction(m_choiceList);
    head()->addAction(m_fullScreen);
    connect(m_choice, &SegmentBox::currentChanged, this,
            [this](int index) { m_tools.setVisualizerMode(static_cast<model::VisualizerMode>(index)); });
    connect(m_choiceList, &QComboBox::activated, this,
            [this](int index) { m_tools.setVisualizerMode(static_cast<model::VisualizerMode>(index)); });
    connect(&m_tools, &model::PlayerTools::visualizerModeChanged, this, [this] {
        const int mode = static_cast<int>(m_tools.visualizerMode());
        const QSignalBlocker quiet(m_choice);
        m_choice->setCurrent(mode);
        m_choiceList->setCurrentIndex(mode);
    });
    connect(m_fullScreen, &QToolButton::clicked, this, &NowPlayingPage::fullScreenRequested);
}

void NowPlayingPage::buildBody()
{
    m_main = new QWidget(widget());
    m_main->setObjectName(u"nowMain"_s);
    QHBoxLayout* columns = rowIn(m_main, gap::sections());
    m_columns = columns;

    auto* left = new QVBoxLayout;
    left->setSpacing(gap::related());
    m_art = new NowArt(kArt, m_main);
    m_coverNote = label({}, Role::Small, Tone::Muted, m_main);
    left->addWidget(m_art);
    left->addWidget(m_coverNote);
    left->addStretch(1);
    columns->addLayout(left);

    auto* right = new QVBoxLayout;
    m_right = right;
    right->setSpacing(gap::groups());
    m_upper = new QVBoxLayout;
    m_upper->setSpacing(gap::groups());
    right->addLayout(m_upper);
    auto* who = new QVBoxLayout;
    who->setSpacing(gap::small());
    auto* station = new QHBoxLayout;
    station->setSpacing(gap::related());
    m_stationArt = new StationArt(kStationArt, m_main);
    m_stationName = new Line({}, Role::BodyStrong, Tone::Text, leading::kBody, m_main);
    m_stationName->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    m_recMark = new RecordingMark(m_main);
    station->addWidget(m_stationArt);
    station->addWidget(m_stationName);
    station->addWidget(m_recMark);
    station->addStretch(1);
    who->addLayout(station);
    m_title = new Line({}, Role::Title, Tone::Text, kSongLeading, m_main);
    m_title->setObjectName(u"songTitle"_s);
    m_artist = new Line({}, Role::Heading, Tone::Muted, leading::kHeading, m_main);
    m_artist->setObjectName(u"songArtist"_s);
    m_noSong = new Line({}, Role::Heading, Tone::Text, leading::kHeading, m_main);
    m_noSong->setObjectName(u"noSong"_s);
    who->addWidget(m_title);
    who->addWidget(m_artist);
    who->addWidget(m_noSong);
    m_upper->addLayout(who);

    // The facts go on to a second line where there is no room for them, as drawn for large text.
    auto* facts = new FlowRow(m_main);
    facts->setObjectName(u"facts"_s);
    facts->setGap(gap::groups());
    m_facts << factLine(u"map-pin"_s, {}, facts) << factLine(u"languages"_s, {}, facts)
            << factLine(u"tag"_s, {}, facts);
    for (QWidget* fact : std::as_const(m_facts)) {
        facts->addPart(fact);
    }
    m_stream = button({}, tk::ui::Kind::Flat, Size::Small, u"audio-lines"_s, facts);
    m_stream->setObjectName(u"streams"_s);
    setOpensMenu(m_stream);
    facts->addPart(m_stream);
    connect(m_stream, &QPushButton::clicked, this, &NowPlayingPage::openStreams);
    m_upper->addWidget(facts);

    auto* actions = new QWidget(m_main);
    QHBoxLayout* actionRow = rowIn(actions, gap::related());
    m_record = action(tr("Record"), u"circle-dot"_s, actions);
    m_record->setObjectName(u"record"_s);
    m_copy = action(tr("Copy song"), u"copy"_s, actions);
    m_searchWeb = action(tr("Search the web"), u"search"_s, actions);
    m_website = action(tr("Website"), u"external-link"_s, actions);
    m_website->setObjectName(u"website"_s);
    m_more = iconButton(u"ellipsis"_s, tr("More"), {}, tk::ui::Kind::Default, Size::Default, actions);
    m_more->setObjectName(u"more"_s);
    for (QWidget* w : std::initializer_list<QWidget*>{m_record, m_copy, m_searchWeb, m_website, m_more}) {
        actionRow->addWidget(w);
    }
    actionRow->addStretch(1);
    m_upper->addWidget(actions);
    connect(m_record, &QPushButton::clicked, this, [this] { m_player.setRecording(!m_state.recording); });
    connect(m_copy, &QPushButton::clicked, this, [this] { Q_EMIT copyRequested(m_state.song); });
    connect(m_searchWeb, &QPushButton::clicked, this, [this] { Q_EMIT searchWebRequested(m_state.song); });
    connect(m_website, &QPushButton::clicked, this, [this] { Q_EMIT websiteRequested(m_state.station); });
    connect(m_more, &QToolButton::clicked, this, [this] { Q_EMIT moreRequested(m_more); });

    m_earlier = new QWidget(m_main);
    m_earlier->setObjectName(u"earlier"_s);
    auto* earlier = new QVBoxLayout(m_earlier);
    earlier->setContentsMargins(0, 0, 0, 0);
    earlier->setSpacing(gap::items());
    m_earlierHead = new QVBoxLayout;
    m_earlierHead->setSpacing(gap::items());
    auto* label = new QHBoxLayout;
    label->setSpacing(gap::items());
    label->addWidget(sectionLabel(tr("Earlier on this station"), m_earlier), 0, Qt::AlignBaseline);
    label->addStretch(1);
    m_allSongs = button({}, tk::ui::Kind::Link, Size::Small, {}, m_earlier);
    m_allSongs->setObjectName(u"allSongs"_s);
    m_allSongs->setToolTip(plainTip(tr("The songs this station played, in History")));
    m_allSongs->hide();
    connect(m_allSongs, &QPushButton::clicked, this, [this] { Q_EMIT allSongsRequested(m_state.station); });
    label->addWidget(m_allSongs, 0, Qt::AlignBaseline);
    m_earlierHead->addLayout(label);
    m_noEarlier = new StatusLine(State::Note, tr("Songs appear here on stations that send their titles."), {}, m_earlier);
    m_earlierHead->addWidget(m_noEarlier);
    earlier->addLayout(m_earlierHead);
    // The rows reach out by their own padding, so their words line up with the label's.
    m_earlierRows = new QVBoxLayout;
    m_earlierRows->setContentsMargins(0, 0, 0, 0);
    m_earlierRows->setSpacing(gap::tight());
    earlier->addLayout(m_earlierRows);
    right->addWidget(m_earlier);
    right->addStretch(1);
    columns->addLayout(right, 1);
    body()->addWidget(m_main);
}

void NowPlayingPage::setNarrow(bool narrow)
{
    Page::setNarrow(narrow);
    fit();
    refresh();
}

void NowPlayingPage::resizeEvent(QResizeEvent* event)
{
    Page::resizeEvent(event);
    fit();
}

void NowPlayingPage::showEvent(QShowEvent* event)
{
    Page::showEvent(event);
    m_backdrop->setShown(true);
    m_earlierFor.clear();
    refresh();
    fit();
}

void NowPlayingPage::hideEvent(QHideEvent* event)
{
    Page::hideEvent(event);
    m_backdrop->setShown(false);
}

void NowPlayingPage::setCoverColours(bool on)
{
    m_backdrop->setEnabled(on);
}

void NowPlayingPage::fit()
{
    const QWidget* top = window();
    const qreal high = (top != nullptr ? top->height() : height()) / textScale();
    const bool narrow = isNarrow();
    const model::VisualizerMode mode = m_tools.visualizerMode();
    const bool ring = mode == model::VisualizerMode::Ring;
    const bool low = narrow || ring || high < kLowBelow;
    const bool off = mode == model::VisualizerMode::Off;
    m_art->setSide(low ? kArtLow : kArt);
    // Eight choices: in a narrow window, or wherever they would cut the title (a window just
    // wide enough not to be narrow, with the side rail open: owner, 2026-12-21), they are a
    // drop-down naming the look, so the title keeps its room and the page fits the narrowest
    // window (the window stops at the narrow form's width; segments there held it wider than
    // the narrow form, 2026-12-20). Short of that, their "Visualizer" label gives way first.
    m_choice->setSmall(narrow);
    const ChoiceRoom choices = narrow ? ChoiceRoom::Folded : choiceRoom();
    m_choiceLabel->setVisible(choices == ChoiceRoom::All);
    const bool folded = choices == ChoiceRoom::Folded;
    m_choice->setVisible(!folded);
    m_choiceList->setVisible(folded);
    m_fullScreen->setVisible(!off);
    m_vizHolder->setVisible(!off);
    const bool standing = mode == model::VisualizerMode::Bars || mode == model::VisualizerMode::Glow ||
                          mode == model::VisualizerMode::Lights || mode == model::VisualizerMode::Fade;
    body()->setStretch(body()->indexOf(m_vizAbove), 1);
    body()->setStretch(body()->indexOf(m_vizBelow), standing || off ? 0 : 1);
    m_viz->setBars(narrow ? kBarsNarrow : kBars);
    m_shortWindow = high < kShortBelow;
    fitRoom(true);
}

NowPlayingPage::ChoiceRoom NowPlayingPage::choiceRoom() const
{
    // Measured from what the parts ask for, not from what they have now, so the answer does
    // not depend on how they are shown at this moment.
    const QLayout* row = head()->layout();
    const QMargins outer = widget()->layout()->contentsMargins();
    const QMargins inner = row != nullptr ? row->contentsMargins() : QMargins();
    const int space = row != nullptr ? std::max(0, row->spacing()) : gap::items();
    const int room = viewport()->width() - outer.left() - outer.right() - inner.left() - inner.right();
    const int words = QFontMetrics(tk::ui::font(Role::Title)).horizontalAdvance(title()) + scaled(2);
    const int least = m_back->sizeHint().width() + space + words + space + m_choice->sizeHint().width() + space +
                      m_fullScreen->sizeHint().width();
    if (least + space + m_choiceLabel->sizeHint().width() <= room) {
        return ChoiceRoom::All;
    }
    return least <= room ? ChoiceRoom::NoLabel : ChoiceRoom::Folded;
}

bool NowPlayingPage::eventFilter(QObject* watched, QEvent* event)
{
    // What the song's part asks for changes with its parts (a cover's note, a longer title).
    if (watched == m_main && (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Move)) {
        fitRoom(false);
    }
    if (watched == viewport() && event->type() == QEvent::Resize) {
        const auto* resize = static_cast<QResizeEvent*>(event);
        if (resize->size().width() != resize->oldSize().width()) {
            fit();
        }
    }
    return Page::eventFilter(watched, event);
}

void NowPlayingPage::fitRoom(bool rebuild)
{
    const QWidget* top = window();
    const model::VisualizerMode mode = m_tools.visualizerMode();
    const bool ring = mode == model::VisualizerMode::Ring;
    const bool off = mode == model::VisualizerMode::Off;
    const int most = std::max(scaled(ring ? kRingMost : kVizMost),
                              top != nullptr ? qRound(top->height() * (ring ? kRingShare : kVizShare)) : 0);
    // Heights as the parts ask for them, never as they are drawn this moment: while the
    // visualizer grows, the song's part is squeezed for a moment, and a visualizer sized from
    // that went on changing the two in turn.
    const auto mainHigh = [this] {
        return m_main->hasHeightForWidth() ? m_main->heightForWidth(m_main->width()) : m_main->sizeHint().height();
    };
    // How tall the song's part is with the earlier songs beside it, wherever they are now: as
    // it asked the last time they were beside it for this song, else as their parts ask. An
    // estimate alone came out a few px short, and the page swung between the two for ever.
    const int mainTop = m_main->mapTo(widget(), QPoint()).y();
    int beside = mainHigh();
    if (!m_short) {
        m_besideHigh = beside;
    } else if (!m_earlier->isHidden()) {
        beside = std::max(beside + m_right->spacing() + m_earlier->sizeHint().height(), m_besideHigh);
    }
    const int view = viewport()->height();
    const int least = scaled(ring ? kRingLeast : kVizLeast);
    const int need = mainTop + beside + body()->spacing() + least + gap::items();
    const bool under = m_shortWindow || (!off && need > view);
    if (under != m_short || rebuild) {
        m_short = under;
        // The list moves whole; its rows stay, only as many as now fit.
        placeEarlier(under);
        refreshEarlier();
    }
    if (m_short) {
        // Nothing stretches above it here: it stands one gap under the song's part, and takes
        // the room left in sight, at least a small strip.
        const int room = view - (mainTop + mainHigh() + body()->spacing()) - gap::items();
        m_vizHolder->setFixedHeight(std::clamp(room, scaled(kVizSmallest), std::max(scaled(kVizSmallest), most)));
    } else {
        m_vizHolder->setMinimumHeight(least);
        m_vizHolder->setMaximumHeight(std::max(least, most));
    }
}

void NowPlayingPage::placeEarlier(bool under)
{
    QVBoxLayout* to = under ? body() : m_right;
    if (to->indexOf(m_earlier) >= 0) {
        return;
    }
    (under ? m_right : body())->removeWidget(m_earlier);
    if (under) {
        body()->insertWidget(body()->indexOf(m_vizHolder) + 1, m_earlier);
    } else {
        // Before the column's closing stretch.
        m_right->insertWidget(m_right->count() - 1, m_earlier);
    }
}

void NowPlayingPage::refresh()
{
    m_state = m_player.state();
    const model::PlayingState& s = m_state;
    // Another song may make the song's part taller or shorter: measure it beside again.
    if (const QString song = s.station.id + u'\n' + s.song.line(); song != m_besideFor) {
        m_besideFor = song;
        m_besideHigh = 0;
    }
    const bool withSong = !s.song.isEmpty() && (s.phase == Phase::Playing || s.phase == Phase::Reconnecting);
    m_art->setArt(s.station, s.song, withSong);
    // With the cover's colours chosen, the window takes the colours of the picture shown.
    m_backdrop->setArt(s.station, s.song, withSong);
    m_coverNote->setVisible(withSong && !s.song.coverFile.isEmpty());
    //: %1 is where the song's cover came from: MusicBrainz, iTunes or Deezer.
    m_coverNote->setText(tr("Cover from %1").arg(s.song.coverFrom.isEmpty() ? u"MusicBrainz"_s : s.song.coverFrom));
    m_stationArt->setStation(s.station);
    m_stationName->setText(s.hasStation() ? s.station.name : tr("Nothing is playing"));
    const bool recording = s.recording;
    m_recMark->setVisible(recording);
    m_recMark->setText(tr("Recording %1").arg(recordClock(s.recordedSeconds)));
    m_title->setVisible(withSong);
    m_artist->setVisible(withSong && !s.song.artist.isEmpty());
    m_noSong->setVisible(!withSong);
    if (withSong) {
        m_namesFor = s.station.id;
        m_names = true;
    }
    m_title->setText(s.song.title.isEmpty() ? s.song.artist : s.song.title);
    m_artist->setText(s.song.title.isEmpty() ? QString() : s.song.artist);
    QString words;
    switch (s.phase) {
    case Phase::Nothing:
        words = tr("Click a station to start.");
        break;
    case Phase::Stopped:
        words = s.stoppedBySleep ? tr("Stopped by the sleep timer") : tr("Played last");
        break;
    case Phase::Connecting:
        words = tr("Connecting...");
        break;
    case Phase::Playing: {
        // A station that named its songs before is only between names (just tuned in, a jingle,
        // or talk: a news station names a spot now and then): saying it does not name them
        // contradicts the songs listed under it, and "waiting for the song" promised one that may
        // not come (owner, 2026-12-21).
        // Read once a station: the state changes many times a second.
        if (m_namesFor != s.station.id) {
            const QList<model::SongPlay> heard = m_library.songHistory();
            m_names = std::any_of(heard.cbegin(), heard.cend(),
                                  [&s](const model::SongPlay& play) { return play.station.id == s.station.id; });
            m_namesFor = s.station.id;
        }
        words = m_names ? tr("No title for what is playing now") : tr("This station does not say what it plays");
        break;
    }
    case Phase::Reconnecting:
        words = tr("The station dropped out. Reconnecting...");
        break;
    case Phase::NotAnswering:
        words = notAnsweringText(s.why);
        break;
    }
    m_noSong->setText(words);

    const bool narrow = isNarrow();
    if (recording) {
        m_record->setText(tr("Stop recording"));
        setButtonIcon(m_record, u"circle-stop"_s);
        m_record->setToolTip(tipWithKey(tr("Stop recording"), QKeySequence(Qt::CTRL | Qt::Key_R)));
    } else {
        m_record->setText(tr("Record"));
        setButtonIcon(m_record, u"circle-dot"_s);
        // Grey while the station connects or is silent, and says why.
        const bool canRecord = s.phase == Phase::Playing || s.phase == Phase::Reconnecting;
        const QString waiting = s.phase == Phase::Nothing ? tr("Record, once a station plays")
                                                          : tr("Record, once the station plays");
        m_record->setToolTip(tipWithKey(canRecord ? tr("Record") : waiting, QKeySequence(Qt::CTRL | Qt::Key_R)));
    }
    // Parts that give way hand the keyboard to More, which stays (setShown).
    setUsable(m_record, recording || s.phase == Phase::Playing || s.phase == Phase::Reconnecting, m_more);
    setShown(m_copy, withSong, m_more);
    setShown(m_searchWeb, withSong && !narrow, m_more);
    const QUrl site(s.station.homepage);
    const bool web = site.isValid() && (site.scheme() == u"https" || site.scheme() == u"http");
    m_website->setVisible(!narrow);
    m_website->setEnabled(web);
    // With no station at all, the grey buttons wait for one rather than blame it.
    const bool none = !s.hasStation();
    if (web) {
        m_website->setToolTip(tk::ui::plainTip(site.host()));
    } else {
        m_website->setToolTip(none ? tr("Website, once a station plays") : tr("This station has no website"));
    }
    if (none) {
        m_more->setToolTip(tr("More, once a station plays"));
    } else {
        m_more->setToolTip(narrow ? tr("More: search the web, the station's website") : tr("More"));
    }
    m_more->setAccessibleName(m_more->toolTip());
    m_more->setEnabled(s.hasStation());
    refreshFacts();
    refreshEarlier();
}

void NowPlayingPage::refreshFacts()
{
    const model::StationFacts facts = m_tools.facts();
    const QStringList texts{facts.place, facts.language, facts.styles};
    for (int i = 0; i < m_facts.size(); ++i) {
        QWidget* fact = m_facts.at(i);
        const QString& text = texts.at(i);
        fact->setVisible(!text.isEmpty() && m_state.hasStation());
        fact->findChild<Line*>(u"factText"_s)->setText(text);
        fact->setAccessibleName(text);
    }
    m_stream->setText(buttonText(facts.stream));
    m_stream->setVisible(!facts.stream.isEmpty() && m_state.hasStation());
    const auto count = facts.streams.size();
    m_stream->setEnabled(count > 1);
    m_stream->setToolTip(count > 1 ? tr("Choose another sound quality") : tr("The sound quality you hear"));
    m_stream->setAccessibleName(facts.stream);
}

int NowPlayingPage::earlierCount() const
{
    return m_earlierRows->count();
}

void NowPlayingPage::takeEarlierFrom(int index)
{
    while (m_earlierRows->count() > index) {
        QLayoutItem* item = m_earlierRows->takeAt(index);
        if (QWidget* w = item->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
}

void NowPlayingPage::refreshEarlier()
{
    const bool withSong = !m_state.song.isEmpty();
    const QString key = m_state.station.id + u'\n' + m_state.song.line() + (isNarrow() ? u"n"_s : u"w"_s);
    // Another song, station or history starts the list afresh; a resize keeps the rows there
    // and only adds or takes away the last ones (owner, 2026-12-21: rebuilt at every step of a
    // resize, the list flickered).
    const bool fresh = key != m_earlierFor || !isVisible();
    m_earlierFor = key;
    if (fresh) {
        takeEarlierFrom(0);
    }
    if (!isVisible() || !m_state.hasStation()) {
        m_earlier->setVisible(m_state.hasStation() && !withSong);
        m_noEarlier->setVisible(!withSong);
        m_allSongs->hide();
        return;
    }
    const QWidget* top = window();
    const qreal high = (top != nullptr ? top->height() : height()) / textScale();
    // Under the visualizer in a short window there is room for as many as in a tall one.
    const bool ring = m_tools.visualizerMode() == model::VisualizerMode::Ring;
    const bool off = m_tools.visualizerMode() == model::VisualizerMode::Off;
    const int most = off ? kEarlierMost
                     : high >= kShortBelow && (isNarrow() || ring || high < kLowBelow) ? kEarlierLow
                                                                                       : kEarlier;
    // With the visualizer off, as many as the room under the song holds (owner, 2026-12-20:
    // one song in a smaller window, with nothing else under it).
    const int listTop = m_earlier->mapTo(widget(), QPoint(0, m_earlierRows->geometry().top())).y();
    const int room = viewport()->height() - listTop - pad::page();
    int used = 0;
    int shown = 0;
    // The song playing heads the history: the ones before it are listed.
    bool skippedNow = false;
    for (const model::SongPlay& play : m_library.songHistory()) {
        if (play.station.id != m_state.station.id) {
            continue;
        }
        if (!skippedNow && withSong && play.song.line() == m_state.song.line()) {
            skippedNow = true;
            continue;
        }
        const QString which = QString::number(play.playedAt.toMSecsSinceEpoch()) + u'\n' + play.song.line();
        QWidget* row = shown < m_earlierRows->count() ? m_earlierRows->itemAt(shown)->widget() : nullptr;
        if (row != nullptr && row->property("play").toString() != which) {
            takeEarlierFrom(shown);
            row = nullptr;
        }
        const bool made = row == nullptr;
        if (made) {
            SongRow::Options options;
            options.picture = false;
            options.time = QLocale().toString(play.playedAt.time(), u"HH:mm"_s);
            options.playAction = false;
            auto* songRow = new SongRow(play.song, options, m_earlier);
            songRow->setProperty("play", which);
            connect(songRow, &SongRow::copyRequested, this, [this, song = play.song] { Q_EMIT copyRequested(song); });
            // The station already plays: a click on a song heard on it copies the song, gently.
            connect(songRow, &SongRow::clicked, this, [this, song = play.song] { Q_EMIT copyRequested(song); });
            connect(songRow, &SongRow::searchRequested, this,
                    [this, song = play.song] { Q_EMIT searchWebRequested(song); });
            row = songRow;
        }
        const int rowHigh = row->sizeHint().height() + (shown > 0 ? m_earlierRows->spacing() : 0);
        if (off && shown >= kEarlierLow && used + rowHigh > room) {
            if (made) {
                row->deleteLater();
            }
            break;
        }
        used += rowHigh;
        if (made) {
            m_earlierRows->addWidget(row);
        }
        if (++shown >= most) {
            break;
        }
    }
    takeEarlierFrom(shown);
    m_noEarlier->setVisible(!withSong && shown == 0);
    m_earlier->setVisible(shown > 0 || !withSong);
    // History keeps more of them than the page lists: Show all, with how many (the song playing
    // counted, as History counts it), asked of the library once for each song.
    if (fresh) {
        m_earlierKept = m_library.songHistoryCount({}, m_state.station.id);
    }
    const int kept = shown > 0 ? m_earlierKept : 0;
    const bool more = kept > shown + (skippedNow ? 1 : 0);
    m_allSongs->setText(tr("Show all %1").arg(QLocale().toString(kept)));
    m_allSongs->setAccessibleName(tr("Show all %Ln song(s) from this station", nullptr, kept));
    m_allSongs->setVisible(more);
}

QMenu* NowPlayingPage::openStreams()
{
    const model::StationFacts facts = m_tools.facts();
    auto* menu = new QMenu(this);
    menu->setObjectName(u"streamsMenu"_s);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    setMenuBoxWidth(menu, kStreamsMenu);
    addMenuHeading(menu, tr("Sound quality"));
    for (int i = 0; i < facts.streams.size(); ++i) {
        const model::StreamChoice& choice = facts.streams.at(i);
        QAction* item = menu->addAction(choice.label);
        item->setCheckable(true);
        item->setChecked(choice.current);
        connect(item, &QAction::triggered, this, [this, i] { m_tools.chooseStream(i); });
    }
    // With one choice there is no "next" to name: the note says what happens instead.
    addMenuNote(menu, facts.streams.size() > 1 ? tr("If one stops answering, Radiobox moves to the next by itself.")
                                               : tr("If it stops answering, Radiobox connects again by itself."));
    m_stream->setDown(true);
    connect(menu, &QMenu::aboutToHide, m_stream, [button = m_stream] { button->setDown(false); });
    popUnder(menu, m_stream);
    return menu;
}

} // namespace radiobox::ui::player
