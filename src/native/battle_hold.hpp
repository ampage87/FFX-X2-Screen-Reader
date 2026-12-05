#pragma once
#include <atomic>
// Auto walk held through a random battle until the field returns control
// (0 none). Header-only so navigation and fixtures can read it without
// linking auto_walk.cpp.
namespace ffx {
inline std::atomic<int> autoWalkBattleHold{0};
inline bool autoWalkHeldForBattle() {return autoWalkBattleHold.load(std::memory_order_acquire)!=0;}
}
