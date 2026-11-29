# Sphere Grid auto-advance

Status, 2026-11-29: planning core and **Ctrl+F preview** implemented and
offline tested. Stepping (F / Shift+F driving the native Move and Use menus)
is not implemented yet. Design approved by the player:
https://claude.ai/artifact/2ggs48JEFvk7V8Trm1XNN5

## Controls

- **F**: advance one node (activate, then move). Until stepping lands, F speaks
  the preview with a note that stepping is still being built.
- **Shift+F**: keep advancing, pausing after each step until its speech ends.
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

## Remaining work

1. Native driving: menu Confirm/row selection for Move (656330 row 0, 65B7B0,
   644EF0, 648C80, 656160 Yes) and Use Sphere (656330 row 1, 6598A0, slot 8,
   6452D0 targeting, 648910), each stage verified before the next.
2. Fork prompt (1 to 4, Enter) and key prompt (Enter / Escape).
3. Speech-complete pacing for Shift+F.
4. Gameplay acceptance in the cloud simulator.
