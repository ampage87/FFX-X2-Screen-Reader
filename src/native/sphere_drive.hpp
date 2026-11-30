#pragma once
// Sphere Grid auto-advance driver: performs one planned step through the
// game's own Move and Use Sphere menus by supplying one frame of grid input at
// a time (A57520 fills engine+1166C), verifying each menu state before the next
// press. See Docs/features/menus/sphere_auto_advance.md.
namespace ffx {
struct SphereDriveJob {
    unsigned epoch=0;
    int character=-1,at=-1;   // expected character and pawn node when the job starts
    int useNode=-1;           // node to activate first (-1: none)
    unsigned sphere=0;        // item id to use on useNode
    int moveTo=-1;            // node to move to afterwards (-1: none)
    bool run=false;           // Shift+F: plan the next step once speech settles
};
// Worker or game thread. False when a step is already queued or running.
bool sphereDriveStart(const SphereDriveJob&);
// A step is queued, running, or a Shift+F run is waiting to continue.
bool sphereDriveBusy();
// Native menu chatter (rows, cursor nodes) is quiet while this is true.
bool sphereDriving();
// Stops the current step after its current press and ends any Shift+F run.
void sphereDriveCancel();
// Game thread: plain grid with no native menu, prompt or animation open.
bool sphereGridIdle();
void installSphereDrive();
}
