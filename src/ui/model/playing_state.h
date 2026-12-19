#pragma once

#include "ui/model/station.h"

#include <QString>

namespace radiobox::ui::model {

/// What the playing bar shows: one value that the player hands over whole whenever any part
/// of it changes.
struct PlayingState
{
    enum class Phase
    {
        /// Nothing has been played yet (the first start): no station at all.
        Nothing,
        /// Stopped, with the last station ready to play again.
        Stopped,
        /// Asked for the stream, no sound yet.
        Connecting,
        Playing,
        /// The stream dropped and is being fetched again without a click.
        Reconnecting,
        /// The station did not answer; it waits for Try again.
        NotAnswering,
    };

    /// Why the station is NotAnswering.
    enum class Why
    {
        /// No answer in time, or the connection broke.
        NoAnswer,
        /// The station's server refused us.
        Refused,
        /// The station's address is gone.
        Gone,
        /// The address answers with no sound (a web page, an empty playlist).
        NoSound,
    };

    Phase phase = Phase::Nothing;
    Why why = Why::NoAnswer;
    /// The station playing, or the one played last. Not valid in Phase::Nothing.
    Station station;
    /// The song the station names; empty on stations that send no titles.
    Song song;

    /// Recording the station that plays. A recording follows the station: another station or
    /// Stop ends it.
    bool recording = false;
    /// The recording waits for the station's sound: its own connection starts or gets the
    /// station back.
    bool recordingWaits = false;
    /// How long the recording has run, in seconds.
    int recordedSeconds = 0;
    /// A recording that has stopped and whose last files are still being written: its station's
    /// name, empty when none.
    QString savingRecording;
    /// The song that is being written last, for Recordings; empty for one whole file.
    Song savingSong;

    /// Seconds until the sleep timer stops the sound; -1 when the timer is off.
    int sleepSecondsLeft = -1;
    /// The sleep timer's last minute: the sound fades out.
    bool sleepFading = false;
    /// The sleep timer stopped the station: said instead of "Played last" until something plays.
    bool stoppedBySleep = false;
    bool equalizerOn = false;
    bool muted = false;
    /// 0 to 100.
    int volume = 100;

    [[nodiscard]] bool hasStation() const { return phase != Phase::Nothing && station.isValid(); }
    /// Whether the sound is wanted: Stop is the button's action (connecting, playing, reconnecting).
    [[nodiscard]] bool isActive() const
    {
        return phase == Phase::Connecting || phase == Phase::Playing || phase == Phase::Reconnecting;
    }
    /// Whether the player is waiting for sound: a ring turns round the Stop button.
    [[nodiscard]] bool isWaiting() const { return phase == Phase::Connecting || phase == Phase::Reconnecting; }
};

} // namespace radiobox::ui::model
