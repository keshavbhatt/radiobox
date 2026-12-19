#pragma once

#include <QStringView>

#include <array>

/// Every settings key, once. Defaults are in the table in settings.cpp.
namespace radiobird::core::keys {

inline constexpr QStringView kTheme = u"appearance/theme";
inline constexpr QStringView kShowOtherApps = u"appearance/showOtherApps";
inline constexpr QStringView kVolume = u"player/volume";
inline constexpr QStringView kWhatsNewSeen = u"app/whatsNewSeen";
inline constexpr QStringView kMuted = u"player/muted";
inline constexpr QStringView kBuffer = u"player/buffer";
inline constexpr QStringView kFadeBetweenStations = u"player/fadeBetweenStations";
inline constexpr QStringView kPreferLightStream = u"player/preferLightStream";
inline constexpr QStringView kAudioDevice = u"player/audioDevice";
inline constexpr QStringView kLoudnessLevelling = u"sound/loudnessLevelling";
inline constexpr QStringView kEqualizer = u"sound/equalizer";
inline constexpr QStringView kVisualizer = u"sound/visualizer";
inline constexpr QStringView kSleepMinutes = u"player/sleepMinutes";
inline constexpr QStringView kRecordingFolder = u"recording/folder";
inline constexpr QStringView kRecordingPerSong = u"recording/perSong";
inline constexpr QStringView kRecordingNamePattern = u"recording/namePattern";
inline constexpr QStringView kRecordingKeepMargin = u"recording/keepMargin";
inline constexpr QStringView kRecordingSkipIncomplete = u"recording/skipIncomplete";
inline constexpr QStringView kAlarm = u"desk/alarm";
inline constexpr QStringView kPlayLastStation = u"playback/playLastStation";
inline constexpr QStringView kSongCovers = u"stations/songCovers";
inline constexpr QStringView kFavouritesView = u"library/favouritesView";

inline constexpr std::array kAll{kTheme,
                                 kShowOtherApps,
                                 kVolume,
                                 kWhatsNewSeen,
                                 kMuted,
                                 kBuffer,
                                 kFadeBetweenStations,
                                 kPreferLightStream,
                                 kAudioDevice,
                                 kLoudnessLevelling,
                                 kEqualizer,
                                 kVisualizer,
                                 kSleepMinutes,
                                 kRecordingFolder,
                                 kRecordingPerSong,
                                 kRecordingNamePattern,
                                 kRecordingKeepMargin,
                                 kRecordingSkipIncomplete,
                                 kAlarm,
                                 kPlayLastStation,
                                 kSongCovers,
                                 kFavouritesView};

} // namespace radiobird::core::keys
