#include <cwchar>
#include "input_device.hpp"
// Port of the user's FFXII navigation/auto_walk.cpp: camera-relative input,
// same-poll manual priority, 250 ms stale mask, 600 ms interrupted field gap,
// line rejoin, octant hysteresis, bounded unstick and 15 s progress cap.
#include "auto_walk.hpp"
#include "nav_audio.hpp"
#include "settings.hpp"
#include "mod_menu.hpp"
#include "utilities.hpp"
#include "movement_keys.hpp"
#include "pedestal.hpp"
#include "field_controls.hpp"
#include "text_plan.hpp"
#include "swimming_navigation.hpp"
#include "game_bindings.hpp"
#include "controller.hpp"
#include "lightning_hold.hpp"
#include "battle_hold.hpp"
#include <atomic>
#include <cmath>
#include <algorithm>
namespace ffx {
#ifdef FFX_READER_TEST
uint64_t autoWalkClock();
#endif
namespace {
std::atomic<NavigationKeyboardAssist> keyboardAssist{nullptr};
std::atomic<NavigationControllerAssist> controllerAssist{nullptr};
std::atomic<bool> engaged{false},cancel{false};
std::atomic<unsigned> manualRevision{1};
std::atomic<unsigned> mask{0},maskEpoch{0};
std::atomic<unsigned> maskCollisionSerial{0};
std::atomic<unsigned> maskObservationRevision{0};
std::atomic<uint64_t> stamp{0};
unsigned epoch=0;
uint64_t previous=0,octantSince=0,improved=0,movingSince=0,unstickUntil=0,collisionPendingSince=0;
int octant=-1;
bool unstickRight=false;
double best=-1,bestRoute=-1;
Point last;
FieldControlsSnapshot messageGuard;
std::array<unsigned,4> scans{0xc8,0xcb,0xd0,0xcd};
unsigned diveScan=0; int diveButton=-1;
// Depth control starts within this X/Z distance of the final point; Dive is
// held while the swimmer is more than DepthTolerance above the planned depth.
constexpr double DepthApproach=45,DepthTolerance=1.5;
constexpr uint64_t DepthHoldMs=30000;
uint64_t depthHoldSince=0;
// Climbing out of the water or dropping in briefly takes player control
// right after the movement mode changes. Not a battle: resume once it returns.
uint64_t modeChangedAt=0;
constexpr uint64_t ModeChangeControlMs=4000;
bool swimmingDepthLeg(const NavLeg& leg) {
    if(leg.target.swimDepth || leg.target.butterfly || !zoneNeedsDepth(leg.target.zone) || !std::isfinite(leg.final.y)) return false;
    if(nativeInputUsesController()?diveButton<0:!diveScan) return false;
    const auto actor=playerActor();
    return actor && read<uint8_t>(actor+0x186)==2 && read<uint8_t>(address(swimming_rva::DiveEnabled));
}
std::array<unsigned,8> swimManualScans{};
constexpr unsigned octMasks[]={1,9,8,12,4,6,2,3}; // forward, left, backward, right
uint64_t nowMs() {
#ifdef FFX_READER_TEST
    return autoWalkClock();
#else
    return GetTickCount64();
#endif
}
const wchar_t* unsafeReason() {
    // Archived 86C840 reports active dialogue, as used by trial utilities.
    // Common 005E -> 871980 clears controller bit 2 and controlled actor;
    // Common 005D -> 871A50 restores them. This includes silent cutscenes.
    if(!setting(Setting::AutoWalk)) return L"setting disabled";
    if(!gameFocused()) return L"focus lost";
    if(scene || inBattle()) return L"field unavailable";
    if(modMenuActive() || utilityConsoleActive()) return L"menu opened";
    return nativeFieldControlReason();
}
bool safe() {return !unsafeReason();}
// Release movement at the validated endpoint. Face on the next native update
// so the last movement poll cannot immediately overwrite the turn.
bool arrivalReleased=false;
// Thunder Plains: a strike disables player control for the dodge or hit
// animation. Keep the route and resume once the game returns control.
constexpr uint64_t LightningPauseLimitMs=10000;
uint64_t lightningPauseSince=0;
int resumeOutcome=-2; // -2 no resume pending, -1 outcome unknown, 0 hit, 1 dodged
// Random encounters: Common 005E disables player control just before the
// battle starts. Hold the walk through the battle and its results, then
// resume to the same target once the field returns control. Physical input
// during the battle belongs to the battle and never cancels the walk.
enum BattleHold : int {NoBattleHold=0,EncounterHold,BattleHeld,ReturnHold};
std::atomic<int>& battleHold=autoWalkBattleHold;
constexpr uint64_t EncounterWaitMs=1500,ReturnWaitMs=15000;
uint64_t battleHoldSince=0,returnDeadline=0;
int lightningOutcome() {return takeLightningOutcome(GetTickCount64());}
const wchar_t* outcomeText(int outcome) {return outcome==1?L"Dodged":outcome==0?L"Hit by lightning":nullptr;}
void speak(const std::wstring& text) {
    TextPlan announcement;prepareTextPlan(announcement,"auto-walk",false);
    announcement.headline=planLiteral(announcement,text.c_str());
    commitTextPlan(announcement);
}
bool battleHeld() {return battleHold.load(std::memory_order_acquire)!=NoBattleHold;}
// Physical input that belongs to the battle or its results screen.
bool battleOwnsInput() {const auto hold=battleHold.load(std::memory_order_acquire);return hold==EncounterHold || hold==BattleHeld;}
bool lightningHold(uint64_t now) {return engaged && !cancel && epoch==generation() && lightningStrikeNear(epoch,now);}
void pauseForLightning(uint64_t now) {
    if(!lightningPauseSince) {lightningPauseSince=now;recordLog("auto walk paused for lightning");}
}
void announceStop(const wchar_t* spokenReason) {
    TextPlan announcement;prepareTextPlan(announcement,"auto-walk",false);
    announcement.headline=planConcat(announcement,planLiteral(announcement,L"Auto walk stopped: "),planLiteral(announcement,spokenReason));
    commitTextPlan(announcement);
}
void stop(const char* reason,const wchar_t* spokenReason=nullptr,bool routeFailure=false) {
    const bool was=engaged.exchange(false); mask=0; cancel=false; stamp=0;messageGuard={};arrivalReleased=false;lightningPauseSince=0;resumeOutcome=-2;battleHold=NoBattleHold;battleHoldSince=returnDeadline=0;modeChangedAt=0;
    if(was) {
        recordLog("auto walk stopped: %s",reason);
        if(spokenReason && epoch==generation() && (!routeFailure || claimNavRouteStopSpeech())) announceStop(spokenReason);
    }
}
const wchar_t* const ControlDisabled=L"player control disabled";
bool messageAllowsAssist() {
    if(!messageGuard.candidate) return true;
    const auto state=classifyFieldControls(messageGuard);
    if(state==FieldControlsClassification::Pending) return false;
    if(state==FieldControlsClassification::Blocking) {stop("dialogue",L"dialogue");return false;}
    messageGuard={};return true;
}
unsigned command() {
    if(!messageAllowsAssist() || !engaged || cancel || navRouteObservationPending.load(std::memory_order_acquire) ||
        maskEpoch!=generation() || maskCollisionSerial!=navCollisionSerial() ||
        maskObservationRevision!=navRouteObservationRevision.load(std::memory_order_acquire) || !safe() || nowMs()-stamp.load()>250) return 0;
    return mask.load();
}
void textOpened(Event& e) {
    if(engaged && battleHeld() && (scene || inBattle())) return;
    // An event that took control (talking to an NPC, a cutscene) opened its
    // message: the walk was never resumed, so stop as silently as before.
    // A story scene right after a battle stops a held walk silently too.
    if(engaged && battleHeld()) {stop("dialogue");return;}
    const auto slot=static_cast<unsigned>(e.args[0]);
    if(slot<8) {
        // Messages already copied the localized page on this same return.
        // Its worker classifies that owned packet. While pending, only synthetic
        // assistance is withheld; original/manual native input stays untouched.
        const auto window=read<uintptr_t>(address(0x14676b0)+slot*4);
        messageGuard=fieldControlsForSource(slot,read<uintptr_t>(window+0x94));
        if(messageGuard.candidate) {messageAllowsAssist();return;}
    }
    stop("dialogue",scene || inBattle()?nullptr:L"dialogue");
}
// Common 005E is also used by normal exits and authored events. Its owner
// cancels immediately and leaves the native transition/message to announce.
void controlDisabled(Event&) {
    if(lightningHold(nowMs())) {mask=0;pauseForLightning(nowMs());return;}
    if(engaged && !cancel && epoch==generation()) {
        if(battleHeld()) return;
        // Wait briefly to see whether this is a random encounter.
        mask=0;battleHold=EncounterHold;battleHoldSince=nowMs();
        recordLog("auto walk held: player control disabled, waiting for a battle");return;
    }
    stop("native player control disabled");
}
// Returns true while the walk is held for a battle (no steering this update).
bool updateBattleHold(uint64_t now) {
    const auto hold=battleHold.load(std::memory_order_acquire);
    if(hold==NoBattleHold && !inBattle()) return false;
    mask=0;previous=0;
    if(inBattle()) {
        if(hold!=BattleHeld) {battleHold=BattleHeld;recordLog("auto walk paused for battle");}
        return true;
    }
    if(hold==EncounterHold) {
        const bool modeChange=modeChangedAt && battleHoldSince>=modeChangedAt && battleHoldSince-modeChangedAt<=ModeChangeControlMs;
        if(modeChange && now-battleHoldSince>=200 && !unsafeReason()) {
            battleHold=NoBattleHold;modeChangedAt=0;
            improved=now;octant=-1;unstickUntil=0;movingSince=now;best=bestRoute=-1;last=playerPosition();collisionPendingSince=0;
            recordLog("auto walk resumed: control returned after movement mode change");
            return false;
        }
        if(now-battleHoldSince>(modeChange?ModeChangeControlMs:EncounterWaitMs)) stop("native player control disabled");
        return true;
    }
    if(hold==BattleHeld) {
        battleHold=ReturnHold;returnDeadline=now+ReturnWaitMs;
        recordLog("auto walk waiting for field control after battle");
    }
    // The results screen (scene) opens just after the battle flag clears and
    // waits for the player; the timer starts once it closes. Back on the
    // field the game holds control for a moment, and Thunder Plains
    // lightning can strike meanwhile. Wait for both.
    if(scene) {returnDeadline=now+ReturnWaitMs;return true;}
    if(!setting(Setting::AutoWalk) || modMenuActive() || utilityConsoleActive()) {stop("context after battle");return true;}
    if(lightningStrikeNear(epoch,now)) returnDeadline=std::max(returnDeadline,now+LightningPauseLimitMs);
    const auto reason=unsafeReason();
    if(reason && std::wcscmp(reason,L"focus lost")==0) returnDeadline=std::max(returnDeadline,now+ReturnWaitMs);
    if(reason || lightningStrikeNear(epoch,now)) {
        if(now>returnDeadline) stop("battle return timed out",L"the game is controlling the player");
        return true;
    }
    battleHold=NoBattleHold;lightningPauseSince=0;
    improved=now;octant=-1;unstickUntil=0;movingSince=now;best=bestRoute=-1;last=playerPosition();collisionPendingSince=0;
    if(resumeOutcome==-2) resumeOutcome=-1;
    recordLog("auto walk resumed after battle");
    return false;
}
}
void setNavigationInputAssist(NavigationKeyboardAssist keyAssist,NavigationControllerAssist padAssist) { keyboardAssist=keyAssist;controllerAssist=padAssist; }
void stopAutoWalk() {manualRevision.fetch_add(1,std::memory_order_acq_rel);if(nativeGameThread()) stop("cancelled");else {engaged=false;cancel=true;mask=0;stamp=0;}}
unsigned autoWalkInputRevision() {return manualRevision.load(std::memory_order_acquire);}
bool autoWalkActive() { return engaged && !cancel; }
void startAutoWalk() {
    stop("new route");
    NavLeg leg;
    if(!safe() || navRouteObservationPending.load(std::memory_order_acquire) || !navLeg(leg) ||
        leg.pendingObservation || leg.pendingCollision || leg.arrived || leg.target.inactive) return;
    // Ordinary octant/hysteresis steering can leave a narrow butterfly detour.
    // This timed activity retains manual movement and the verified route cues.
    if(leg.target.butterfly) { output(L"Follow the butterfly route manually",false,"auto-walk"); return; }
    diveScan=configuredActionKeyboardScan(5);
    for(unsigned i=0;i<4;++i) {
        const auto keys=configuredActionKeyboardScans(i+4);
        swimManualScans[i*2]=keys[0]; swimManualScans[i*2+1]=keys[1];
    }
    diveButton=configuredActionControllerButton(5);
    if(leg.target.swimDepth && ((nativeInputUsesController() && diveButton<0) || (!nativeInputUsesController() && !diveScan))) {
        output(L"Auto walk unavailable: Dive has no configured control",false,"auto-walk"); return;
    }
    epoch=generation(); maskEpoch=epoch; previous=0; octant=-1; best=bestRoute=-1;collisionPendingSince=0;
    const auto now=nowMs(); improved=movingSince=now; unstickUntil=0;
    last=playerPosition(); cancel=false; engaged=true;
    scans=movementKeys();
    TextPlan announcement;prepareTextPlan(announcement,"auto-walk",false);
    announcement.headline=planConcat(announcement,planLiteral(announcement,L"Auto walking to "),planLiteral(announcement,leg.target.name.data()));
    commitTextPlan(announcement);
    updateAutoWalk();
}
void updateAutoWalk() {
    // The map announcement owns transition speech, including stale dialogue guards.
    if(engaged && epoch!=generation()) {stop("map changed");return;}
    if(const auto outcome=lightningOutcome();outcome>=0) {
        recordLog("lightning outcome %s",outcome?"dodged":"hit");
        // While a walk waits on the strike, the resume line carries the outcome.
        if(engaged && (lightningPauseSince || battleHeld())) resumeOutcome=outcome;
        else if(setting(Setting::LightningAutoDodge) || setting(Setting::LightningWarning) || engaged) speak(outcomeText(outcome));
    }
    if(!messageAllowsAssist()) {mask=0;return;}
    if(!engaged) return;
    const auto now=nowMs();
    if(cancel) {stop("player input");return;}
    if(updateBattleHold(now)) return;
    if(const auto reason=unsafeReason()) {
        if(std::wcscmp(reason,ControlDisabled)==0) {
            if(lightningPauseSince || lightningHold(now)) {
                pauseForLightning(now);mask=0;previous=0;
                if(now-lightningPauseSince>LightningPauseLimitMs) stop("lightning pause timed out",L"the game is controlling the player");
                return;
            }
            stop("native player control disabled");return;
        }
        const bool explicitStop=scene || inBattle() || !setting(Setting::AutoWalk) || modMenuActive() || utilityConsoleActive();
        stop("context",explicitStop?nullptr:reason);return;
    }
    if(lightningPauseSince) {
        // The dodge moves the player sideways. Steer afresh from here, but keep
        // the stall limit: the paused time does not count as lost progress.
        improved+=now-lightningPauseSince;lightningPauseSince=0;previous=0;octant=-1;unstickUntil=0;movingSince=now;last=playerPosition();
        if(resumeOutcome==-2) resumeOutcome=-1;
        recordLog("auto walk resumed after lightning");
    }
    if(previous && now-previous>600) {stop("field update interrupted",L"game paused");return;}
    previous=now;
    const auto observationRevision=navRouteObservationRevision.load(std::memory_order_acquire);
    if(navRouteObservationPending.load(std::memory_order_acquire)) {mask=0;arrivalReleased=false;return;}
    NavLeg leg;
    if(!navLeg(leg)) { stop("route lost",L"route lost",true); return; }
    if(leg.pendingObservation) {mask=0;arrivalReleased=false;return;}
    // Withhold only synthetic input while the worker rebuilds a changed gate.
    // No wait occurs on this owner. An unavailable result stops immediately;
    // a pending result has the existing600ms field-recovery bound.
    if(leg.pendingCollision) {
        mask=0;
        if(!collisionPendingSince) collisionPendingSince=now;
        else if(now-collisionPendingSince>600) stop("collision route update unavailable",L"route blocked",true);
        return;
    }
    if(collisionPendingSince) {collisionPendingSince=0;octant=-1;unstickUntil=0;movingSince=improved=now;best=bestRoute=-1;}
    maskCollisionSerial=leg.collisionSerial;
    if(leg.target.inactive) { stop("destination inactive",L"destination inactive",true); return; }
    if(!leg.arrived && leg.epoch!=epoch) { stop("map changed"); return; }
    if(resumeOutcome!=-2) {
        const auto result=outcomeText(resumeOutcome);resumeOutcome=-2;
        speak((result?std::wstring(result)+L". ":std::wstring())+L"Resuming auto walk to "+leg.target.name.data());
    }
    const auto player=playerPosition();
    if(!std::isfinite(player.x) || !std::isfinite(player.y) || !std::isfinite(player.z)) { stop("unreadable player",L"player position unavailable"); return; }
    const double delta=distanceXZ(player,last);
    if(delta>55.65) { stop("player relocated",L"player relocated"); return; }
    if(leg.arrived) {
        const auto& target=leg.target;
        if(target.butterfly || target.swimDepth || !target.zone.valid || target.zone.crossing) {
            if(!target.butterfly && !target.swimDepth) faceNavigationTarget(target);
            stop("arrived");return;
        }
        mask=0;
        if(!arrivalReleased) {arrivalReleased=true;depthHoldSince=0;return;}
        if(swimmingDepthLeg(leg)) {
            // Buoyancy would float the swimmer out of a chest's range. Keep the
            // planned depth until the player confirms, moves, or the hold ends.
            if(!depthHoldSince) {depthHoldSince=now;faceNavigationTarget(target);recordLog("auto walk holding depth %.2f at %.2f",leg.final.y,player.y);}
            if(now-depthHoldSince<=DepthHoldMs) {mask=player.y<leg.final.y-DepthTolerance?16u:0u;stamp=now;maskObservationRevision=observationRevision;return;}
            stop("depth hold ended");return;
        }
        if(!faceNavigationTarget(target) && !target.pushControl) {stop("arrived outside the interaction zone",L"not in interaction range");return;}
        stop("arrived");return;
    }
    arrivalReleased=false;
    if(leg.target.swimDepth) {
        if(!swimmingGoalActive(leg.target) || player.y>250) { stop("swimming transition",L"swimming transition"); return; }
        const double depth=std::max(0.0,251-player.y)+distanceXZ(player,leg.final);
        if(best<0 || depth<best-1) { best=depth; improved=now; }
        else if(now-improved>=15000) { stop("no diving progress",L"no diving progress"); return; }
        last=player;
        if(distanceXZ(player,leg.goal)<=.1) {mask=16;stamp=now;maskObservationRevision=observationRevision;return;}

    }
    // Swimming to a zone that tests height (a chest, a talk sphere): the
    // route's final point carries the depth. Hold Dive while above it near the
    // end; releasing lets native buoyancy rise back toward the surface.
    bool diveDown=false,holdDepth=false;
    if(swimmingDepthLeg(leg)) {
        if(distanceXZ(player,leg.final)<=DepthApproach) {
            diveDown=player.y<leg.final.y-DepthTolerance;
            holdDepth=distanceXZ(player,leg.final)<=.75 && distanceXZ(leg.goal,leg.final)<.01;
        }
    }
    if(!leg.target.swimDepth) {
        if(delta>.1 || holdDepth) { last=player; movingSince=now; }
        const double distance=distanceXZ(player,leg.final)+(diveDown?leg.final.y-player.y:0);
        // A long way round can lead away from the destination for well over 15 s,
        // so a shorter remaining route counts as progress too.
        const double route=distanceXZ(player,leg.goal)+leg.remaining;
        if(best<0 || distance<best-1) { best=distance; improved=now; }
        else if(bestRoute<0 || route<bestRoute-1) improved=now;
        else if(now-improved>=15000) { stop("no progress",L"no progress"); return; }
        if(bestRoute<0 || route<bestRoute-1) bestRoute=route;
    }
    if(holdDepth) {mask=diveDown?16u:0u;stamp=now;maskObservationRevision=observationRevision;return;}
    if(!leg.target.swimDepth && now-movingSince>1800 && now>=unstickUntil) {
        if(leg.target.butterfly) { stop("butterfly route stalled",L"butterfly route stalled"); return; }
        refreshNavCollision();
        if(!navLeg(leg) || leg.arrived) { stop("replan unavailable",L"route blocked",true); return; }
        if(leg.pendingObservation || leg.pendingCollision) {mask=0;return;}
        unstickRight=!unstickRight; unstickUntil=now+700; movingSince=now;
        recordLog("auto walk bounded sidestep/replan at %.2f %.2f %.2f",player.x,player.y,player.z);
    }
    Point steer=leg.goal;
    const auto x=leg.goal.x-leg.start.x,z=leg.goal.z-leg.start.z,length2=x*x+z*z;
    if(length2>.001) {
        const auto t=std::clamp(((player.x-leg.start.x)*x+(player.z-leg.start.z)*z)/length2,0.0,1.0);
        Point nearest{leg.start.x+t*x,player.y,leg.start.z+t*z};
        if(distanceXZ(nearest,player)>.35) {
            const auto lead=std::min(1.0,t+2/std::sqrt(length2));
            steer={leg.start.x+lead*x,player.y,leg.start.z+lead*z};
        }
    }
    double pan=0,front=0;
    if(!relativeBearing({steer.x-player.x,0,steer.z-player.z},pan,front)) { stop("camera unavailable",L"camera unavailable"); return; }
    const auto degrees=std::atan2(pan,front)*180/3.14159265358979323846;
    int desired=(static_cast<int>(std::round(degrees/45))+8)&7;
    if(octant>=0 && desired!=octant) {
        auto difference=degrees-octant*45; while(difference>180) difference-=360; while(difference< -180) difference+=360;
        const int gap=std::abs(desired-octant);
        if(std::abs(difference)<=32.5 || ((gap==1 || gap==7) && now-octantSince<250)) desired=octant;
    }
    if(desired!=octant) { octant=desired; octantSince=now; }
    if(now<unstickUntil) desired=(desired+(unstickRight?2:6))&7;
    mask=octMasks[desired] | (leg.target.swimDepth || diveDown?16u:0u); stamp=now;
    maskObservationRevision=observationRevision;
}
void autoWalkPlayerInput(unsigned vk) {
    pedestalPlayerInput(vk);
    if(pedestalConsentVk(vk)) return;
    // Battle commands, and confirming the results, keep a held walk.
    if(engaged && battleHeld() && (battleOwnsInput() || scene || vk==VK_ESCAPE || vk==VK_RETURN)) return;
    if(vk=='W' || vk=='A' || vk=='S' || vk=='D' || vk==VK_UP || vk==VK_DOWN || vk==VK_LEFT || vk==VK_RIGHT || vk==VK_ESCAPE || vk==VK_RETURN) {
        manualRevision.fetch_add(1,std::memory_order_acq_rel);
        cancel=true; mask=0;
    }
}
void autoWalkKeyboard(uint8_t* keys) {
    pedestalKeyboardInput(keys);
    bool physical=false;
    for(unsigned scan:{0x11u,0x1eu,0x1fu,0x20u,0xc8u,0xd0u,0xcbu,0xcdu,0x1cu,0x01u})
        if((keys[scan]&0x80) && !pedestalConsentKey(scan)) physical=true;
    for(unsigned scan:scans) if((keys[scan]&0x80) && !pedestalConsentKey(scan)) physical=true;
    if(physical) manualRevision.fetch_add(1,std::memory_order_acq_rel);
    if(const auto assist=keyboardAssist.load()) assist(keys);
    if(!engaged) return;
    if(battleOwnsInput()) return;
    if(battleHeld()) {
        // Keys on the results screen belong to it. Back on the field, only
        // movement cancels the pending resume.
        if(scene) return;
        for(unsigned scan: {0x11u,0x1eu,0x1fu,0x20u,0xc8u,0xd0u,0xcbu,0xcdu}) if(keys[scan]&0x80) {cancel=true;mask=0;return;}
        for(unsigned scan:scans) if(keys[scan]&0x80) {cancel=true;mask=0;return;}
        return;
    }
    // Raw physical buffer is checked before adding configured movement bits. Held-state
    // edge tracking must retain this original buffer, never injected keys.
    for(unsigned scan: {0x11u,0x1eu,0x1fu,0x20u,0xc8u,0xd0u,0xcbu,0xcdu,0x1cu,0x01u})
        if((keys[scan]&0x80) && !pedestalConsentKey(scan)) { cancel=true; mask=0; return; }
    const auto bits=command();
    for(unsigned i=0;i<scans.size();++i) if(keys[scans[i]]&0x80) { cancel=true; mask=0; return; }
    if(mask.load()&16) for(auto scan:swimManualScans) if(scan && (keys[scan]&0x80)) { cancel=true; mask=0; return; }
    if(bits&16) {
        if(diveScan) keys[diveScan]|=0x80; else { cancel=true; mask=0; }
    }
    for(unsigned i=0;i<scans.size();++i) if(bits&(1u<<i)) keys[scans[i]]|=0x80;
}
void autoWalkController(pad::State& state) {
    const auto consent=pedestalConsentButtons();
    const bool physical=std::abs(int(state.lx))>=5000 || std::abs(int(state.ly))>=5000 ||
        std::abs(int(state.rx))>=5000 || std::abs(int(state.ry))>=5000 ||
        (state.lt>=30 && !(consent&pad::bit(pad::LT))) || (state.rt>=30 && !(consent&pad::bit(pad::RT))) || (state.held&~consent);
    if(physical) manualRevision.fetch_add(1,std::memory_order_acq_rel);
    if(const auto assist=controllerAssist.load()) assist(state);
    if(!engaged) return;
    if(battleOwnsInput()) return;
    if(battleHeld()) {
        if(scene) return;
        if(std::abs(int(state.lx))>=5000 || std::abs(int(state.ly))>=5000) {cancel=true;mask=0;}
        return;
    }
    const bool manual=std::abs(int(state.lx))>=5000 || std::abs(int(state.ly))>=5000 ||
        std::abs(int(state.rx))>=5000 || std::abs(int(state.ry))>=5000 ||
        (state.lt>=30 && !(consent&pad::bit(pad::LT))) || (state.rt>=30 && !(consent&pad::bit(pad::RT)));
    if(manual || (state.held&~consent)) { cancel=true; mask=0; return; }
    if(messageGuard.candidate && classifyFieldControls(messageGuard)==FieldControlsClassification::Pending) return;
    if(maskCollisionSerial!=navCollisionSerial()) return;
    const auto bits=command();
    if(!bits) return;
    if(bits&16) {
        if(diveButton<0) { cancel=true; mask=0; return; }
        if(diveButton==pad::LT) state.lt=255;
        else if(diveButton==pad::RT) state.rt=255;
        else state.held|=pad::bit(diveButton);
    }
    state.lx=static_cast<int16_t>((bits&8?24000:0)-(bits&2?24000:0));
    state.ly=static_cast<int16_t>((bits&1?24000:0)-(bits&4?24000:0));
}
namespace {
void movementModeBefore(Event& e) {
    e.before[0]=e.args[0]==read<uintptr_t>(address(0xf00740)) && read<uint8_t>(e.args[0]+0x185)!=e.args[1];
    e.before[1]=read<uint8_t>(e.args[0]+0x185);
}
void movementModeAfter(Event& e) {
    if(!e.before[0]) return;
    if(engaged && battleHeld()) {recordLog("movement mode changed during battle hold");return;}
    // Wading into deep water (walk 0 -> swim 2) or back out is part of an
    // ordinary route in the same map. Keep walking: retire the copied legs so
    // the route is planned again on the new walking or swimming floor.
    const unsigned from=static_cast<unsigned>(e.before[1]),to=static_cast<unsigned>(e.args[1]&0xff);
    if(engaged && !cancel && epoch==generation() && ((from==0 && to==2) || (from==2 && to==0))) {
        recordLog("auto walk continues: movement mode %u to %u",from,to);modeChangedAt=nowMs();
        navCollisionRevision.fetch_add(1,std::memory_order_acq_rel);refreshNavCollision();
        mask=0;octant=-1;unstickUntil=0;best=bestRoute=-1;improved=movingSince=nowMs();last=playerPosition();
        return;
    }
    stop("movement mode changed",L"movement mode changed"); resetNavAudio();
}
}
void installAutoWalk() {
    hook(0x42b260,movementModeBefore,movementModeAfter);
    // Inspect the installed source after the native language selection.
    // The native dialogue/control guard already blocks injection mid-call.
    hook(0x4b8980,nullptr,textOpened);
    hook(0x471980,controlDisabled,nullptr); // verified native player-control disable
}
}
