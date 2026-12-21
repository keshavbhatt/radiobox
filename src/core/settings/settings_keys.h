#pragma once

#include <QStringView>

#include <array>

/// Every settings key, once. Defaults are in the table in settings.cpp.
namespace radiobox::core::keys {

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
inline constexpr QStringView kHistoryView = u"library/historyView";
inline constexpr QStringView kStartVolume = u"playback/startVolume";
inline constexpr QStringView kDailyUpdate = u"stations/dailyUpdate";
inline constexpr QStringView kHomeCountry = u"stations/homeCountry";
inline constexpr QStringView kHideDead = u"stations/hideDead";
inline constexpr QStringView kOnePerStation = u"stations/onePerStation";
inline constexpr QStringView kSearchOnline = u"stations/searchOnline";
inline constexpr QStringView kReportPlays = u"stations/reportPlays";
inline constexpr QStringView kKeepSongsDays = u"history/keepSongsDays";
inline constexpr QStringView kCloseToTray = u"desk/closeToTray";
inline constexpr QStringView kCloseNoteOff = u"desk/closeNoteOff";
inline constexpr QStringView kStartWithComputer = u"desk/startWithComputer";
inline constexpr QStringView kStartInTray = u"desk/startInTray";
inline constexpr QStringView kNotifySong = u"desk/notifySong";
inline constexpr QStringView kNotifyRecording = u"desk/notifyRecording";
inline constexpr QStringView kWelcomeDone = u"app/welcomeDone";
inline constexpr QStringView kTastes = u"home/tastes";
inline constexpr QStringView kTextSize = u"appearance/textSize";
inline constexpr QStringView kAccent = u"appearance/accent";
inline constexpr QStringView kCoverColours = u"appearance/coverColours";
inline constexpr QStringView kCoverAccent = u"appearance/coverAccent";
inline constexpr QStringView kWindowGeometry = u"window/geometry";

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
                                 kFavouritesView,
                                 kHistoryView,
                                 kStartVolume,
                                 kDailyUpdate,
                                 kHomeCountry,
                                 kHideDead,
                                 kOnePerStation,
                                 kSearchOnline,
                                 kReportPlays,
                                 kKeepSongsDays,
                                 kCloseToTray,
                                 kCloseNoteOff,
                                 kStartWithComputer,
                                 kStartInTray,
                                 kNotifySong,
                                 kNotifyRecording,
                                 kWelcomeDone,
                                 kTastes,
                                 kTextSize,
                                 kAccent,
                                 kCoverColours,
                                 kCoverAccent,
                                 kWindowGeometry};

} // namespace radiobox::core::keys
