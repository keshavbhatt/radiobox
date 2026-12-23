#include "ui/pages/recordings_page.h"

#include "tk/ui/buttons.h"
#include "tk/ui/choices.h"
#include "tk/ui/style.h"
#include "tk/ui/surfaces.h"
#include "tk/ui/text.h"
#include "ui/parts/recycle_list.h"
#include "ui/parts/rows.h"
#include "ui/parts/shelf.h"
#include "ui/parts/station_art.h"
#include "ui/player/player_text.h"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QLocale>
#include <QPushButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobox::ui {

namespace {

constexpr qint64 kKilo = 1000;
constexpr int kTen = 10;
constexpr int kSecondsInMinute = 60;

} // namespace

RecordingsPage::RecordingsPage(model::Recordings* recordings, model::Player& player, QWidget* parent)
    : Page(tr("Recordings"), parent)
    , m_recordings(recordings)
    , m_player(player)
    , m_kinds(new SegmentBox({tr("Songs"), tr("Whole recordings")}, 0, nullptr, this))
    , m_openFolder(button(tr("Open folder"), tk::ui::Kind::Default, Size::Default, u"folder-open"_s, this))
    , m_list(new QWidget(widget()))
    , m_listColumn(new QVBoxLayout(m_list))
    , m_files(new RecycleList([this](int /*kind*/, QWidget* holder) { return makeRow(holder); },
                              [this](QWidget* row, int index) { fillRow(row, index); }, m_list))
    , m_path(new PathLine({}, widget()))
    , m_empty(new EmptyState(u"disc-3"_s, tr("Nothing recorded yet"),
                             tr("Press Record while a station plays. Radiobox saves the sound exactly as the "
                                "station sends it, one file for each song."),
                             EmptyKind::Neutral, widget()))
{
    setObjectName(u"recordingsPage"_s);
    m_kinds->setAccessibleName(tr("Show"));
    head()->addAction(m_kinds);
    head()->addAction(m_openFolder);
    connect(m_kinds, &SegmentBox::currentChanged, this, [this](int index) { setSongs(index == 0); });
    connect(m_openFolder, &QPushButton::clicked, this, [this] {
        if (m_recordings != nullptr) {
            Q_EMIT openFolderRequested(m_recordings->folder());
        }
    });
    connect(m_path, &PathLine::showInFolderRequested, this,
            [this](const QString& path) { Q_EMIT openFolderRequested(path); });

    m_listColumn->setContentsMargins(Shelf::bleed(), 0, Shelf::bleed(), 0);
    m_listColumn->setSpacing(gap::tight());
    m_listColumn->addWidget(m_files);

    QPushButton* settings = button(tr("Recording settings"), tk::ui::Kind::Default, Size::Default, u"settings"_s);
    connect(settings, &QPushButton::clicked, this, &RecordingsPage::settingsRequested);
    m_empty->addAction(settings);

    body()->addWidget(m_list);
    body()->addWidget(m_path);
    body()->addWidget(m_empty, 1);
    body()->addStretch(0);

    if (m_recordings != nullptr) {
        connect(m_recordings, &model::Recordings::changed, this, &RecordingsPage::rebuild);
    }
    connect(&m_player, &model::Player::stateChanged, this, &RecordingsPage::refreshLive);
    rebuild();
}

RecordingsPage::~RecordingsPage() = default;

void RecordingsPage::setNarrow(bool narrow)
{
    Page::setNarrow(narrow);
    m_openFolder->setText(narrow ? QString() : tr("Open folder"));
    m_openFolder->setToolTip(narrow ? tr("Open folder") : QString());
    // Its name stays for a screen reader when only its icon shows.
    m_openFolder->setAccessibleName(tr("Open folder"));
}

void RecordingsPage::setSongs(bool songs)
{
    if (songs == m_songs) {
        return;
    }
    m_songs = songs;
    m_kinds->setCurrent(songs ? 0 : 1);
    rebuild();
}

QString RecordingsPage::sizeText(qint64 bytes)
{
    static const QStringList kUnits{u"B"_s, u"kB"_s, u"MB"_s, u"GB"_s, u"TB"_s};
    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= kKilo && unit < kUnits.size() - 1) {
        value /= kKilo;
        ++unit;
    }
    const int decimals = unit > 0 && value < kTen ? 1 : 0;
    return u"%1 %2"_s.arg(QLocale().toString(value, 'f', decimals), kUnits.at(unit));
}

QString RecordingsPage::clockText(int seconds)
{
    return u"%1:%2"_s.arg(seconds / kSecondsInMinute, 2, 10, QLatin1Char('0'))
        .arg(seconds % kSecondsInMinute, 2, 10, QLatin1Char('0'));
}

