// player_probe: plays a list of real stations on the real Player and writes what happened, for
// sweeps over many stations by hand. Not a test: nothing runs it on its own. Sound goes to the
// null output unless --ao names another, at the volume given (8 by default).
//
//   player_probe --record dir --in stations.tsv [--seconds 600] [--quit-at 0]
//       records the first two stations each as a whole file and per song at once, while the
//       third (if any) plays; --quit-at quits that many seconds in, without stopping first.
//   player_probe --in stations.tsv --out results.tsv [--jobs 3] [--ao null] [--volume 8]
//                [--listen 10000] [--log dir] [--no-graph] [--vis off|bars|wave]
//
// Input: one station a line, tab separated: id, name, class, codec, bitrate, address...

#include "services/player/mpv_handle.h"
#include "services/player/player.h"
#include "services/player/recorder.h"
#include "services/player/song_artwork.h"
#include "services/player/visualizer.h"

#include "player_fake_station.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLoggingCategory>
#include <QPointer>
#include <QTextStream>
#include <QTimer>

#include <memory>

using namespace Qt::StringLiterals;
using namespace radiobird::services;

namespace {

struct Entry
{
    QString id;
    QString name;
    QString kind;
    QString codec;
    int bitrate = 0;
    QStringList urls;
};

QList<Entry> readEntries(const QString& path)
{
    QList<Entry> out;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return out;
    }
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith(u'#')) {
            continue;
        }
        const QStringList fields = line.split(u'\t');
        if (fields.size() < 6) {
            continue;
        }
        out.append(Entry{.id = fields.at(0),
                         .name = fields.at(1),
                         .kind = fields.at(2),
                         .codec = fields.at(3),
                         .bitrate = fields.at(4).toInt(),
                         .urls = fields.mid(5)});
    }
    return out;
}

QString clean(QString text)
{
    text.replace(u'\t', u' ');
    text.replace(u'\n', u' ');
    return text;
}

/// Failure reasons from the player's log, by address.
QHash<QString, QStringList>* g_reasons = nullptr;
QtMessageHandler g_previous = nullptr;

void onMessage(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    static const QString kFailed = u"stream failed: QUrl(\""_s;
    if (g_reasons != nullptr && message.startsWith(kFailed)) {
        const qsizetype end = message.indexOf(u"\")"_s, kFailed.size());
        if (end > 0) {
            (*g_reasons)[message.mid(kFailed.size(), end - kFailed.size())].append(message.mid(end + 3));
        }
    }
    if (type >= QtWarningMsg && g_previous != nullptr) {
        g_previous(type, context, message);
    }
}

