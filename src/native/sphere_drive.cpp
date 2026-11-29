// Sphere Grid auto-advance driver. Game thread only, from the A57520 (grid
// input fill) return. Every press is one frame of Confirm/Up/Down ORed into the
// grid's own held/pressed/repeat words, so the game runs its normal checks,
// costs and speech hooks. Each stage waits for the exact native state it needs
// (mode callback, sub-menu slot and callback, row, cursor node) and gives up
// after a timeout, backing out to the plain grid.
//
// Flow mapped in the simulator 2026-11-29:
//   Use:  Browse, Confirm -> slot 7 (656330) row 1 "Use", Confirm -> slot 8
//         (6560D0) sphere list, rows skip unavailable entries -> Confirm ->
//         Use mode (6452D0), cursor on a target -> Confirm activates (648910),
//         back to Browse.
//   Move: Browse, Confirm -> slot 7 row 0 "Move", Confirm -> Move mode (644EF0),
//         select target -> Confirm -> 648C80 preview, slot 11 (656160) "Move to
//         this location?" row 0 Yes -> Confirm -> Browse, pawn on target.
#include "sphere_drive.hpp"
#include "sphere_grid.hpp"
#include "sphere_owned.hpp"
#include "speech_backends.hpp"
#include "events.hpp"
#include "nonblocking_snapshots.hpp"
#include <atomic>
namespace ffx {
namespace {
constexpr unsigned Confirm=0x20,Cancel=0x40,Up=0x1000,Down=0x4000;
constexpr unsigned Cooldown=8,Settle=14,Timeout=420,LongTimeout=1200;
enum class Stage {Idle,UseOpen,UseMenu,UseList,UseTarget,UseSettle,UseDone,MoveOpen,MoveMenu,MoveMode,MoveSettle,MovePrompt,MoveDone,Pause,Backout};
async::TryCaptureQueue<SphereDriveJob,2> jobs;
std::atomic<bool> busy{false},driving{false},cancelling{false};
// Game thread owns the rest.
SphereDriveJob job;
Stage stage=Stage::Idle;
unsigned frames=0,cooldown=0,backouts=0,selecting=0;
unsigned pendingPress=0;
unsigned long long pauseUntil=0;
uintptr_t engine() {return read<uintptr_t>(address(0x1f05834));}
uintptr_t pool() {return read<uintptr_t>(address(0x1686108));}
uintptr_t mode(uintptr_t grid) {return read<uintptr_t>(grid+0x115a8);}
bool isMode(uintptr_t grid,unsigned rva) {return mode(grid)==address(rva);}
int slot() {const auto p=pool();return p?read<int16_t>(p+0x2700,-1):-1;}
bool menu(int expected,unsigned callback) {
    const auto p=pool();
    return p && read<int16_t>(p+0x2700,-1)==expected && read<uintptr_t>(p+0x2704)==address(callback) &&
        read<uint8_t>(p+expected*0x340+0x23)==1;
}
int row(int s) {return read<int16_t>(pool()+s*0x340+0x18,-1);}
int rows(int s) {return read<int16_t>(pool()+s*0x340+0x1e);}
int pawn(uintptr_t grid) {return read<int16_t>(grid+0x110cc+job.character*0x50,-1);}
int cursor(uintptr_t grid) {return read<int16_t>(grid+0x112fc,-1);}
bool activated(uintptr_t grid,int node) {return (read<uint8_t>(grid+0x808+node*0x28+0x21)&(1u<<job.character))!=0;}
bool browseIdle(uintptr_t grid) {return isMode(grid,0x645010) && slot()<0 && !read<uintptr_t>(grid+0x115b0);}
void go(Stage next) {stage=next;frames=0;selecting=0;}
void press(unsigned bits) {pendingPress=bits;cooldown=Cooldown;}
void finish() {
    stage=Stage::Idle;driving=false;
    if(job.run && !cancelling.load()) {stage=Stage::Pause;frames=0;pauseUntil=GetTickCount64()+400;return;}
    busy=false;
}
void fail(const wchar_t* why) {
    output(std::wstring(L"Auto-advance stopped. ")+why,true,"sphere-advance");
    job.run=false;backouts=0;go(Stage::Backout);
}
void select(int node) {
    NativeAction action;action.epoch=generation();action.data(node);
    action.prepare=[](NativeAction& self) {
        const auto grid=engine();const int target=self.data<int>();
        if(!grid || target<0 || target>=read<int16_t>(grid+2) || slot()>=0) return false;
        if(!isMode(grid,0x644ef0) && !isMode(grid,0x6452d0)) return false;
        return (read<uint8_t>(grid+0x808+target*0x28+0x22)&1)!=0; // native Move/Use target flag
    };
    action.invoke=[](NativeAction& self) {
        using Select=void(__cdecl*)(int,float);
        reinterpret_cast<Select>(address(0x648d20))(self.data<int>(),0.5f);
    };
    action.complete=[](bool success) {if(!success) selecting=2;};
    selecting=deferNativeAction(action)?1:2;
}
void step(uintptr_t grid) {
    ++frames;
    if(cooldown) {--cooldown;return;}
    if(cancelling.load() && stage!=Stage::Backout && stage!=Stage::Pause) {job.run=false;backouts=0;go(Stage::Backout);}
    switch(stage) {
    case Stage::Idle:return;
    case Stage::UseOpen:case Stage::MoveOpen:
        if(browseIdle(grid)) {press(Confirm);go(stage==Stage::UseOpen?Stage::UseMenu:Stage::MoveMenu);}
        break;
    case Stage::UseMenu:case Stage::MoveMenu: {
        if(!menu(7,0x656330)) break;
        const int want=stage==Stage::UseMenu?1:0;
        if(row(7)!=want) {press(row(7)<want?Down:Up);break;}
        press(Confirm);go(stage==Stage::UseMenu?Stage::UseList:Stage::MoveMode);
        break;
    }
    case Stage::UseList: {
        if(!menu(8,0x6560d0)) break;
        const auto base=pool()+8*0x340+0x40;const int count=rows(8);int found=-1;
        for(int i=0;i<count && i<64;++i) if(read<uint16_t>(base+i*12+8)==job.sphere) {found=i;break;}
        if(found<0) {fail((recordName(0x390a40,job.sphere)+L" is not in the list.").c_str());break;}
        if(read<uint8_t>(base+found*12+4)) {fail((recordName(0x390a40,job.sphere)+L" cannot be used here.").c_str());break;}
        const int at=row(8);
        if(at!=found) {press(at<found?Down:Up);if(frames>Timeout/2) fail(L"The sphere list did not move.");break;}
        press(Confirm);go(Stage::UseTarget);
        break;
    }
    case Stage::UseTarget:
        if(!isMode(grid,0x6452d0) || slot()>=0) break;
        if(cursor(grid)==job.useNode) {go(Stage::UseSettle);break;}
        if(!selecting) select(job.useNode);
        if(selecting==2) {fail(L"That node cannot take the sphere.");break;}
        if(cursor(grid)==job.useNode) go(Stage::UseSettle);
        break;
    case Stage::UseSettle:
        if(cursor(grid)!=job.useNode) {go(Stage::UseTarget);break;}
        if(frames<Settle) break;
        press(Confirm);go(Stage::UseDone);
        break;
    case Stage::UseDone:
        if(activated(grid,job.useNode) && browseIdle(grid)) {
            if(job.moveTo>=0) go(Stage::MoveOpen);else finish();
        }
        break;
    case Stage::MoveMode:
        if(!isMode(grid,0x644ef0) || slot()>=0) break;
        if(cursor(grid)==job.moveTo && frames>Settle) {go(Stage::MoveSettle);break;}
        if(!selecting) select(job.moveTo);
        if(selecting==2) {fail(L"That node cannot be reached with the Sphere Levels you have.");break;}
        if(cursor(grid)==job.moveTo) go(Stage::MoveSettle);
        break;
    case Stage::MoveSettle:
        if(cursor(grid)!=job.moveTo) {go(Stage::MoveMode);break;}
        if(frames<Settle) break;
        press(Confirm);go(Stage::MovePrompt);
        break;
    case Stage::MovePrompt:
        if(!menu(11,0x656160)) {if(frames>LongTimeout) fail(L"The move was not offered.");return;}
        if(row(11)!=0) {press(Up);break;}
        press(Confirm);go(Stage::MoveDone);
        break;
    case Stage::MoveDone:
        if(pawn(grid)==job.moveTo && browseIdle(grid)) finish();
        else if(frames>LongTimeout) fail(L"The move did not finish.");
        return;
    case Stage::Pause:
        if(cancelling.load()) {stage=Stage::Idle;busy=false;cancelling=false;output(L"Auto-advance stopped.",true,"sphere-advance");return;}
#ifndef FFX_READER_TEST
        if(!speechProbablyFinished()) return;
#endif
        if(GetTickCount64()<pauseUntil || !browseIdle(grid)) return;
        stage=Stage::Idle;busy=false;
        // Plans the next step from a fresh capture; key 2 marks a continuation.
        if(!queueSphereWork(SphereWork::Advance,true,2)) output(L"Auto-advance stopped. Sphere Grid preparation is busy.",true,"sphere-advance");
        return;
    case Stage::Backout:
        // Back out of whatever native menu the failed step left open. Cancel on
        // the plain grid would offer to leave the Sphere Grid, so stop there.
        if(browseIdle(grid) || backouts>=8) {stage=Stage::Idle;driving=false;busy=false;cancelling=false;return;}
        ++backouts;press(Cancel);return;
    }
    if(stage!=Stage::Idle && stage!=Stage::Pause && stage!=Stage::Backout && frames>Timeout) fail(L"The grid did not respond.");
}
void tick(Event& e) {
    const auto grid=engine();
    if(!grid || e.args[1]!=grid+0x1166c) return;
    if(stage==Stage::Idle) {
        if(!jobs.tryPop(job)) return;
        cancelling=false;
        if(job.epoch!=generation() || read<uint8_t>(grid+0x115bc,255)!=job.character || pawn(grid)!=job.at || !browseIdle(grid)) {
            busy=false;output(L"Auto-advance: the grid changed. Press F again.",true,"sphere-advance");return;
        }
        driving=true;selecting=0;cooldown=0;
        go(job.useNode>=0?Stage::UseOpen:Stage::MoveOpen);
    }
    if(!sphereGridOpen() || read<uint8_t>(grid+0x115bc,255)!=job.character || job.epoch!=generation()) {
        stage=Stage::Idle;driving=false;busy=false;cancelling=false;return;
    }
    // Any real grid button the player holds takes over: stop and back out.
    if(stage!=Stage::Backout && stage!=Stage::Pause && read<uint16_t>(e.args[1])) {
        output(L"Auto-advance stopped.",true,"sphere-advance");job.run=false;backouts=0;go(Stage::Backout);cooldown=Cooldown;
    }
    if(stage==Stage::Pause && read<uint16_t>(e.args[1])) cancelling=true;
    step(grid);
    if(pendingPress) {
        const auto s=e.args[1];const auto bits=static_cast<uint16_t>(pendingPress);pendingPress=0;
        // A real press sets all five words (held, pressed, previous, and both
        // repeat words); row menus read the second repeat word (+8).
        for(unsigned offset=0;offset<=8;offset+=2) write<uint16_t>(s+offset,static_cast<uint16_t>(read<uint16_t>(s+offset)|bits));
    }
}
}
bool sphereDriveStart(const SphereDriveJob& value) {
    bool expected=false;
    if(!busy.compare_exchange_strong(expected,true)) return false;
    if(!jobs.tryPush(value)) {busy=false;return false;}
    return true;
}
bool sphereDriveBusy() {return busy.load();}
bool sphereDriving() {return driving.load();}
bool sphereGridIdle() {const auto grid=engine();return grid && browseIdle(grid);}
void sphereDriveCancel() {if(busy.load()) cancelling=true;}
void installSphereDrive() {hook(0x657520,nullptr,tick);}
}
