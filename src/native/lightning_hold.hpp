#pragma once
#include <atomic>
#include <cstdint>
// Thunder Plains strike timing shared by navigation and Auto walk.
// Header-only so fixtures that do not link lightning.cpp never see a strike.
namespace ffx::lightning_hold {
inline std::atomic<uint64_t> lastQuery{0};
inline std::atomic<unsigned> lastEpoch{0};
inline std::atomic<bool> strikeOpen{false},strikePressed{false},strikeFailed{false};
// The strike script briefly drops interaction targets and then disables
// player control for the dodge or hit animation. Hold for this long after
// the last native strike query, and slightly before it for scans captured
// just before the flash.
inline constexpr uint64_t HoldAfterMs=2500,HoldBeforeMs=1000;
}
namespace ffx {
// Game thread: a native strike query ran at `now` (GetTickCount64) in map generation `epoch`.
inline void noteLightningStrike(unsigned epoch,uint64_t now) {
    lightning_hold::lastEpoch.store(epoch,std::memory_order_relaxed);
    lightning_hold::lastQuery.store(now,std::memory_order_release);
}
// Game thread: one native dodge-window query. `fresh` starts a new strike;
// `presses` is the native press count (one press dodges, more fail).
inline void noteLightningWindow(bool fresh,unsigned presses,bool injected) {
    using namespace lightning_hold;
    if(fresh) {strikePressed.store(false,std::memory_order_relaxed);strikeFailed.store(false,std::memory_order_relaxed);}
    if(presses==1 || injected) strikePressed.store(true,std::memory_order_relaxed);
    if(presses>1) strikeFailed.store(true,std::memory_order_relaxed);
    strikeOpen.store(true,std::memory_order_release);
}
inline void clearLightningStrike() {lightning_hold::strikeOpen.store(false,std::memory_order_relaxed);lightning_hold::lastQuery.store(0,std::memory_order_release);}
// The native window stops querying once the strike resolves. Returns -1 while
// no strike has finished, else 1 for a dodge and 0 for a hit.
inline int takeLightningOutcome(uint64_t now) {
    using namespace lightning_hold;
    const auto last=lastQuery.load(std::memory_order_acquire);
    if(!strikeOpen.load(std::memory_order_acquire) || !last || now<last+700 || !strikeOpen.exchange(false,std::memory_order_acq_rel)) return -1;
    return strikePressed.load(std::memory_order_relaxed) && !strikeFailed.load(std::memory_order_relaxed)?1:0;
}
// Whether a strike in map generation `epoch` was active near time `at`.
inline bool lightningStrikeNear(unsigned epoch,uint64_t at) {
    const auto last=lightning_hold::lastQuery.load(std::memory_order_acquire);
    if(!last || lightning_hold::lastEpoch.load(std::memory_order_relaxed)!=epoch) return false;
    return last+lightning_hold::HoldAfterMs>=at && last<=at+lightning_hold::HoldBeforeMs;
}
}
