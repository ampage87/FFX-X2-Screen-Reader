#pragma once
#include "navigation_targets.hpp"
namespace ffx {
struct NavigationPassageRecord {
    const char* script;
    unsigned length, checksum, worker;
    NavigationTarget target;
};
inline const NavigationPassageRecord navigationPassageTargets[] = {
    // City platform boarding uses touch entry4 and requests native player/map
    // motion. The ordinary text/treasure catalog misses these non-actor stops.
    // Preserve actual shape/callback enablement while a platform is moving.
    {"sins0400",45865,0x01aaeb94,42,{42,6,-1,-1,L"First moving platform, stop 1",EntryMask(0x10),2}},
    {"sins0400",45865,0x01aaeb94,43,{43,6,-1,-1,L"First moving platform, stop 2",EntryMask(0x10),2}},
    {"sins0400",45865,0x01aaeb94,59,{59,6,-1,-1,L"Second moving platform, stop 1",EntryMask(0x10),2}},
    {"sins0400",45865,0x01aaeb94,60,{60,6,-1,-1,L"Second moving platform, stop 2",EntryMask(0x10),2}},
    // These trigger the native trials and return control to this water section.
    // A late-story reward warp inside W22 does not make W32 a physical exit.
    {"mtgz0700",15853,0xcb3127fb,32,{32,2,-1,-1,L"First Trial of Gagazet: Wakka's ball target",EntryMask(0x4),2}},
    {"mtgz0700",15853,0xcb3127fb,33,{33,2,-1,-1,L"Second Trial of Gagazet: coloured openings",EntryMask(0x4),2}},
    {"mtgz0600",24363,0x131b7d53,33,{33,2,-1,-1,L"Prepare swimming party",EntryMask(0x4),2}},
    {"hiku0000",42244,0xffb34f6f,26,{26,1,-2,-1,L"Exit 3",EntryMask(0x10),2}},
    {"hiku0000",42244,0xffb34f6f,27,{27,1,-2,-1,L"Exit 4",EntryMask(0x10),2}},
    {"hiku0000",42244,0xffb34f6f,29,{29,1,-2,-1,L"Elevator up. Confirm to ride",EntryMask(0x14),2}},
    {"hiku0000",42244,0xffb34f6f,30,{30,1,-2,-1,L"Elevator down. Confirm to ride",EntryMask(0x14),2}},
    {"hiku0200",21789,0x858fecc9,20,{20,1,-2,-1,L"Exit 3",EntryMask(0x10),2}},
    {"hiku0200",21789,0x858fecc9,22,{22,1,-2,-1,L"Exit 4",EntryMask(0x10),2}},
    {"hiku0200",21789,0x858fecc9,23,{23,1,-2,-1,L"Exit 5",EntryMask(0x10),2}},
    {"hiku0200",21789,0x858fecc9,24,{24,1,-2,-1,L"Exit 6",EntryMask(0x10),2}},
    {"hiku0500",80410,0x733360dc,23,{23,1,-2,-1,L"Exit 3",EntryMask(0x10),2}},
    {"hiku0500",80410,0x733360dc,25,{25,1,-2,-1,L"Exit 4",EntryMask(0x10),2}},
    {"hiku0500",80410,0x733360dc,26,{26,1,-2,-1,L"Exit 5",EntryMask(0x10),2}},
    {"hiku0500",80410,0x733360dc,27,{27,1,-2,-1,L"Exit 6",EntryMask(0x10),2}},
    {"hiku0500",80410,0x733360dc,28,{28,1,-2,-1,L"Exit 7",EntryMask(0x10),2}},
    {"hiku0500",80410,0x733360dc,29,{29,1,-2,-1,L"Exit 8",EntryMask(0x10),2}},
    {"hiku2000",13902,0x2372f284,14,{14,1,-2,-1,L"Exit 3",EntryMask(0x10),2}},
    {"hiku2000",13902,0x2372f284,15,{15,1,-2,-1,L"Exit 4",EntryMask(0x10),2}},
    {"hiku2000",13902,0x2372f284,17,{17,1,-2,-1,L"Elevator up. Confirm to ride",EntryMask(0x14),2}},
    {"hiku2000",13902,0x2372f284,18,{18,1,-2,-1,L"Elevator down. Confirm to ride",EntryMask(0x14),2}},
    {"bvyt0900",37649,0x97fd6083,30,{30,1,209,-1,L"Exit 1",EntryMask(0x40),2}},
    {"stbv0000",19861,0xada03b86,26,{26,1,208,-1,L"Exit 1",EntryMask(0x10),2}},
    // Chocobo feathers (model 0x5057): Talk while riding makes the bird jump.
    // Their callbacks only request native motion, so the generated catalog
    // omits them. Worker26 leads down to the Remiem Temple ledge and worker27
    // from that ledge down to the field. Both retail script variants.
    {"nagi0000",225132,0x6722a493,26,{26,6,-1,-1,L"Chocobo Jump Spot to Remiem Temple",EntryMask(0x4),2}},
    {"nagi0000",225132,0x6722a493,27,{27,6,-1,-1,L"Chocobo Jump Spot to Calm Lands field",EntryMask(0x4),2}},
    {"nagi0000",225368,0x42b3fc26,26,{26,6,-1,-1,L"Chocobo Jump Spot to Remiem Temple",EntryMask(0x4),2}},
    {"nagi0000",225368,0x42b3fc26,27,{27,6,-1,-1,L"Chocobo Jump Spot to Calm Lands field",EntryMask(0x4),2}},
    // Mi'ihen Highroad feathers. Each jump opens its chest or chests and
    // brings the rider back; an opened chest is skipped. The generated catalog
    // calls these feathers Treasure chest, which hides that they need a ride.
    {"mihn0400",26029,0x0a4e9ec7,14,{14,6,-1,-1,L"Chocobo Jump Spot to one treasure chest",EntryMask(0x4),2}},
    {"mihn0500",22292,0x6ea0c80d,7,{7,6,-1,-1,L"Chocobo Jump Spot to one treasure chest",EntryMask(0x4),2}},
    {"mihn0500",22292,0x6ea0c80d,8,{8,6,-1,-1,L"Chocobo Jump Spot to two treasure chests",EntryMask(0x4),2}},
    // The chocobo the player last left behind. Its model is loaded only while
    // it waits, and Talk mounts it, so the generated catalog omits it too.
    {"nagi0000",225132,0x6722a493,2,{2,5,-1,-1,L"Your parked chocobo",EntryMask(0x4),2}},
    {"nagi0000",225368,0x42b3fc26,2,{2,5,-1,-1,L"Your parked chocobo",EntryMask(0x4),2}},
    {"mihn0000",78638,0xe51c8943,2,{2,5,-1,-1,L"Your parked chocobo",EntryMask(0x4),2}},
    {"mihn0200",59050,0x1bf1ac2d,2,{2,5,-1,-1,L"Your parked chocobo",EntryMask(0x4),2}},
    {"mihn0400",26029,0x0a4e9ec7,3,{3,5,-1,-1,L"Your parked chocobo",EntryMask(0x4),2}},
    {"mihn0500",22292,0x6ea0c80d,3,{3,5,-1,-1,L"Your parked chocobo",EntryMask(0x4),2}},
    {"mihn0600",65421,0x69009061,2,{2,5,-1,-1,L"Your parked chocobo",EntryMask(0x4),2}},
    {"mihn0700",36795,0x91ea212b,2,{2,5,-1,-1,L"Your parked chocobo",EntryMask(0x4),2}},
    // Yuna's dropped sphere is an interactable only after its native reveal.
    {"mtgz0800",25957,0x2bb420e0,9,{9,6,-1,-1,L"Yuna's sphere",EntryMask(0x4),2}},
    // The two staircases share a native reveal gate, but remain distinct crossings.
    {"dome0600",38708,0x617936c9,25,{25,2,-1,-1,L"Staircase 1",EntryMask(0x4),2}},
    {"dome0600",38708,0x617936c9,26,{26,2,-1,-1,L"Staircase 2",EntryMask(0x4),2}},
    // Baaj's six temple seals are player-entry regions, not text/NPC scripts.
    // Exact script identity prevents applying these worker numbers elsewhere.
    {"bjyt1000",7530,0xd13cfb8c,30,{30,6,-1,-1,L"Kilika seal",EntryMask(0x4),3}},
    {"bjyt1000",7530,0xd13cfb8c,31,{31,6,-1,-1,L"Djose seal",EntryMask(0x4),3}},
    {"bjyt1000",7530,0xd13cfb8c,32,{32,6,-1,-1,L"Bevelle seal",EntryMask(0x4),3}},
    {"bjyt1000",7530,0xd13cfb8c,33,{33,6,-1,-1,L"Besaid seal",EntryMask(0x4),3}},
    {"bjyt1000",7530,0xd13cfb8c,34,{34,6,-1,-1,L"Macalania seal",EntryMask(0x4),3}},
    {"bjyt1000",7530,0xd13cfb8c,35,{35,6,-1,-1,L"Zanarkand seal",EntryMask(0x4),3}},
    // Two celestial weapons are not in chests: their own script asks for the
    // Celestial Mirror and hands the weapon over. The generated catalog calls
    // these spots Choice event. nagi0000 has both retail script variants. The
    // zone switches itself off once the weapon is taken.
    {"nagi0000",225132,0x6722a493,96,{96,6,-1,-1,L"Sealed celestial weapon Caladbolg, needs Celestial Mirror",EntryMask(0x4),2}},
    {"nagi0000",225368,0x42b3fc26,96,{96,6,-1,-1,L"Sealed celestial weapon Caladbolg, needs Celestial Mirror",EntryMask(0x4),2}},
    {"kino0000",73393,0x91d50d89,47,{47,6,-1,-1,L"Sealed celestial weapon Masamune, needs Celestial Mirror",EntryMask(0x4),2}},
    {"mcfr0100",78486,0x908ca3c3,38,{38,6,-1,-1,L"Celestial Mirror and weapon power-up spot",EntryMask(0x204),2}},
};
}
