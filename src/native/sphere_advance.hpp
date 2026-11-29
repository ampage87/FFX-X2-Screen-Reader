#pragma once
// Sphere Grid auto-advance. The planning core is pure: it reads only a copied
// GridSnapshot plus sphere stock and never touches native memory, so it runs
// on the Sphere Grid worker and in offline tests. Design and decisions:
// Docs/features/menus/sphere_auto_advance.md.
#include "sphere_grid.hpp"
#include <map>
#include <vector>
namespace ffx {
// Native item IDs of the four common activation spheres. Every other sphere
// (Fortune, Attribute, Special, Skill, White/Black Magic, Master, keys, fill
// and teleport spheres) is left for the player to spend.
inline constexpr unsigned PowerSphere=0x2046,ManaSphere=0x2047,SpeedSphere=0x2048,AbilitySphere=0x2049;
bool sphereAdvanceStandard(unsigned item);

enum class AdvanceShape { DeadEnd, EndsAtLock, Rejoins, Long };
struct AdvanceBranch {
    int first=-1;                 // neighbour of the fork that starts this branch
    unsigned nodes=0;             // open nodes reachable through it (capped)
    unsigned activations=0;       // of those, nodes that still need a sphere
    unsigned levels=0;            // Sphere Levels to cover it and walk back to the fork
    AdvanceShape shape=AdvanceShape::DeadEnd;
    int rejoin=-1,lock=-1;        // where it rejoins explored nodes / the lock it ends at
    bool continuesPath=false;     // Standard: stays on the character path and goes deeper
    bool keyAhead=false;          // ends at a lock whose key sphere is in stock
    bool rare=false;              // some node needs a sphere auto-advance never spends
    bool affordable=true;         // common spheres in stock cover every activation
    std::map<unsigned,unsigned> spheres;
    std::vector<int> abilities;
};
enum class AdvanceKind {
    ActivateHere,      // activate the node the character stands on
    ActivateTip,       // activate a one-node dead end next to the character, no move
    Step,              // activate (optional) then move onto the next node
    Return,            // branch finished: walk back to `target` in one Move
    Fork,              // two or more branches: player chooses
    AskKey,            // adjacent lock and the matching key is in stock
    StopMissing,       // next node needs a common sphere that is out of stock
    StopRare,          // the only way on needs a rare sphere (for example Luck)
    StopLevels,        // no Sphere Levels to move (an adjacent activation may still run)
    StopLocked,        // the only way on is a lock with no key in stock
    StopEnd,           // nothing left to explore from here
    StopUnknown        // the grid snapshot is incomplete
};
struct AdvancePlan {
    AdvanceKind kind=AdvanceKind::StopUnknown;
    int at=-1;                    // character position
    int target=-1;                // node acted on or moved to
    int activate=-1;              // node to activate before/without moving, -1 for none
    unsigned sphere=0;            // sphere item for `activate`, or the key for AskKey
    unsigned moveLevels=0;        // Sphere Levels the Move spends
    std::vector<int> route;       // Return: full route back to the fork
    std::vector<AdvanceBranch> branches; // Fork: every open branch, recommended first
    std::vector<int> passedLocks; // adjacent locks being passed without a key
    std::vector<int> leftRare;    // adjacent one-node tips left for a rare sphere
    std::vector<int> leftMissing; // adjacent one-node tips whose common sphere is out of stock
};
struct AdvanceChoices {
    std::vector<int> declinedLocks; // locks the player chose not to open
    int forkAt=-1,chosen=-1;        // branch picked at a fork: first node of that branch
    std::vector<int> walkPast;      // nodes the player chose to walk past without activating
};
using SphereStock=std::map<unsigned,unsigned>;

AdvancePlan sphereAdvancePlan(const GridSnapshot&,const SphereStock&,const AdvanceChoices& choices={});
// Measure every open branch from `fork`, recommended first.
std::vector<AdvanceBranch> sphereAdvanceBranches(const GridSnapshot&,int fork,const SphereStock&);
// Apply a plan to a copied grid as the game would on success (offline
// simulation and the preview's look-ahead). Returns false for stop plans.
bool sphereAdvanceApply(GridSnapshot&,SphereStock&,const AdvancePlan&);
// Stock of every sphere the snapshot can ask for (common, rare and keys).
SphereStock sphereAdvanceStock(const GridSnapshot&);

std::wstring sphereAdvancePreviewText(const GridSnapshot&,const SphereStock&);
std::wstring sphereAdvanceForkText(const GridSnapshot&,const AdvancePlan&);
// F / Shift+F / Ctrl+F and the 1 to 4 answers; see sphere_advance.cpp for key codes.
void sphereAdvanceKey(bool shift,unsigned key);
// Options of the open fork or key question (0: none). Game thread safe.
unsigned sphereAdvanceChoices();
}
