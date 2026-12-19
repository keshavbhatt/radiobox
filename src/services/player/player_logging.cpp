#include "services/player/player_logging.h"

namespace radiobox::services {

Q_LOGGING_CATEGORY(lcPlayer, "radiobox.player", QtInfoMsg)
Q_LOGGING_CATEGORY(lcRecorder, "radiobox.player.recorder", QtInfoMsg)
Q_LOGGING_CATEGORY(lcSound, "radiobox.player.sound", QtInfoMsg)
Q_LOGGING_CATEGORY(lcVisualizer, "radiobox.player.visualizer", QtInfoMsg)
Q_LOGGING_CATEGORY(lcTimers, "radiobox.player.timers", QtInfoMsg)

} // namespace radiobox::services