class Job : public QObject
{
public:
    Job(const QCommandLineParser& args, QList<Entry>* queue, QTextStream* out, std::function<void()> done)
        : m_queue(queue)
        , m_out(out)
        , m_done(std::move(done))
        , m_listenMs(args.value(u"listen"_s).toInt())
        , m_logDir(args.value(u"log"_s))
    {
        m_player.setAudioOutput(args.value(u"ao"_s));
        m_player.setClientName(u"Radiobird"_s, u"0.1.0"_s);
        m_player.setVisualizerGraph(!args.isSet(u"no-graph"_s));
        const int volume = args.value(u"volume"_s).toInt();
        m_player.setVolume(volume);
        if (!m_player.isAvailable() || m_player.volume() != volume || volume > 8) {
            qFatal("player not available or volume not set: %d", m_player.volume());
        }
        if (args.value(u"vis"_s) == u"bars") {
            m_player.visualizer()->setMode(Visualizer::Mode::Bars);
        } else if (args.value(u"vis"_s) == u"wave") {
            m_player.visualizer()->setMode(Visualizer::Mode::Wave);
        }
        if (!m_logDir.isEmpty()) {
            m_player.mpv()->requestLog("debug");
            connect(m_player.mpv(), &MpvHandle::logMessage, this,
                    [this](const QString& level, const QString& prefix, const QString& text) {
                        if (m_log != nullptr) {
                            m_log->write(QString::number(m_clock.elapsed()).toUtf8() + ' ' + level.toUtf8() + " [" +
                                         prefix.toUtf8() + "] " + text.trimmed().toUtf8() + '\n');
                        }
                    });
        }
        m_guard.setSingleShot(true);
        connect(&m_guard, &QTimer::timeout, this, [this] { finish(u"timeout"_s); });
        m_listen.setSingleShot(true);
        connect(&m_listen, &QTimer::timeout, this, [this] { finish(u"playing"_s); });
        connect(&m_player, &Player::stateChanged, this, &Job::onState);
        connect(&m_player, &Player::firstSound, this, [this](qint64 ms) { m_firstMs = ms; });
        connect(&m_player, &Player::songChanged, this, [this](const SongInfo& song) {
            if (!song.raw.isEmpty() || !song.isEmpty()) {
                ++m_titles;
                if (m_firstTitleMs < 0) {
                    m_firstTitleMs = m_clock.elapsed();
                    m_raw = song.raw;
                    m_song = song.artist + u" | "_s + song.title;
                }
            }
        });
        connect(&m_player, &Player::streamNameChanged, this, [this](const QString& name) { m_streamName = name; });
        next();
    }

private:
    void next()
    {
        if (m_queue->isEmpty()) {
            m_done();
            return;
        }
        m_entry = m_queue->takeFirst();
        m_states.clear();
        m_firstMs = -1;
        m_firstTitleMs = -1;
        m_titles = 0;
        m_raw.clear();
        m_song.clear();
        m_streamName.clear();
        m_finished = false;
        if (!m_logDir.isEmpty()) {
            m_log = std::make_unique<QFile>(QDir(m_logDir).filePath(m_entry.id + u".log"_s));
            if (!m_log->open(QIODevice::WriteOnly)) {
                m_log.reset();
            }
        }
        Station station;
        station.id = m_entry.id;
        station.name = m_entry.name;
        for (const QString& url : std::as_const(m_entry.urls)) {
            station.streams.append(StationStream{.url = QUrl(url), .codec = m_entry.codec, .bitrateKbps = m_entry.bitrate});
        }
        m_clock.start();
        m_guard.start(50000);
        m_player.play(station);
    }

    void onState(Player::State state)
    {
        static const QHash<Player::State, QString> kShort{
            {Player::State::Idle, u"I"_s},       {Player::State::Stopped, u"S"_s},
            {Player::State::Connecting, u"C"_s}, {Player::State::Playing, u"P"_s},
            {Player::State::Reconnecting, u"R"_s}, {Player::State::NotAnswering, u"N"_s},
        };
        if (m_finished) {
            return;
        }
        m_states.append(kShort.value(state) + u'@' + QString::number(m_clock.elapsed()));
        if (state == Player::State::Playing && !m_listen.isActive()) {
            m_listen.start(m_listenMs);
        } else if (state == Player::State::NotAnswering) {
            finish(u"not_answering"_s);
        }
    }

    void finish(const QString& outcome)
    {
        if (m_finished) {
            return;
        }
        m_finished = true;
        m_guard.stop();
        m_listen.stop();
        const StreamFacts facts = m_player.facts();
        QStringList reasons;
        for (const QString& url : std::as_const(m_entry.urls)) {
            reasons += g_reasons->take(url);
        }
        for (const QUrl& url : m_player.streams()) {
            reasons += g_reasons->take(url.toString());
        }
        const QString used = m_player.currentUrl().toString();
        *m_out << m_entry.id << '\t' << clean(m_entry.name) << '\t' << m_entry.kind << '\t' << m_entry.codec << '\t'
               << m_entry.bitrate << '\t' << outcome << '\t' << m_firstMs << '\t' << m_states.join(u' ') << '\t'
               << facts.codec << '\t' << facts.bitrateKbps << '\t' << facts.sampleRateHz << '\t' << facts.channels
               << '\t' << m_player.streamIndex() << '\t' << m_titles << '\t' << m_firstTitleMs << '\t' << clean(m_raw)
               << '\t' << clean(m_song) << '\t' << clean(m_streamName) << '\t' << clean(reasons.join(u" / "_s))
               << '\t' << m_entry.urls.value(0) << '\t' << (used == m_entry.urls.value(0) ? QString() : used) << '\n';
        m_out->flush();
        qInfo().noquote() << outcome << m_firstMs << m_entry.name;
        m_player.stop();
        m_log.reset();
        QTimer::singleShot(300, this, &Job::next);
    }

