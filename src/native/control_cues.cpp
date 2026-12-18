// Control sounds: a rising sound when the game hands field control back so the
// player can move, a falling sound when a cutscene, scripted moment or
// conversation takes it away. Same sounds, playback and timing as the user's
// Silent Hill 2 mod (control.cpp): PlaySound from memory, a change must hold
// 400 ms (lost) or 300 ms (gained) before it counts.
//
// Field control is the native fact auto walk already guards on: Common 005E
// (871980) clears controller bit 2 and the controlled actor, Common 005D
// (871A50) restores them. Battles, the battle results screen, menus and map
// exits play nothing; once the falling sound has played, the rising one
// always follows. After a battle or a map change the game keeps control for
// a moment; if that lasts long enough to be a scene, the rising sound still
// marks the moment the player can move.
#include "control_cues.hpp"
#include "settings.hpp"
#include "events.hpp"
#include "utilities.hpp"
#include "mod_menu.hpp"
#include "runtime.hpp"
#include <windows.h>
#include <mmsystem.h>
#include <atomic>
#pragma comment(lib,"winmm.lib")
namespace ffx {
namespace {
constexpr uint64_t LostHoldMs=400,GainHoldMs=300;
// After a battle or a map change: control held longer than this was a scene.
constexpr uint64_t ArrivalSceneMs=2500;
enum class Cue : int {None=0,Gained,Lost};
enum class State {Free,Held,Arriving};
State state=State::Arriving;
bool pending=false;
uint64_t pendingSince=0,arrivingSince=0;
unsigned epoch=0;
bool excludedBefore=true;
std::atomic<int> queued{0};
std::atomic<HANDLE> wake{nullptr};
const void* sounds[3]{};
bool fieldHeld() {
    const auto controller=read<uintptr_t>(address(0xf26ae8));
    return !controller || !(read<uint8_t>(controller)&2) || !read<uintptr_t>(address(0xf00740));
}
DWORD WINAPI player(void*) {
    HMODULE module=nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&player),&module);
    for(const int id:{205,206}) {
        const auto resource=FindResourceW(module,MAKEINTRESOURCEW(id),MAKEINTRESOURCEW(10));
        const auto handle=resource?LoadResource(module,resource):nullptr;
        sounds[id==205?1:2]=handle?LockResource(handle):nullptr;
    }
    if(!sounds[1] || !sounds[2]) recordLog("[CTRL] embedded control sounds missing");
    for(;;) {
        WaitForSingleObject(wake.load(),INFINITE);
        const auto cue=queued.exchange(0);
        if(cue>0 && cue<3 && sounds[cue] && setting(Setting::ControlSounds))
            PlaySoundW(static_cast<LPCWSTR>(sounds[cue]),nullptr,SND_MEMORY|SND_ASYNC|SND_NODEFAULT);
    }
}
void play(Cue cue,const char* why) {
    recordLog("[CTRL] %s (%s)",cue==Cue::Gained?"control gained":"control lost",why);
    if(!setting(Setting::ControlSounds)) return;
    const auto event=wake.load();
    if(!event) return;
    queued=static_cast<int>(cue);
    SetEvent(event);
}
}
void startControlCues() {
    if(wake.load()) return;
    const auto event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    if(!event) return;
    HMODULE pin=nullptr;
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&player),&pin)) {CloseHandle(event);return;}
    wake=event;
    const auto thread=CreateThread(nullptr,0,player,nullptr,0,nullptr);
    if(thread) CloseHandle(thread);else {wake=nullptr;CloseHandle(event);recordLog("[CTRL] control sound worker unavailable error=%lu",GetLastError());}
}
void updateControlCues() {
    if(!nativeGameThread()) return;
    const auto now=GetTickCount64();
    // Battles and their results own their own transitions; a map change starts
    // over. Neither ever plays the falling sound.
    const bool excluded=inBattle() || scene!=0 || modMenuActive() || utilityConsoleActive();
    // Once the falling sound has played, the rising one always follows when
    // control returns, even across a map change or a battle.
    if(epoch!=generation()) {epoch=generation();if(state!=State::Held) state=State::Arriving;arrivingSince=now;pending=false;}
    if(excluded) {
        if(!excludedBefore && inBattle()) recordLog("[CTRL] battle");
        if(inBattle() && state==State::Free) state=State::Arriving;
        arrivingSince=now;pending=false;excludedBefore=true;return;
    }
    excludedBefore=false;
    const bool held=fieldHeld();
    if(state==State::Arriving) {
        if(held) {
            pending=false;
            if(now-arrivingSince>=ArrivalSceneMs) {state=State::Held;recordLog("[CTRL] held after arrival");}
            return;
        }
        if(!pending) {pending=true;pendingSince=now;return;}
        if(now-pendingSince>=GainHoldMs) {state=State::Free;pending=false;recordLog("[CTRL] free after arrival");}
        return;
    }
    const bool change=state==State::Free?held:!held;
    if(!change) {pending=false;return;}
    if(!pending) {pending=true;pendingSince=now;return;}
    if(now-pendingSince<(state==State::Free?LostHoldMs:GainHoldMs)) return;
    pending=false;
    if(state==State::Free) {state=State::Held;play(Cue::Lost,"script");}
    else {state=State::Free;play(Cue::Gained,"script");}
}
}
