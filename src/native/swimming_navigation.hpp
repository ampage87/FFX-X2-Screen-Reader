#pragma once
#include "navigation.hpp"
namespace ffx {
namespace swimming_rva {
inline constexpr unsigned DiveEnabled=0xf0077d;
// Native 836640 stores the current swimming water surface. Swimmers rise to
// it when Dive is released (native Y grows downward).
inline constexpr unsigned WaterSurface=0xf00990;
}
bool configureSwimmingGoal(Entity&,const char* verifiedScript,unsigned localWorker,uintptr_t worker);
void refreshSwimmingGoal(Entity&);
bool swimmingGoalActive(const Entity&);
bool swimmingGoalActive(const NativeRouteTarget&);
std::wstring swimmingGoalInstruction();
}
