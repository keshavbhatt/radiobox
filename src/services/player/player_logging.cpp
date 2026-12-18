#include "services/player/player_logging.h"

namespace radiobird::services {

Q_LOGGING_CATEGORY(lcPlayer, "radiobird.player", QtInfoMsg)
Q_LOGGING_CATEGORY(lcRecorder, "radiobird.player.recorder", QtInfoMsg)
Q_LOGGING_CATEGORY(lcSound, "radiobird.player.sound", QtInfoMsg)
Q_LOGGING_CATEGORY(lcVisualizer, "radiobird.player.visualizer", QtInfoMsg)
Q_LOGGING_CATEGORY(lcTimers, "radiobird.player.timers", QtInfoMsg)

} // namespace radiobird::services