    Player m_player;
    QList<Entry>* m_queue;
    QTextStream* m_out;
    std::function<void()> m_done;
    int m_listenMs;
    QString m_logDir;
    std::unique_ptr<QFile> m_log;
    QTimer m_guard;
    QTimer m_listen;
    QElapsedTimer m_clock;
    Entry m_entry;
    QStringList m_states;
    qint64 m_firstMs = -1;
    qint64 m_firstTitleMs = -1;
    int m_titles = 0;
    QString m_raw;
    QString m_song;
    QString m_streamName;
    bool m_finished = false;
};

Station stationOf(const Entry& entry)
{
    Station station;
    station.id = entry.id;
    station.name = entry.name;
    for (const QString& url : entry.urls) {
        station.streams.append(StationStream{.url = QUrl(url), .codec = entry.codec, .bitrateKbps = entry.bitrate});
    }
    return station;
}

int record(const QCommandLineParser& args, const QList<Entry>& entries)
{
    const QString folder = args.value(u"record"_s);
    QDir().mkpath(folder);
    SongArtwork artwork;
    artwork.setUserAgent("Radiobird/0.1.0 ( https://ktechpit.com )");
    artwork.setCacheFolder(QDir(folder).filePath(u".covers"_s));
    std::vector<std::unique_ptr<Recorder>> recorders;
    for (qsizetype i = 0; i < std::min<qsizetype>(2, entries.size()); ++i) {
        for (const bool perSong : {false, true}) {
            auto recorder = std::make_unique<Recorder>();
            recorder->setClientName(u"Radiobird"_s, u"0.1.0"_s);
            recorder->setArtwork(&artwork);
            RecordingOptions options;
            options.folder = QDir(folder).filePath(entries.at(i).kind + (perSong ? u"-songs"_s : u"-whole"_s));
            QDir().mkpath(options.folder);
            options.perSong = perSong;
            const QString label = options.folder;
            QObject::connect(recorder.get(), &Recorder::recordingFinished, [label](const RecordingInfo& info) {
                qInfo().noquote() << "file" << info.path << info.seconds << "s" << info.bytes << "bytes complete"
                                  << info.complete << info.artist << "-" << info.title;
            });
            QObject::connect(recorder.get(), &Recorder::failed,
                             [label](const QString& reason) { qInfo().noquote() << "failed" << label << reason; });
            QObject::connect(recorder.get(), &Recorder::stateChanged, [label](Recorder::State state) {
                qInfo().noquote() << "state" << label << state;
            });
            recorder->start(stationOf(entries.at(i)), options);
            recorders.push_back(std::move(recorder));
        }
    }
    Player player;
    player.setAudioOutput(args.value(u"ao"_s));
    player.setClientName(u"Radiobird"_s, u"0.1.0"_s);
    player.setVolume(std::min(8, args.value(u"volume"_s).toInt()));
    if (entries.size() > 2 && player.isAvailable() && player.volume() <= 8) {
        player.play(stationOf(entries.at(2)));
        QObject::connect(&player, &Player::songChanged,
                         [](const SongInfo& song) { qInfo().noquote() << "listening:" << song.display(); });
    }
    const int quitAt = args.value(u"quit-at"_s).toInt();
    if (quitAt > 0) {
        QTimer::singleShot(quitAt * 1000, qApp, [&recorders] {
            qInfo() << "quitting while recording";
            for (auto& recorder : recorders) {
                qInfo() << "closed in time:" << recorder->stopAndWait(5000);
            }
            QCoreApplication::quit();
        });
    } else {
        QTimer::singleShot(args.value(u"seconds"_s).toInt() * 1000, qApp, [&recorders, &player] {
            player.stop();
            auto left = std::make_shared<int>(int(recorders.size()));
            for (auto& recorder : recorders) {
                QObject::connect(recorder.get(), &Recorder::stopped, qApp, [left] {
                    if (--*left == 0) {
                        QCoreApplication::quit();
                    }
                });
                recorder->stop();
            }
        });
    }
    return QCoreApplication::exec();
}

} // namespace

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(u"Radiobird"_s);
    QCommandLineParser args;
    args.addOptions({
        {u"in"_s, u"Stations"_s, u"file"_s},
        {u"out"_s, u"Results"_s, u"file"_s},
        {u"jobs"_s, u"Players at once"_s, u"n"_s, u"3"_s},
        {u"ao"_s, u"Audio output"_s, u"name"_s, u"null"_s},
        {u"volume"_s, u"Volume"_s, u"n"_s, u"8"_s},
        {u"listen"_s, u"Milliseconds to listen once playing"_s, u"ms"_s, u"10000"_s},
        {u"log"_s, u"Folder for mpv's log of each station"_s, u"dir"_s},
        {u"no-graph"_s, u"Without the visualizer's graph"_s},
        {u"fake"_s, u"Play this file from a fake station on 127.0.0.1 (bytes a second: --rate)"_s, u"file"_s},
        {u"rate"_s, u"The fake station's bytes a second"_s, u"n"_s, u"4000"_s},
        {u"record"_s, u"Record into this folder"_s, u"dir"_s},
        {u"seconds"_s, u"How long to record"_s, u"n"_s, u"600"_s},
        {u"quit-at"_s, u"Quit while recording, this many seconds in"_s, u"n"_s, u"0"_s},
        {u"vis"_s, u"Visualizer numbers read: off, bars or wave"_s, u"mode"_s, u"off"_s},
    });
    args.process(app);
    QList<Entry> queue;
    FakeStation fake;
    if (args.isSet(u"fake"_s)) {
        QFile sound(args.value(u"fake"_s));
        if (!sound.open(QIODevice::ReadOnly) || !fake.listen()) {
            return 1;
        }
        const QByteArray type = args.value(u"fake"_s).endsWith(u".aac"_s) ? "audio/aac" : "audio/mpeg";
        fake.setAudio(sound.readAll(), type, args.value(u"rate"_s).toInt());
        fake.setTitle("Camille Darcy Trio - Blue Hour in Lyon");
        for (int i = 0; i < std::max(1, args.value(u"jobs"_s).toInt()); ++i) {
            queue.append(Entry{.id = u"fake"_s + QString::number(i), .name = u"Fake FM"_s, .kind = u"fake"_s,
                               .codec = {}, .bitrate = 0, .urls = {fake.url().toString()}});
        }
    } else {
        queue = readEntries(args.value(u"in"_s));
    }
    QFile outFile(args.value(u"out"_s));
    if (queue.isEmpty() || !outFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        qCritical("nothing to play or cannot write");
        return 1;
    }
    if (args.isSet(u"record"_s)) {
        return record(args, queue);
    }
    QHash<QString, QStringList> reasons;
    g_reasons = &reasons;
    QLoggingCategory::setFilterRules(u"radiobird.player.info=true"_s);
    g_previous = qInstallMessageHandler(onMessage);
    QTextStream out(&outFile);
    out << "id\tname\tclass\tdir_codec\tdir_kbps\toutcome\tfirst_sound_ms\tstates\tcodec\tkbps\thz\tch\tstream\ttitles"
           "\tfirst_title_ms\traw_title\tartist_title\ticy_name\treasons\turl\tplayed_url\n";
    int running = std::max(1, args.value(u"jobs"_s).toInt());
    std::vector<std::unique_ptr<Job>> jobs;
    const int count = running;
    for (int i = 0; i < count; ++i) {
        jobs.push_back(std::make_unique<Job>(args, &queue, &out, [&running] {
            if (--running == 0) {
                QTimer::singleShot(500, qApp, &QCoreApplication::quit);
            }
        }));
    }
    return QCoreApplication::exec();
}
