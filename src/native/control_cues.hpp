#pragma once
namespace ffx {
// Rising/falling sounds when the game gives or takes field control. See control_cues.cpp.
void startControlCues(); // Bootstrap worker: starts the playback worker.
void updateControlCues(); // Native field input owner, once per update.
}
