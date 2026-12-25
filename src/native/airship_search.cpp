// Handles displayed free-search coordinate snapshots and default-Off six-region movement/Confirm assist, not the missing image destination list. See Docs/features/index.md and Docs/dylan_reports_20261018.md.
#include "airship_search.hpp"
#include "airship_destinations.hpp"
#include "airship_map.hpp"
#include "events.hpp"
#include "nonblocking_snapshots.hpp"
#include "settings.hpp"
#include "mod_menu.hpp"
#include "auto_walk.hpp"
#include "input_device.hpp"
#include "game_bindings.hpp"
#include <atomic>
#include <array>
#include <cmath>
#include <cwchar>
#include <algorithm>
namespace ffx {
namespace {
constexpr unsigned CodeLength=24785,CodeHash=0xde956a03;
struct Identity { unsigned epoch=0;uintptr_t token=0;std::array<uint8_t,CodeLength> code{}; };
struct Frame {
    unsigned epoch=0;uintptr_t token=0;uint64_t stamp=0;
    float x=0,y=0,z=0,forwardX=0,forwardZ=0;
    unsigned serial=0,still=0; // capture number; consecutive captures at rest
    unsigned found=0;          // destinations already on the native list
    bool search=false,controlled=false,focused=false;
    std::array<unsigned,4> movement{};unsigned confirmScan=0;int confirmButton=-1;
};
struct Verified { unsigned epoch=0;uintptr_t token=0; };
struct Input { unsigned epoch=0,request=0,mask=0;uintptr_t token=0;uint64_t stamp=0;bool confirm=false;unsigned burst=0,polls=0; };
async::TryCaptureQueue<Identity,4> identities;
async::AtomicSnapshot<Frame> frames;
async::AtomicSnapshot<Verified> verified;
async::AtomicSnapshot<Input> input;
std::atomic<unsigned> request{1};
async::TryCaptureQueue<unsigned,32> readRequests;
std::atomic<int> destination{-1};
std::atomic<bool> startRequested{false};
// The key or button that chose the destination is still physically down when
// the search begins. Input is judged only after everything has been released.
std::atomic<bool> awaitingRelease{false};
HANDLE wake=nullptr;
unsigned sentEpoch=0;uintptr_t sentToken=0; // native owner only
unsigned heldBurst=0,heldPolls=0; // native input owner only
std::atomic<unsigned> finishedBurst{0};
constexpr float targets[6][2]={{14.3147459f,-59.843399f},{72.0362701f,-36.3792343f},
    {30.5800018f,-74.6152496f},{35.0868149f,-57.518692f},{41.4966354f,-58.689209f},{14.2042418f,-42.8997765f}};
// Measured on the native cursor: it moves one Step on its first tick, gains
// Gain per held tick up to Top, and after release coasts while losing Gain per
// tick. From Top it travels another 6.4 units, wider than any destination, so
// a search that releases only on arrival circles its target.
constexpr double Step=.4755,Gain=.2378,Top=1.902;
double travel(unsigned ticks) {
    double sum=0,speed=0;
    for(unsigned i=0;i<ticks;++i) sum+=speed=std::min(i?speed+Gain:Step,Top);
    for(speed-=Gain;speed>Step-.01;speed-=Gain) sum+=speed;
    return sum;
}
// Hold one direction for a counted number of native input polls, let the
// cursor come to rest, then measure again. The game moves only once a key has
// been down on two consecutive polls, so n polls give n-1 ticks and a single
// poll does nothing at normal speed. Bursts are planned short of the target
// and shrink to single steps, so late input only costs another burst.
struct Steering {
    int axis=0;                 // 0 side, 1 front
    unsigned mask=0,burst=0,polls=0,settle=0,late=2,shortest=2,misses=0;
    double from=0;bool measured=false;
    // Distances are signed along camera right and camera forward.
    void next(const Frame& f,const double (&distance)[2],unsigned finished,Input& command) {
        constexpr double Close=.3;
        if(mask) {
            if(finished!=burst) {command.mask=mask;command.burst=burst;command.polls=polls;return;}
            mask=0;settle=f.serial+5;return;
        }
        if(static_cast<int>(f.serial-settle)<0 || f.still<3) return;
        if(measured) {
            measured=false;
            if(std::abs(from-distance[axis])<.05) {
                // Too short to register, or blocked by the edge of the map.
                if(++misses>1) shortest=std::min(std::max(shortest,polls)+1,10u);
            } else {
                misses=0;
                if(from*distance[axis]<0 && std::abs(distance[axis])>Close) {
                    if(polls<=shortest) shortest=std::max(shortest-1,1u);else late=std::min(late+1,12u);
                }
            }
        }
        if(std::abs(distance[0])<Close && std::abs(distance[1])<Close) {command.confirm=true;return;}
        if(std::abs(distance[axis])<Close || misses>=8) {axis=1-axis;misses=0;if(std::abs(distance[axis])<Close) return;}
        const double left=std::abs(distance[axis]);
        unsigned ticks=0;while(ticks<120 && travel(ticks+1+late)<=left) ++ticks;
        polls=std::max(ticks+1,shortest);
        mask=axis?(distance[1]>0?1u:4u):(distance[0]>0?8u:2u);
        static unsigned bursts=0;if(!++bursts) ++bursts;
        burst=bursts;from=distance[axis];measured=true;
        command.mask=mask;command.burst=burst;command.polls=polls;
    }
};
bool current(Frame& frame,bool allowMenu=true) {
    Verified id;
    if(!frames.tryRead(frame) || !verified.tryRead(id) || id.epoch!=generation() || id.epoch!=frame.epoch ||
        !id.token || id.token!=frame.token || !frame.search || !frame.focused || !frame.controlled ||
        GetTickCount64()-frame.stamp>250 || (!allowMenu && modMenuActive())) return false;
    const auto fieldController=read<uintptr_t>(address(0xf26ae8));
    if(!fieldController || read<uintptr_t>(fieldController+0x48)!=frame.token) return false;
    const auto global=read<unsigned>(frame.token+0x20);
    return !scene && !inBattle() && global==0x150f8 && airshipFreeSearchActive();
}
void cancel() { destination=-1;request.fetch_add(1); }
void cancelByPlayer() { cancel();output(L"Airship search stopped",true,"mod-airship-search"); }
// hiku2100 W34-W39 test and set these save bits when a region is located.
// Order follows hiddenAirshipNames.
constexpr struct {unsigned offset,bit;} foundFlags[6]={{0xc81,0x01},{0xc81,0x04},{0xc81,0x80},{0xc82,0x01},{0xc82,0x02},{0xc82,0x04}};
void captured(Event& e) {
    // Common00A3 already produced these values on the native script owner.
    if(e.args[0]!=2 || e.parentRva!=0x456cc0 || !nativeGameThread()) return;
    const auto fieldController=read<uintptr_t>(address(0xf26ae8));
    const auto chunk=read<uintptr_t>(fieldController+0x48);
    if(!chunk || read<unsigned>(chunk)!=CodeLength || read<uint16_t>(chunk+0x34)!=41 ||
        read<unsigned>(chunk+0x20)!=0x150f8 || read<unsigned>(chunk+0x30)!=0xe6c) return;
    const unsigned nameOffset=read<unsigned>(chunk+0xc);
    char name[8]{};
    if(nameOffset>0x100000-8 || !copy(chunk+nameOffset,name,8) || std::memcmp(name,"hiku2100",8)) return;
    const auto global=chunk+0x150f8;
    if(e.args[1]!=global+0x180 || e.args[2]!=global+0x184 || e.args[3]!=global+0x188) return;
    if(sentEpoch!=e.epoch || sentToken!=chunk) {
        Identity id;id.epoch=e.epoch;id.token=chunk;
        if(copy(chunk+0xe6c,id.code.data(),id.code.size()) && identities.tryPush(id)) {sentEpoch=e.epoch;sentToken=chunk;}
    }
    Frame frame;frame.epoch=e.epoch;frame.token=chunk;frame.stamp=GetTickCount64();
    frame.x=read<float>(e.args[1]);frame.y=read<float>(e.args[2]);frame.z=read<float>(e.args[3]);
    static Frame previous; // native script owner only
    frame.serial=previous.serial+1;
    if(previous.epoch==frame.epoch && previous.token==frame.token) {
        frame.still=std::hypot(frame.x-previous.x,frame.z-previous.z)<.01?previous.still+1:0;
    }
    previous=frame;
    const auto save=address(0xd2ca90);
    for(unsigned i=0;i<6;++i) if(read<uint8_t>(save+foundFlags[i].offset)&foundFlags[i].bit) frame.found|=1u<<i;
    frame.search=read<int>(global+0x150)==1;
    frame.controlled=(read<uint8_t>(fieldController)&2)!=0 && read<uintptr_t>(address(0xf00740))!=0;
    frame.focused=gameFocused();
    const auto camera=read<uintptr_t>(address(0x1f11430));
    if(camera) {frame.forwardX=read<float>(camera+0x40)-read<float>(camera+0x65c);frame.forwardZ=read<float>(camera+0x48)-read<float>(camera+0x664);}
    constexpr unsigned actions[]={0,2,1,3}; // native masks Up, Left, Down, Right
    for(unsigned i=0;i<4;++i) frame.movement[i]=configuredActionKeyboardScan(actions[i]);
    const unsigned confirmAction=read<uint8_t>(address(0x859554))?5:4;
    frame.confirmScan=configuredActionKeyboardScan(confirmAction);frame.confirmButton=configuredActionControllerButton(confirmAction);
    frames.publish(frame);if(wake) SetEvent(wake);
}
void process() {
    Identity id;
    while(identities.tryPop(id)) {
        unsigned hash=2166136261u;for(auto byte:id.code) hash=(hash^byte)*16777619u;
        if(id.epoch==generation()) verified.publish(hash==CodeHash?Verified{id.epoch,id.token}:Verified{});
    }
    Frame f;Verified v;
    const bool have=frames.tryRead(f) && verified.tryRead(v) && f.epoch==generation() && v.epoch==f.epoch && v.token==f.token &&
        f.search && f.controlled && f.focused && GetTickCount64()-f.stamp<=250 && std::isfinite(f.x) && std::isfinite(f.y) && std::isfinite(f.z);
    unsigned readEpoch=0;
    while(readRequests.tryPop(readEpoch)) if(have && readEpoch==f.epoch) {
        // The script renders absolute X/Z, absolute Y plus minus only for Y>0,
        // and truncates four fraction digits. Match those displayed digits.
        auto shown=[](float number) { return std::floor(std::abs(double(number))*10000)/10000; };
        wchar_t text[160]{};swprintf_s(text,L"X %.4f, Y %ls%.4f, Z %.4f",shown(f.x),f.y>0?L"minus ":L"",shown(f.y),shown(f.z));
        outputAt(text,true,"mod-airship-coordinates",f.epoch);
    }
    static unsigned previousRequest=0;static double best=0;static uint64_t improved=0;
    static Steering steering;static unsigned steeredSerial=0;
    static bool confirming=false;static unsigned attempts=0,confirmSerial=0,loggedBurst=0;
    const auto serial=request.load();const int target=destination.load();
    Input command;command.request=serial;command.epoch=f.epoch;command.token=f.token;command.stamp=f.stamp;
    if(target<0 || target>=6 || !have || !setting(Setting::HiddenAirshipDestinations)) {if(target>=0) cancel();input.publish(command);return;}
    if(serial!=previousRequest) {
        previousRequest=serial;best=1e9;improved=GetTickCount64();steering={};steeredSerial=f.serial-1;confirming=false;attempts=0;
        if(f.found&(1u<<target)) {
            cancel();outputAt(std::wstring(hiddenAirshipNames[target])+L" is already on your airship destination list",true,"mod-airship-search",f.epoch);
            input.publish(command);return;
        }
        outputAt(L"Moving search cursor to "+std::wstring(hiddenAirshipNames[target])+L". Wait for it to arrive. It confirms by itself. Movement or Cancel stops the search.",true,"mod-airship-search",f.epoch);
    }
    if(f.serial==steeredSerial) return; // one decision for each native capture
    steeredSerial=f.serial;
    // The game speaks its own Located message.
    if(f.found&(1u<<target)) {cancel();input.publish(command);return;}
    const double dx=targets[target][0]-f.x,dz=targets[target][1]-f.z,distance=std::hypot(dx,dz);
    if(distance<best-.05) {best=distance;improved=GetTickCount64();}
    if(!confirming && GetTickCount64()-improved>15000) {cancel();outputAt(L"Airship search stopped: the cursor could not reach the destination",true,"mod-airship-search",f.epoch);input.publish(command);return;}
    const double length=std::hypot(f.forwardX,f.forwardZ);
    if(!std::isfinite(length) || length<.001) {cancel();input.publish(command);return;}
    const double forwardX=f.forwardX/length,forwardZ=f.forwardZ/length;
    const double remaining[]={dx*forwardZ-dz*forwardX,dx*forwardX+dz*forwardZ};
    if(!confirming) {
        steering.next(f,remaining,finishedBurst.load(),command);
        if(command.burst && command.burst!=loggedBurst) {
            loggedBurst=command.burst;
            recordLog("airship cursor x=%.3f z=%.3f right=%.3f forward=%.3f mask=%u polls=%u shortest=%u late=%u misses=%u",f.x,f.z,remaining[0],remaining[1],command.mask,command.polls,steering.shortest,steering.late,steering.misses);
        }
        if(command.confirm) {
            confirming=true;confirmSerial=f.serial;
            outputAt(L"Cursor reached "+std::wstring(hiddenAirshipNames[target])+L", confirming",true,"mod-airship-search",f.epoch);
        }
    }
    if(confirming) {
        // The game can miss a press, or spend it closing an open message.
        // Repeat until the destination is really on the native list.
        if(f.serial-confirmSerial>=45) {
            confirmSerial=f.serial;
            if(++attempts>=6) {
                cancel();outputAt(L"The cursor is on "+std::wstring(hiddenAirshipNames[target])+L", but the game did not add it. Press Confirm to try again.",true,"mod-airship-search",f.epoch);
                input.publish(command);return;
            }
        }
        command.confirm=f.serial-confirmSerial<4;
    }
    if(serial==request.load()) input.publish(command);
}
DWORD WINAPI worker(void*) {for(;;) {WaitForSingleObject(wake,20);process();}}
// Count a burst in native polls; captures and the worker run on other clocks.
bool claimMovement(const Input& command) {
    if(!command.mask || finishedBurst.load()==command.burst) return false;
    if(heldBurst!=command.burst) {heldBurst=command.burst;heldPolls=0;}
    if(heldPolls>=command.polls) {finishedBurst=command.burst;return false;}
    ++heldPolls;return true;
}
void airshipKeyboard(uint8_t* keys) {
    if(destination.load()<0) return;
    Frame frame;Input command;
    if(!setting(Setting::HiddenAirshipDestinations) || nativeInputUsesController() || !current(frame,false) ||
        !input.tryRead(command) || command.request!=request.load() || command.epoch!=generation() || command.token!=frame.token || GetTickCount64()-command.stamp>250) return;
    auto down=[&](unsigned scan) {return scan && scan<256 && (keys[scan]&0x80);};
    const bool moving=std::any_of(frame.movement.begin(),frame.movement.end(),down);
    const bool confirming=down(0x1c) || down(frame.confirmScan);
    if(awaitingRelease.load()) {if(moving || confirming || down(0x01) || down(0x39)) return;awaitingRelease=false;}
    if(moving || down(0x01)) {cancelByPlayer();return;}
    // An early Confirm would only select empty map. Keep it from the game; the
    // search presses Confirm itself on arrival.
    keys[0x1c]=0;if(frame.confirmScan && frame.confirmScan<256) keys[frame.confirmScan]=0;
    if(command.confirm) {
        if(!frame.confirmScan || frame.confirmScan>=256) {cancel();return;}
        keys[frame.confirmScan]|=0x80;
    } else if(claimMovement(command)) for(unsigned i=0;i<4;++i) if(command.mask&(1u<<i)) {if(frame.movement[i]>0 && frame.movement[i]<256) keys[frame.movement[i]]|=0x80;else cancel();}
}
void airshipController(pad::State& state) {
    if(destination.load()<0) return;
    Frame frame;Input command;
    if(!setting(Setting::HiddenAirshipDestinations) || !nativeInputUsesController() || !current(frame,false) ||
        !input.tryRead(command) || command.request!=request.load() || command.epoch!=generation() || command.token!=frame.token || GetTickCount64()-command.stamp>250) return;
    const bool sticks=std::abs(int(state.lx))>=5000 || std::abs(int(state.ly))>=5000 || std::abs(int(state.rx))>=5000 || std::abs(int(state.ry))>=5000;
    if(awaitingRelease.load()) {if(sticks || state.held || state.lt>=30 || state.rt>=30) return;awaitingRelease=false;}
    // As on the keyboard, an early Confirm is withheld and does not stop the search.
    if(frame.confirmButton==pad::LT) state.lt=0;else if(frame.confirmButton==pad::RT) state.rt=0;
    else if(frame.confirmButton>=0) state.held&=~pad::bit(frame.confirmButton);
    if(sticks || state.held || state.lt>=30 || state.rt>=30) {cancelByPlayer();return;}
    if(command.confirm) {
        if(frame.confirmButton<0) {cancel();return;}
        if(frame.confirmButton==pad::LT) state.lt=255;else if(frame.confirmButton==pad::RT) state.rt=255;else state.held|=pad::bit(frame.confirmButton);
    } else if(claimMovement(command)) {state.lx=static_cast<int16_t>((command.mask&8?18000:0)-(command.mask&2?18000:0));state.ly=static_cast<int16_t>((command.mask&1?18000:0)-(command.mask&4?18000:0));}
}
}
bool hiddenAirshipMenuAvailable() {Frame f;return setting(Setting::HiddenAirshipDestinations) && current(f);}
bool beginHiddenAirshipSearch(unsigned target) {
    Frame f;if(target>=6 || !hiddenAirshipMenuAvailable() || !current(f,false)) return false;
    stopAutoWalk();awaitingRelease=true;request.fetch_add(1);destination=static_cast<int>(target);if(wake) SetEvent(wake);return true;
}
bool readAirshipCoordinates() {Frame f;if(!current(f)) return false;readRequests.tryPush(f.epoch);if(wake) SetEvent(wake);return true;}
void resetAirshipSearch() {resetAirshipDestinations();cancel();sentEpoch=0;sentToken=0;}
void installAirshipSearch() {
    installAirshipDestinations();
#ifndef FFX_READER_TEST
    if(!startRequested.exchange(true)) {
        HMODULE pinned=nullptr;
        if(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&installAirshipSearch),&pinned)) {
            wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);
            if(wake) {const auto thread=CreateThread(nullptr,0,worker,nullptr,0,nullptr);if(thread) CloseHandle(thread);else {CloseHandle(wake);wake=nullptr;}}
        }
    }
#endif
    hook(0x456cc0,nullptr,nullptr); // verified Common00A3 parent boundary
    hook(0x46a280,nullptr,captured);
    setNavigationInputAssist(airshipKeyboard,airshipController);
    hotkey('M',[](bool) {if(!readAirshipCoordinates()) announceCurrentMap();});
    hotkeyChordWhen('M',true,[](bool) {openHiddenAirshipMenu();},hiddenAirshipMenuAvailable);
}
#ifdef FFX_READER_TEST
void drainAirshipSearchForTest() {process();}
#endif
}
