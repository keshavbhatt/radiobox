#include "app/adapters/player_tools_adapter.h"

#include "app/adapters/choice_lists.h"
#include "app/adapters/convert.h"
#include "app/adapters/player_adapter.h"
#include "core/settings/settings.h"
#include "services/catalogue/catalogue.h"
#include "services/catalogue/catalogue_reader.h"
#include "services/player/equalizer.h"
#include "services/player/player.h"
#include "services/player/player_settings.h"
#include "services/player/visualizer.h"
#include "ui/model/sources.h"

#include <QCoreApplication>
#include <QLocale>
#include <QSet>

#include <cmath>

using namespace Qt::StringLiterals;
using Svc = radiobox::services::Player;

namespace radiobox::app {

namespace {

/// The styles Now playing names, most telling first.
constexpr int kStyles = 3;
constexpr double kHertzInKilo = 1000.0;
/// How many stations the alarm looks through to find the one it plays, for its picture.
constexpr int kKnown = 50;

/// "french,english" as "French, English".
QString languagesText(const QString& listed)
{
    QStringList names;
    for (const QString& part : listed.split(u',', Qt::SkipEmptyParts)) {
        QString name = part.trimmed();
        if (!name.isEmpty()) {
            name[0] = name.at(0).toUpper();
            names << name;
        }
    }
    return names.join(u", "_s);
}

ui::model::Station knownStation(const ui::model::Library& library, const QString& id, const QString& name)
{
    ui::model::Stations known = library.favourites();
    known << library.recentlyPlayed(kKnown);
    for (const ui::model::Station& station : std::as_const(known)) {
        if (station.id == id) {
            return station;
        }
    }
    ui::model::Station station;
    station.id = id;
    station.name = name;
    return station;
}

} // namespace

PlayerToolsAdapter::PlayerToolsAdapter(services::Player& player, PlayerAdapter& adapter,
                                       services::catalogue::Catalogue& catalogue, ui::model::Library& library,
                                       core::Settings& settings, QObject* parent)
    : ui::model::PlayerTools(parent)
    , m_player(player)
    , m_adapter(adapter)
    , m_catalogue(catalogue)
    , m_library(library)
    , m_settings(settings)
    , m_binding(std::make_unique<services::PlayerSettings>(&settings, QCoreApplication::applicationName()))
{
    // The equalizer, levelling and alarm as stored; changes go back to the settings.
    m_binding->bind(&m_player);
    m_binding->bind(&m_alarm);
    m_sleep.attach(&m_player);

    services::Equalizer* eq = m_player.equalizer();
    connect(eq, &services::Equalizer::changed, this, [this] {
        showInBar();
        Q_EMIT equalizerChanged();
    });
    connect(&m_player, &Svc::loudnessLevellingChanged, this, &PlayerToolsAdapter::equalizerChanged);
    connect(&m_sleep, &services::SleepTimer::remainingChanged, this, [this] {
        showInBar();
        Q_EMIT sleepChanged();
    });
    connect(&m_sleep, &services::SleepTimer::modeChanged, this, [this] {
        showInBar();
        Q_EMIT sleepChanged();
    });
    connect(&m_sleep, &services::SleepTimer::expired, this, [this] { m_adapter.noteStoppedBySleep(); });
    connect(&m_alarm, &services::AlarmClock::alarmChanged, this, &PlayerToolsAdapter::alarmChanged);
    connect(&m_alarm, &services::AlarmClock::nextRingChanged, this, &PlayerToolsAdapter::alarmChanged);
    connect(&m_alarm, &services::AlarmClock::ring, this, &PlayerToolsAdapter::ring);
    connect(&m_alarm, &services::AlarmClock::missed, this,
            [this](const services::Alarm& /*alarm*/, const QDateTime& when) { Q_EMIT alarmMissed(when); });
    connect(&m_player, &Svc::factsChanged, this, &PlayerToolsAdapter::factsChanged);
    connect(&m_player, &Svc::streamIndexChanged, this, &PlayerToolsAdapter::factsChanged);
    connect(&m_player, &Svc::stationChanged, this, [this] {
        readStation();
        Q_EMIT factsChanged();
    });
    showInBar();
}

PlayerToolsAdapter::~PlayerToolsAdapter()
{
    if (m_visualizer != nullptr) {
        m_visualizer->setMode(services::Visualizer::Mode::Off);
    }
}

void PlayerToolsAdapter::showInBar()
{
    m_adapter.showTools(sleepSecondsLeft(), m_player.equalizer()->isEnabled(), m_sleep.isFading());
}

// ---- equalizer ----

ui::model::EqualizerState PlayerToolsAdapter::equalizer() const
{
    const services::Equalizer* eq = m_player.equalizer();
    ui::model::EqualizerState state;
    state.on = eq->isEnabled();
    state.preset = eq->preset();
    for (int i = 0; i < ui::model::kBandCount; ++i) {
        state.bands.at(static_cast<size_t>(i)) = static_cast<int>(std::lround(eq->gain(i)));
    }
    state.presets = eq->presetNames();
    state.sameLoudness = m_player.isLoudnessLevelling();
    return state;
}

void PlayerToolsAdapter::setEqualizerOn(bool on)
{
    m_player.equalizer()->setEnabled(on);
}

void PlayerToolsAdapter::setBand(int band, int db)
{
    m_player.equalizer()->setGain(band, db);
}

void PlayerToolsAdapter::applyPreset(const QString& name)
{
    m_player.equalizer()->applyPreset(name);
}

void PlayerToolsAdapter::resetEqualizer()
{
    m_player.equalizer()->reset();
}

void PlayerToolsAdapter::setSameLoudness(bool on)
{
    m_player.setLoudnessLevelling(on);
}

// ---- sleep timer ----

int PlayerToolsAdapter::sleepSecondsLeft() const
{
    return m_sleep.isActive() ? m_sleep.remainingSeconds() : -1;
}

int PlayerToolsAdapter::sleepMinutes() const
{
    return m_settings.sleepMinutes();
}

void PlayerToolsAdapter::startSleep(int minutes)
{
    m_settings.setSleepMinutes(minutes);
    m_sleep.start(minutes);
}

void PlayerToolsAdapter::stopSleep()
{
    m_sleep.cancel();
}

// ---- alarm ----

ui::model::AlarmState PlayerToolsAdapter::alarm() const
{
    const services::Alarm& kept = m_alarm.alarm();
    ui::model::AlarmState state;
    state.enabled = kept.enabled;
    state.time = kept.time;
    state.days = kept.days;
    if (!kept.stationId.isEmpty()) {
        state.station = knownStation(m_library, kept.stationId, kept.stationName);
    }
    state.volume = kept.volume;
    state.rampUp = kept.rampUp;
    return state;
}

void PlayerToolsAdapter::setAlarm(const ui::model::AlarmState& alarm)
{
    services::Alarm kept;
    kept.enabled = alarm.enabled;
    kept.time = alarm.time;
    kept.days = alarm.days;
    kept.stationId = alarm.station.id;
    kept.stationName = alarm.station.name;
    kept.volume = alarm.volume;
    kept.rampUp = alarm.rampUp;
    m_alarm.setAlarm(kept);
}

QDateTime PlayerToolsAdapter::nextAlarm() const
{
    return m_alarm.nextRing();
}

void PlayerToolsAdapter::ring(const services::Alarm& alarm)
{
    // Through the window's player, so the bar, the history and the station's address work as
    // for a station started by hand; the volume and the slow start as AlarmClock::wake does.
    m_adapter.setVolume(alarm.volume);
    const ui::model::Station station = knownStation(m_library, alarm.stationId, alarm.stationName);
    Q_EMIT alarmRang(alarm.time, station.name.isEmpty() ? alarm.stationName : station.name, alarm.rampUp);
    if (alarm.rampUp) {
        m_adapter.playRampingUp(station, services::AlarmClock::kRampMs);
    } else {
        m_player.setFade(1.0);
        m_adapter.play(station);
    }
}

// ---- streams ----

QString PlayerToolsAdapter::streamText(const services::StreamFacts& facts, bool withRate)
{
    QStringList parts;
    if (!facts.codec.isEmpty()) {
        parts << facts.codec;
    }
    if (facts.bitrateKbps > 0) {
        parts << tr("%1 kbps").arg(facts.bitrateKbps);
    }
    QString sound;
    if (withRate && facts.sampleRateHz > 0) {
        sound = tr("%1 kHz").arg(QLocale().toString(facts.sampleRateHz / kHertzInKilo, 'g', 3));
    }
    const QString channels = facts.channels == 1 ? tr("mono") : facts.channels >= 2 ? tr("stereo") : QString();
    if (!channels.isEmpty()) {
        sound = sound.isEmpty() ? channels : sound + u' ' + channels;
    }
    if (!sound.isEmpty()) {
        parts << sound;
    }
    return parts.join(u" · "_s);
}

QString PlayerToolsAdapter::stylesText(const QString& tags, const QStringList& ownPlaces)
{
    QStringList styles;
    for (const QString& tag : tags.split(u',', Qt::SkipEmptyParts)) {
        const QString style = tag.trimmed().toLower();
        if (!style.isEmpty() && !convert::isFormatTag(style) && choice_lists::isStationStyle(style, ownPlaces) &&
            !styles.contains(style)) {
            styles << style;
        }
        if (styles.size() == kStyles) {
            break;
        }
    }
    QString text = styles.join(u", "_s);
    if (!text.isEmpty()) {
        text[0] = text.at(0).toUpper();
    }
    return text;
}

void PlayerToolsAdapter::readStation()
{
    const QString id = m_player.station().id;
    if (id == m_factsFor) {
        return;
    }
    m_factsFor = id;
    m_place.clear();
    m_language.clear();
    m_styles.clear();
    if (id.isEmpty() || !m_catalogue.isReady()) {
        return;
    }
    // One look in the saved list, by its key, when the station changes.
    if (const std::optional<services::catalogue::Station> listed = m_catalogue.reader().station(id)) {
        // The country named as everywhere else ("United States", not "The United States Of
        // America" as some listings spell it).
        const QString country = convert::countryName(listed->countryCode, listed->country);
        m_place = listed->state.isEmpty() || listed->state == listed->country || listed->state == country
                      ? country
                      : u"%1, %2"_s.arg(listed->state, country);
        m_language = languagesText(listed->language);
        m_styles = stylesText(listed->tags, {listed->state, listed->country, country});
    }
}

ui::model::StationFacts PlayerToolsAdapter::facts() const
{
    ui::model::StationFacts facts;
    const ui::model::Station station = m_adapter.state().station;
    facts.place = m_factsFor == station.id && !m_place.isEmpty() ? m_place : station.country;
    facts.language = m_factsFor == station.id ? m_language : QString();
    facts.styles = m_factsFor == station.id && !m_styles.isEmpty() ? m_styles : station.styles;
    const services::StreamFacts heard = m_player.facts();
    facts.stream = streamText(heard, true);
    if (facts.stream.isEmpty()) {
        facts.stream = station.format();
    }
    const QList<services::StationStream>& listed = m_player.station().streams;
    const int count = static_cast<int>(m_player.streams().size());
    // One stream reached two ways (its address and the playlist that leads to it) is one choice:
    // a format already offered is kept only as a fallback, not offered again.
    const auto formatOf = [&listed](int i) -> QString {
        if (i < 0 || i >= listed.size() || listed.at(i).bitrateKbps <= 0 || listed.at(i).codec.isEmpty() ||
            listed.at(i).codec.compare(u"unknown", Qt::CaseInsensitive) == 0) {
            return {};
        }
        return listed.at(i).codec.toCaseFolded() + u'/' + QString::number(listed.at(i).bitrateKbps);
    };
    QSet<QString> offered;
    if (const QString playing = formatOf(m_player.streamIndex()); count > 1 && !playing.isEmpty()) {
        offered.insert(playing);
    }
    m_choiceStreams.clear();
    for (int i = 0; i < std::max(count, 1); ++i) {
        const bool current = i == m_player.streamIndex() || count <= 1;
        if (!current) {
            const QString format = formatOf(i);
            if (!format.isEmpty() && offered.contains(format)) {
                continue;
            }
            offered.insert(format);
        }
        m_choiceStreams.append(i);
        // The stream heard says all it is; the others what the list says of them, or their place.
        QString label;
        if (current) {
            label = streamText(heard, false);
        } else if (i < listed.size()) {
            services::StreamFacts said;
            said.codec = listed.at(i).codec.compare(u"unknown", Qt::CaseInsensitive) == 0 ? QString() : listed.at(i).codec;
            said.bitrateKbps = listed.at(i).bitrateKbps;
            label = streamText(said, false);
        }
        // Before the first sound of a station listed without its format, the stream heard says
        // nothing yet: it is named by its place too, never left a blank row.
        if (label.isEmpty()) {
            label = current && !facts.stream.isEmpty() ? facts.stream : tr("Choice %1").arg(i + 1);
        }
        facts.streams << ui::model::StreamChoice{.label = label, .current = current};
    }
    return facts;
}

void PlayerToolsAdapter::chooseStream(int index)
{
    // The menu offers the choices facts() named, some streams left out.
    m_player.selectStream(m_choiceStreams.value(index, index));
}

// ---- visualizer ----

ui::model::VisualizerMode PlayerToolsAdapter::visualizerMode() const
{
    const QString mode = m_settings.visualizer();
    return mode == u"wave"     ? ui::model::VisualizerMode::Wave
           : mode == u"mirror" ? ui::model::VisualizerMode::Mirror
           : mode == u"glow"   ? ui::model::VisualizerMode::Glow
           : mode == u"ring"   ? ui::model::VisualizerMode::Ring
           : mode == u"lights" ? ui::model::VisualizerMode::Lights
           : mode == u"fade"   ? ui::model::VisualizerMode::Fade
           : mode == u"off"    ? ui::model::VisualizerMode::Off
                               : ui::model::VisualizerMode::Bars;
}

void PlayerToolsAdapter::setVisualizerMode(ui::model::VisualizerMode mode)
{
    if (mode == visualizerMode()) {
        return;
    }
    m_settings.setVisualizer(mode == ui::model::VisualizerMode::Wave     ? u"wave"_s
                             : mode == ui::model::VisualizerMode::Mirror ? u"mirror"_s
                             : mode == ui::model::VisualizerMode::Glow   ? u"glow"_s
                             : mode == ui::model::VisualizerMode::Ring   ? u"ring"_s
                             : mode == ui::model::VisualizerMode::Lights ? u"lights"_s
                             : mode == ui::model::VisualizerMode::Fade   ? u"fade"_s
                             : mode == ui::model::VisualizerMode::Off    ? u"off"_s
                                                                         : u"bars"_s);
    // The player's graph stays whatever the look: changing it would stop the sound, and
    // unread it costs little, so a look chosen while a station plays shows at once.
    Q_EMIT visualizerModeChanged();
    runVisualizer();
}

void PlayerToolsAdapter::setVisualizerRunning(bool running)
{
    if (running == m_running) {
        return;
    }
    m_running = running;
    runVisualizer();
}

void PlayerToolsAdapter::runVisualizer()
{
    const ui::model::VisualizerMode mode = visualizerMode();
    const bool wanted = m_running && mode != ui::model::VisualizerMode::Off;
    if (!wanted && m_visualizer == nullptr) {
        // Never made: nothing to stop, and nothing is made for it.
        return;
    }
    if (m_visualizer == nullptr) {
        m_visualizer = m_player.visualizer();
        connect(m_visualizer, &services::Visualizer::levelsChanged, this, &PlayerToolsAdapter::levelsChanged);
    }
    // Only which numbers come, if any: the player's graph and its sound are never touched.
    // Mirror, Glow, Lights and Fade are drawn from the spectrum, as the bars are; the ring from both.
    static_assert(ui::model::kRingWaveColumns == services::Visualizer::kWaveColumns);
    m_visualizer->setMode(!wanted                                       ? services::Visualizer::Mode::Off
                          : mode == ui::model::VisualizerMode::Wave ? services::Visualizer::Mode::Wave
                          : mode == ui::model::VisualizerMode::Ring ? services::Visualizer::Mode::Both
                                                                    : services::Visualizer::Mode::Bars);
}

} // namespace radiobox::app
