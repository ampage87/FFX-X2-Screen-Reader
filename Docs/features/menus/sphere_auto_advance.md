# Sphere Grid auto-advance

Status, 2026-11-29: planning core, **Ctrl+F preview**, F / Shift+F stepping
(sphere_drive.cpp) and the 1 to 4 fork and key answers implemented. Design
approved by the player:
https://claude.ai/artifact/2ggs48JEFvk7V8Trm1XNN5

## Controls

- **F**: advance one node (activate, then move). F during a step stops it.
- **Shift+F**: keep advancing, pausing after each step until its speech ends.
  speech.cpp polls Prism's backend_is_speaking after each utterance when the
  backend advertises PRISM_BACKEND_SUPPORTS_IS_SPEAKING and actually reports
  speaking; otherwise it estimates from the F8 Speech options setting "Screen
  reader speech rate" (Slow 95, Normal 60, Fast 35 ms per character). The log
  line "speech completion:" says which method is in use.
- **1 to 4**: only while a fork or key question is open. Fork: the branch, in
  the spoken order (1 is recommended). Key: 1 uses the key sphere, 2 leaves the
  lock (remembered).
- **Ctrl+F**: preview only. Reads the copied grid and speaks the next step and
  where Shift+F would stop. Changes nothing in the game.

A was rejected: the native key configuration binds it (action 38, battle party
swap). GameSetting.ini `ffxKeyBinding` IDs map to DirectInput scan codes through
the table at FFX.exe RVA 830E90 (ID minus 28), as `configuredKeyboardScan` does.
F is bound by neither the game nor the mod.

## Rules (sphere_advance.cpp)

- Uses only Power (2046), Mana (2047), Speed (2048) and Ability (2049) Spheres.
  Fortune, Attribute, Special, Skill, White/Black Magic, Master, keys, fill and
  teleport spheres are left to the player.
- Activation reaches linked nodes, so the next node is activated before moving
  and one-node dead ends are activated without moving (unless they need a rare
  sphere, or the sphere is out of stock; both are announced).
- An open neighbour is unlocked and not yet visited by this character (not the
  pawn node and no incident link with this character's travelled bit).
- Branches are measured by breadth-first search from each open neighbour that
  does not pass back through the fork, capped at 40 nodes. Shape: dead end,
  ends at a lock, rejoins visited nodes, or long. The longest branch is the
  main path; Standard section depth only breaks ties, because side spurs also
  gain depth. Others are recommended by shape, then Sphere Level cost, then
  whether they hold an ability.
- Cost: one level per new link; each walk back is a single Move over travelled
  links, a quarter level per link rounded up per Move (native 656160).
- A finished branch walks back to the nearest node with a worthwhile branch in
  one Move.
- Locks: if the key is held, stop and ask (declined locks are remembered);
  otherwise announce that the lock is passed. A lock that is the only way on
  stops.
- Stops: fork, missing common sphere, rare sphere on the only way (F again walks
  past it), no Sphere Levels, end of area.

## Tests

`src/native/tests/sphere_advance_core_test.cpp` builds the core alone with
`FFX_ADVANCE_CORE_ONLY` against the full Standard layout
(`sphere_advance_standard.inc`, generated from the Grayfox96 MIT layout data).
It checks first steps, the key prompt, the Extract Speed fork at MP +20, missing
spheres and empty Sphere Levels, and walks every starting area to its end.

## Driving (sphere_drive.cpp)

A57520 (single caller A536E1) fills the grid input block at engine+1166C:
+0 held, +2 pressed (held & ~previous), +4 previous, +6 repeat. Grid handlers
read +1166E (pressed & 0x20 Confirm at A44F47, A45076, A45317, A58586). The
driver hooks A57520's return and ORs one frame of a button into held, pressed
and repeat; the next frame's previous word stays the real pad, so no edge leaks.
Bits: Confirm 0x20, Cancel 0x40, Up 0x1000, Down 0x4000.

Flow, observed in the simulator on a real save:
- Use: Browse, Confirm, slot 7 (656330) row 1, Confirm, slot 8 (6560D0) sphere
  list (rows skip unavailable entries; entry +8 item id, +4 unavailable), the
  sphere's row, Confirm, Use mode (6452D0), target via 648D20, Confirm. No
  prompt; back to Browse with the node's activation bit set.
- Move: Browse, Confirm, slot 7 row 0, Confirm, Move mode (644EF0), target via
  648D20 (deferred native action, target flag +22 bit 0), Confirm, 648C80
  preview and slot 11 (656160) row 0 Yes, Confirm, Browse with the pawn moved.

Each stage waits for its exact state, presses with an 8-frame cooldown and
fails after a timeout, then backs out with Cancel until the plain grid (never
Cancel on the plain grid, which offers to leave it). A real grid button held by
the player stops the step. Row, cursor and prompt speech is muted while a step
runs; the existing movement and activation results still speak.

## Remaining work

1. Gameplay acceptance in the cloud simulator on more saves (forks, keys,
   walk-backs).
2. Controller chord for F / Shift+F.