QString RecordingsPage::fileLine(const model::Recording& recording, const QDate& today)
{
    const QString length =
        u"%1:%2"_s.arg(recording.seconds / kSecondsInMinute).arg(recording.seconds % kSecondsInMinute, 2, 10, QLatin1Char('0'));
    const QDate day = recording.finishedAt.date();
    const QString at = player::timeText(recording.finishedAt.time());
    QString when;
    if (day == today) {
        when = tr("today %1").arg(at);
    } else if (day == today.addDays(-1)) {
        when = tr("yesterday %1").arg(at);
    } else {
        when = tr("%1 %2").arg(QLocale().toString(day, u"d MMMM"_s), at);
    }
    QStringList parts;
    if (!recording.station.name.isEmpty()) {
        parts << recording.station.name;
    }
    parts << length << when;
    return parts.join(u" · "_s);
}

void RecordingsPage::rebuild()
{
    const QList<model::Recording> all = m_recordings != nullptr ? m_recordings->recordings() : QList<model::Recording>();
    m_anyFiles = !all.isEmpty();
    // The newest file's kind shows, when the page is made and when a file arrives: a whole
    // recording just made is not left behind an empty Songs.
    if (all.size() > m_knownCount && all.first().whole == m_songs) {
        m_songs = !all.first().whole;
        m_kinds->setCurrent(m_songs ? 0 : 1);
    }
    m_knownCount = all.size();
    m_today = QDate::currentDate();
    m_shown.clear();
    for (const model::Recording& recording : all) {
        if (recording.whole != m_songs) {
            m_shown << recording;
        }
    }
    m_files->setCount(static_cast<int>(m_shown.size()));
    const bool none = all.isEmpty();
    setSubtitle(none ? QString()
                     //: The number of recordings and the room they take: "18 files · 96 MB".
                     : tr("%Ln file(s) · %1", nullptr, static_cast<int>(all.size()))
                           .arg(sizeText(m_recordings->totalBytes())));
    m_path->setPath(m_recordings != nullptr ? m_recordings->folder() : QString());
    m_kinds->setVisible(!none);
    m_openFolder->setVisible(!none);
    m_path->setVisible(!none);
    refreshLive();
}

QWidget* RecordingsPage::makeRow(QWidget* parent)
{
    auto* row = new RecordingRow({}, {}, 0, {}, parent);
    const auto path = [row] { return row->property("path").toString(); };
    connect(row, &RecordingRow::playRequested, this, [this, path] { Q_EMIT playRequested(path()); });
    connect(row, &RecordingRow::showRequested, this, [this, path] { Q_EMIT showRequested(path()); });
    connect(row, &RecordingRow::removeRequested, this, [this, path] { Q_EMIT removeRequested(path()); });
    return row;
}

void RecordingsPage::fillRow(QWidget* widget, int index)
{
    auto* row = static_cast<RecordingRow*>(widget);
    const model::Recording& recording = m_shown.at(index);
    row->setProperty("path", recording.path);
    row->setFile(QFileInfo(recording.path).fileName(), fileLine(recording, m_today), hueOf(recording.station),
                 sizeText(recording.bytes));
}

void RecordingsPage::refreshLive()
{
    const model::PlayingState state = m_player.state();
    // The recording being made, with its Stop; or right after one stops, its last song while the
    // file is written ("saving...", a song can wait a few seconds for its cover).
    const bool recording = state.recording;
    const bool saving = !recording && !state.savingRecording.isEmpty();
    QString name;
    QString line;
    if (recording) {
        name = state.song.isEmpty() ? state.station.name : state.song.line();
        line = tr("Recording from %1 · %2").arg(state.station.name, clockText(state.recordedSeconds));
    } else if (saving) {
        name = state.savingSong.isEmpty() ? state.savingRecording : state.savingSong.line();
        line = tr("%1 · saving...").arg(state.savingRecording);
    }
    const auto drop = [this] {
        // Its Stop may be what led here: it goes once that has returned.
        if (m_live != nullptr) {
            m_live->hide();
            m_live->setParent(nullptr);
            m_live->deleteLater();
            m_live = nullptr;
        }
    };
    const QString key = (saving ? u"saving:"_s : u"live:"_s) + name;
    if (!recording && !saving) {
        drop();
    } else if (m_live == nullptr || m_live->property("liveKey").toString() != key) {
        drop();
        auto* live = new RecordingRow(name, line, m_list, saving);
        live->setProperty("liveKey", key);
        if (!saving) {
            connect(live, &RecordingRow::stopRequested, this, &RecordingsPage::stopRecordingRequested);
        }
        connect(live, &RecordingRow::clicked, this, &RecordingsPage::nowPlayingRequested);
        m_listColumn->insertWidget(0, live);
        m_live = live;
    } else {
        static_cast<RecordingRow*>(m_live)->setLine(line);
    }
    const bool none = m_live == nullptr && !m_anyFiles;
    m_empty->setVisible(none);
    m_list->setVisible(!none);
    m_path->setVisible(!none && m_anyFiles);
}

QList<RowFrame*> RecordingsPage::rows() const
{
    QList<RowFrame*> out;
    if (m_live != nullptr) {
        out << m_live;
    }
    for (QWidget* row : m_files->rowsInSight()) {
        out << static_cast<RowFrame*>(row);
    }
    return out;
}

bool RecordingsPage::isEmpty() const
{
    return m_empty->isVisibleTo(this);
}

} // namespace radiobox::ui
