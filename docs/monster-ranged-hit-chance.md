# Monster ranged attacks

[Documentation index](README.md) | [Source and debugging tutorial](SOURCE_DEBUGGING.md)

## Contents

- [Configure a ranged attack](#configure-a-ranged-attack)
- [Miss behavior](#miss-behavior)
- [Supported combinations](#supported-combinations)
- [Minimum attack interval](#minimum-attack-interval)
- [Reloading and testing](#reloading-and-testing)

## Configure a ranged attack

A monster's direct physical attack may opt into an independent impact roll:

```xml
<attack name="physical" interval="2000" chance="50" hitChance="91" range="7" min="-50" max="-100">
	<attribute key="shootEffect" value="arrow"/>
</attack>
```

`chance` remains the existing selection chance, evaluated by the attack coordinator; `hitChance` is an integer percentage from 0 to 100 and is rolled only for a selected, valid shot after its cast events allow it. It is not inferred from the projectile effect or an item. Hunter's 91 is a fixed reference to the player arrow item 2544's `maxhitchance`; it does not mean Hunter equips or consumes that item, nor does it implement the player accuracy formula.

## Miss behavior

A miss consumes the selected attack's normal interval and action timing. If combat authorization allows it, observers see the configured projectile and a poff at the target, with no combat damage, combat conditions, or combat callbacks from the attack. Existing cast events still run before the roll, and combat authorization events run for a miss; any independent side effects of those events are outside the attack's damage/condition handling. A veto, removal, target/position change, blocked sight, or monster/spell registry revision during a callback cancels the shot. Ghost spell-effect settings continue to govern the poff. Idle self-casts are not considered target shots and do not roll accuracy.

## Supported combinations

The opt-in is accepted only on an `<attack name="physical">` with an explicit range from 2 through the engine viewport limit, explicit nonpositive `min` and `max` with at least one negative value, and exactly one valid, concrete `shootEffect`. Registered spells, scripts, defenses, melee, direction/target, radius/length/spread and unknown or weapon-derived projectile effects are incompatible. Invalid values or combinations produce a warning and the attack is not loaded; the normal monster loader may continue loading the rest of the definition. Unmarked attacks are unchanged.

## Minimum attack interval

Separately, `<flag minimumattackinterval="2000"/>` configures a minimum separation between monster attack actions in milliseconds. Values must be integers in 0..600000; absent, malformed, or out-of-range values result in 0 (invalid values also produce a warning). The field resets on monster reload. With a value of 0, monsters whose preferred target distance is greater than 1 retain the existing 500 ms separation; those pursuing to distance 1 have no shared action delay. The configured separation is independent of each attack's `interval`, selection `chance`, and `hitChance`. Hunter sets it to 2000 ms, matching the interval of its existing attacks; other monsters retain the default.

## Reloading and testing

Monster reload rebuilds these attack objects and resets/reloads the flag. Spell and mod reload paths also invalidate and reload monster spells; a reload failure must be diagnosed from the server log. Callback revision checks prevent an in-flight opt-in shot from using a stale attack after these reloads.

To try a change in a disposable world, locate the individual monster XML and its existing attack before editing it. After saving, use `/reload monsters` from an authorized character in the game client, or restart the world, and inspect the server log for warnings. Test selected shots at the intended range, including a miss and a hit when those outcomes are configured, and verify both visuals and damage. Do not assume that a successful reload or a projectile effect alone proves the attack was loaded correctly.

An optional isolated regression fixture can be run from the repository root in WSL with `python3 tests/hunter_hit_chance_regression.py` **if the local checkout contains both that file and `tests/monster_force_look_coordination.py`**. Python files are ignored by this repository's current Git configuration, so these internal fixtures may not be present in a fresh clone or release; do not assume they are distributed. The fixture requires Python, `g++` and `as` and uses Linux process file descriptors. It extracts the current loader validation, cast implementation and attack coordinator, but substitutes the scheduler, events, authorization and combat; it is not a full-server or client test.
