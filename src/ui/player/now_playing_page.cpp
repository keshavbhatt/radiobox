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
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QLocale>
#include <QMenu>
#include <QPushButton>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;
using namespace tk::ui;
using Phase = radiobox::ui::model::PlayingState::Phase;

namespace radiobox::ui::player {

namespace {

// In px at the base text size, as the sheet draws Now playing's backdrop design.
constexpr int kArt = 240;
constexpr int kArtNarrow = 150;
constexpr int kStationArt = 28;
constexpr int kBars = 120;
constexpr int kBarsNarrow = 70;
constexpr int kVizLeast = 64;
/// The earlier songs' column on the right.
constexpr int kEarlierColumn = 300;
/// Beside the earlier songs' column the song keeps at least this much; with less, the earlier
/// songs go under it, as in the narrow window.
constexpr int kSongLeast = 320;
/// The visualizer rises behind this share of the page's height from its foot; the Ring, a
/// circle that needs height more than width, behind more of it.
constexpr qreal kVizShare = 0.55;
constexpr qreal kVizShareNarrow = 0.36;
constexpr qreal kRingShare = 0.62;
constexpr qreal kRingShareNarrow = 0.5;
/// How strongly it shows at its foot, dimmed so the words over it stay readable: less in the
/// light theme and in the narrow window, where the words lie over more of it.
constexpr qreal kVizStrength = 0.45;
constexpr qreal kVizStrengthSoft = 0.35;
/// The share of its height, from the foot, where it shows that strongly; above it fades out.
constexpr qreal kVizWhole = 0.4;
constexpr int kEarlier = 2;
/// As many as fit in sight, up to this many.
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
    body()->addStretch(1);
    // The visualizer lies behind the page's words, which scroll over it: a part of the view the
    // page scrolls in, under what it holds, not of its layout.
    m_vizHolder = new QWidget(viewport());
    m_vizHolder->setObjectName(u"visualizerHolder"_s);
    m_vizHolder->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_viz = new VisualizerView(feed, kBars, m_vizHolder);
    m_viz->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_veil = new BackdropVeil(*m_backdrop, m_vizHolder);
    m_vizHolder->lower();
    m_main->installEventFilter(this);
    m_earlier->installEventFilter(this);
    connect(notifier(), &StyleNotifier::changed, this, &NowPlayingPage::fitBackdrop);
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
    m_rightColumn->setFixedWidth(scaled(kEarlierColumn));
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

    auto* middle = new QVBoxLayout;
    m_upper = new QVBoxLayout;
    m_upper->setSpacing(gap::groups());
    middle->addLayout(m_upper);
    middle->addStretch(1);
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

    // The song's column is narrower beside the earlier songs: the actions go on to a second line
    // where they do not fit, as drawn.
    auto* actions = new FlowRow(m_main);
    actions->setObjectName(u"actions"_s);
    m_record = action(tr("Record"), u"circle-dot"_s, actions);
    m_record->setObjectName(u"record"_s);
    m_copy = action(tr("Copy song"), u"copy"_s, actions);
    m_searchWeb = action(tr("Search the web"), u"search"_s, actions);
    m_website = action(tr("Website"), u"external-link"_s, actions);
    m_website->setObjectName(u"website"_s);
    m_more = iconButton(u"ellipsis"_s, tr("More"), {}, tk::ui::Kind::Default, Size::Default, actions);
    m_more->setObjectName(u"more"_s);
    for (QWidget* w : std::initializer_list<QWidget*>{m_record, m_copy, m_searchWeb, m_website, m_more}) {
        actions->addPart(w);
    }
    m_upper->addWidget(actions);
    columns->addLayout(middle, 1);
    connect(m_record, &QPushButton::clicked, this, [this] { m_player.setRecording(!m_state.recording); });
    connect(m_copy, &QPushButton::clicked, this, [this] { Q_EMIT copyRequested(m_state.song); });
    connect(m_searchWeb, &QPushButton::clicked, this, [this] { Q_EMIT searchWebRequested(m_state.song); });
    connect(m_website, &QPushButton::clicked, this, [this] { Q_EMIT websiteRequested(m_state.station); });
    connect(m_more, &QToolButton::clicked, this, [this] { Q_EMIT moreRequested(m_more); });

