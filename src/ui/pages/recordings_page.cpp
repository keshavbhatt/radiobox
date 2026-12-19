#include "ui/pages/recordings_page.h"

#include "tk/ui/buttons.h"
#include "tk/ui/choices.h"
#include "tk/ui/style.h"
#include "tk/ui/surfaces.h"
#include "tk/ui/text.h"
#include "ui/parts/rows.h"
#include "ui/parts/shelf.h"
#include "ui/parts/station_art.h"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QLocale>
#include <QPushButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobird::ui {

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
    , m_path(new PathLine({}, widget()))
    , m_empty(new EmptyState(u"disc-3"_s, tr("Nothing recorded yet"),
                             tr("Press Record while a station plays. Radiobird saves the sound exactly as the "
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
    const QString at = QLocale().toString(recording.finishedAt.time(), u"HH:mm"_s);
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
    if (m_files != nullptr) {
        m_files->hide();
        m_files->setParent(nullptr);
        m_files->deleteLater();
    }
    m_files = new QWidget(m_list);
    auto* column = new QVBoxLayout(m_files);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(gap::tight());
    m_listColumn->addWidget(m_files);

    const QList<model::Recording> all = m_recordings != nullptr ? m_recordings->recordings() : QList<model::Recording>();
    const QDate today = QDate::currentDate();
    for (const model::Recording& recording : all) {
        if (recording.whole == m_songs) {
            continue;
        }
        auto* row = new RecordingRow(QFileInfo(recording.path).fileName(), fileLine(recording, today),
                                     hueOf(recording.station), sizeText(recording.bytes), m_files);
        const QString path = recording.path;
        connect(row, &RecordingRow::playRequested, this, [this, path] { Q_EMIT playRequested(path); });
        connect(row, &RecordingRow::showRequested, this, [this, path] { Q_EMIT showRequested(path); });
        connect(row, &RecordingRow::removeRequested, this, [this, path] { Q_EMIT removeRequested(path); });
        column->addWidget(row);
    }
    const bool none = all.isEmpty();
    setSubtitle(none ? QString()
                     : tr("%1 · %2")
                           .arg(all.size() == 1 ? tr("1 file") : tr("%1 files").arg(all.size()),
                                sizeText(m_recordings->totalBytes())));
    m_path->setPath(m_recordings != nullptr ? m_recordings->folder() : QString());
    m_kinds->setVisible(!none);
    m_openFolder->setVisible(!none);
    m_path->setVisible(!none);
    refreshLive();
}

void RecordingsPage::refreshLive()
{
    const model::PlayingState state = m_player.state();
    const bool here = state.recording;
    const bool other = !state.recordingOther.isEmpty();
    QString name;
    QString line;
    if (here) {
        name = state.song.isEmpty() ? state.station.name : state.song.line();
        line = tr("Recording from %1 · %2").arg(state.station.name, clockText(state.recordedSeconds));
    } else if (other) {
        name = state.recordingOtherSong.isEmpty() ? state.recordingOther : state.recordingOtherSong.line();
        line = tr("Recording from %1, which is not playing · %2")
                   .arg(state.recordingOther, clockText(state.recordedSeconds));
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
    if (!here && !other) {
        drop();
    } else if (m_live == nullptr || m_live->accessibleName() != name) {
        drop();
        auto* live = new RecordingRow(name, line, m_list);
        connect(live, &RecordingRow::stopRequested, this, &RecordingsPage::stopRecordingRequested);
        connect(live, &RecordingRow::clicked, this, &RecordingsPage::nowPlayingRequested);
        m_listColumn->insertWidget(0, live);
        m_live = live;
    } else {
        static_cast<RecordingRow*>(m_live)->setLine(line);
    }
    const bool none = m_live == nullptr && (m_recordings == nullptr || m_recordings->recordings().isEmpty());
    m_empty->setVisible(none);
    m_list->setVisible(!none);
    m_path->setVisible(!none && m_recordings != nullptr && !m_recordings->recordings().isEmpty());
}

QList<RowFrame*> RecordingsPage::rows() const
{
    return m_list->findChildren<RowFrame*>();
}

bool RecordingsPage::isEmpty() const
{
    return m_empty->isVisibleTo(this);
}

} // namespace radiobird::ui