    // The earlier songs in a column of their own on the right.
    m_rightColumn = new QWidget(m_main);
    m_rightColumn->setObjectName(u"earlierColumn"_s);
    m_right = new QVBoxLayout(m_rightColumn);
    m_right->setContentsMargins(0, 0, 0, 0);
    m_right->setSpacing(0);
    m_earlier = new QWidget(m_rightColumn);
    m_earlier->setObjectName(u"earlier"_s);
    auto* earlier = new QVBoxLayout(m_earlier);
    earlier->setContentsMargins(0, 0, 0, 0);
    earlier->setSpacing(gap::items());
    m_earlierHead = new QVBoxLayout;
    m_earlierHead->setSpacing(gap::items());
    m_earlierHead->addWidget(sectionLabel(tr("Earlier on this station"), m_earlier));
    m_noEarlier = new StatusLine(State::Note, tr("Songs appear here on stations that send their titles."), {}, m_earlier);
    m_earlierHead->addWidget(m_noEarlier);
    earlier->addLayout(m_earlierHead);
    // The rows reach out by their own padding, so their words line up with the label's.
    m_earlierRows = new QVBoxLayout;
    m_earlierRows->setContentsMargins(0, 0, 0, 0);
    m_earlierRows->setSpacing(gap::tight());
    earlier->addLayout(m_earlierRows);
    m_right->addWidget(m_earlier);
    m_right->addStretch(1);
    columns->addWidget(m_rightColumn);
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

void NowPlayingPage::fit()
{
    const bool narrow = isNarrow();
    const model::VisualizerMode mode = m_tools.visualizerMode();
    const bool off = mode == model::VisualizerMode::Off;
    m_art->setSide(narrow ? kArtNarrow : kArt);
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
    // At once, not at the next pass of the event loop: a window dragged wider showed the title
    // cut for a moment, beside parts laid out for the narrower one.
    if (QLayout* row = head()->layout()) {
        row->activate();
    }
    m_vizHolder->setVisible(!off);
    m_viz->setBars(narrow ? kBarsNarrow : kBars);
    // Three columns where the song keeps its least width beside the earlier songs; else they go
    // under the song, as in the narrow window. The page's right margin gives way to a scroll bar,
    // so the room is the same with one or without.
    const QMargins outer = widget()->layout()->contentsMargins();
    const int room = viewport()->width() - outer.left() - outer.right() - body()->contentsMargins().left() -
                     m_main->layout()->contentsMargins().left();
    const int beside = scaled(kArt) + scaled(kSongLeast) + scaled(kEarlierColumn) + (2 * m_columns->spacing());
    placeEarlier(narrow || room < beside);
    m_earlierFor.clear();
    refreshEarlier();
    fitBackdrop();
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
    const QEvent::Type type = event->type();
    // The song's part moved or changed its width: the visualizer follows it across. The earlier
    // songs moved (the song's part grew or shrank above them): their room changed.
    if (watched == m_main && (type == QEvent::Move || type == QEvent::Resize)) {
        fitBackdrop();
    } else if (watched == m_earlier && (type == QEvent::Move || type == QEvent::Resize) && isVisible()) {
        refreshEarlier();
    }
    return Page::eventFilter(watched, event);
}

void NowPlayingPage::fitBackdrop()
{
    const bool narrow = isNarrow();
    const bool ring = m_tools.visualizerMode() == model::VisualizerMode::Ring;
    const QRect view = viewport()->rect();
    const qreal share = ring ? (narrow ? kRingShareNarrow : kRingShare) : (narrow ? kVizShareNarrow : kVizShare);
    const int high = std::min(view.height(), std::max(scaled(kVizLeast), qRound(view.height() * share)));
    // As wide as the page's words: from the picture's left edge to the earlier songs' right,
    // standing on the foot of the page, the playing bar.
    const int left = m_main->mapTo(viewport(), QPoint(m_main->layout()->contentsMargins().left(), 0)).x();
    const int right = m_main->mapTo(viewport(), QPoint(m_main->width(), 0)).x() - pad::row();
    const QRect box(left, view.height() - high, std::max(0, right - left), high);
    if (box != m_vizHolder->geometry()) {
        m_vizHolder->setGeometry(box);
        m_viz->setGeometry(m_vizHolder->rect());
        m_veil->setGeometry(m_vizHolder->rect());
    }
    m_veil->setShowing(narrow || !tk::ui::isDark() ? kVizStrengthSoft : kVizStrength, kVizWhole);
}

void NowPlayingPage::placeEarlier(bool under)
{
    m_under = under;
    m_rightColumn->setVisible(!under);
    QVBoxLayout* to = under ? body() : m_right;
    if (to->indexOf(m_earlier) >= 0) {
        return;
    }
    (under ? m_right : body())->removeWidget(m_earlier);
    if (under) {
        body()->insertWidget(body()->indexOf(m_main) + 1, m_earlier);
    } else {
        // Before the column's closing stretch.
        m_right->insertWidget(m_right->count() - 1, m_earlier);
    }
}

void NowPlayingPage::refresh()
{
    m_state = m_player.state();
    const model::PlayingState& s = m_state;
    const bool withSong = !s.song.isEmpty() && (s.phase == Phase::Playing || s.phase == Phase::Reconnecting);
    m_art->setArt(s.station, s.song, withSong);
    // The window takes the colours of the picture shown: the song's cover, or the station's.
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
        // A station that named its songs before is only between names (just tuned in, or a
        // jingle): saying it does not name them contradicts the songs listed under it.
        // Read once a station: the state changes many times a second.
        if (m_namesFor != s.station.id) {
            const QList<model::SongPlay> heard = m_library.songHistory();
            m_names = std::any_of(heard.cbegin(), heard.cend(),
                                  [&s](const model::SongPlay& play) { return play.station.id == s.station.id; });
            m_namesFor = s.station.id;
        }
        words = m_names ? tr("Waiting for the station to name the song") : tr("This station does not say what it plays");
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

int NowPlayingPage::earlierRoom() const
{
    // Wherever they are, as many as the room from their list down to the foot of the page holds;
    // the visualizer behind takes none of it (in the narrowest window one is in sight, and the
    // page scrolls to the rest).
    const qreal size = textScale();
    if (m_rowHigh <= 0 || !qFuzzyCompare(size, m_rowHighFor)) {
        SongRow::Options options;
        options.picture = false;
        options.time = u"00:00"_s;
        options.playAction = false;
        const SongRow sample(model::Song{u"A"_s, u"A"_s, {}, {}}, options);
        m_rowHigh = sample.sizeHint().height() + m_earlierRows->spacing();
        m_rowHighFor = size;
    }
    const int listTop = m_earlier->mapTo(widget(), QPoint(0, m_earlierRows->geometry().top())).y();
    const int room = viewport()->height() - listTop - pad::page() + m_earlierRows->spacing();
    return std::clamp(room / std::max(1, m_rowHigh), kEarlier, kEarlierMost);
}

void NowPlayingPage::refreshEarlier()
{
    const bool withSong = !m_state.song.isEmpty();
    const int most = isVisible() ? earlierRoom() : kEarlier;
    const QString key = m_state.station.id + u'\n' + m_state.song.line() + (isNarrow() ? u"n"_s : u"w"_s) +
                        QString::number(most);
    if (key == m_earlierFor && isVisible()) {
        return;
    }
    m_earlierFor = key;
    while (QLayoutItem* item = m_earlierRows->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
    if (!isVisible() || !m_state.hasStation()) {
        m_earlier->setVisible(m_state.hasStation() && !withSong);
        m_noEarlier->setVisible(!withSong);
        return;
    }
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
        SongRow::Options options;
        options.picture = false;
        options.time = QLocale().toString(play.playedAt.time(), u"HH:mm"_s);
        options.playAction = false;
        auto* row = new SongRow(play.song, options, m_earlier);
        connect(row, &SongRow::copyRequested, this, [this, song = play.song] { Q_EMIT copyRequested(song); });
        // The station already plays: a click on a song heard on it copies the song, gently.
        connect(row, &SongRow::clicked, this, [this, song = play.song] { Q_EMIT copyRequested(song); });
        connect(row, &SongRow::searchRequested, this, [this, song = play.song] { Q_EMIT searchWebRequested(song); });
        m_earlierRows->addWidget(row);
        if (++shown >= most) {
            break;
        }
    }
    m_noEarlier->setVisible(!withSong && shown == 0);
    m_earlier->setVisible(shown > 0 || !withSong);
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
