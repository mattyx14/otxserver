# Item configuration

[Documentation index](README.md) | [Items and equipment tutorial](SERVER_TUTORIAL.md#4-items-equipment-and-movements)

`items.xml` describes the server's items, including their names, properties,
equipment effects, and special behavior. Find an item by its server ID before
editing it. The ID must correspond to an existing item; this file does not
create client sprites or replace the item database.

An item can have a single ID or a range such as `id="108-109"`. Its nested
`attribute` entries use a `key` and a `value`. Existing items provide examples
of the attributes appropriate for weapons, containers, doors, floors, and
other objects. For example:

```xml
<item id="294" article="a" name="pitfall">
	<attribute key="decayTo" value="293"/>
	<attribute key="floorchange" value="down"/>
	<attribute key="duration" value="300"/>
</item>
```

Here `floorchange` describes movement between floors, while `duration` and
`decayTo` control when and into what the item decays. Use values appropriate
for the item and check related transformed IDs before changing them.

## Equipment

**Equipment-related movement events now belong to the equipment system.** The
normal place for an item's built-in `Equip` and `DeEquip` behavior is its
`equipment` block in `items.xml`, alongside the item's properties. This does
not move environmental events: `StepIn`, `StepOut`, and other floor, trap,
door and map interactions remain in `data/movements/movements.xml` and its
scripts. Item-use actions remain in `data/actions`.

Properties such as `slotType`, `weaponType`, `attack`, `defense`, protection,
charges, and duration belong to the item. An `equipment` block registers its
weapon or equip behavior. For example, the might ring has protection
attributes, charges, and an equip block for the ring slot:

```xml
<attribute key="absorbpercentphysical" value="20"/>
<attribute key="charges" value="20"/>
<attribute key="showCharges" value="1"/>
<attribute key="equipment" value="equip">
	<attribute key="slot" value="ring"/>
</attribute>
```

This is an excerpt, not a complete item definition. Timed items can use
`duration`, `showduration`, and equip or de-equip transformations; inspect
both item states, as with the stealth ring. `showAttributes` controls whether
supported effects appear in the description.

To configure an attack and equip behavior together, use the compact format:

```xml
<attribute key="equipment" value="weapon,equip" weapon="melee">
	<attribute key="weapon.level" value="55"/>
	<attribute key="weapon.vocation" value="Knight"/>
	<attribute key="equip.slot" value="two-handed"/>
</attribute>
```

`weapon` selects the attack handler (`melee`, `distance`, or `wand`), while
`equip` registers equipping and removal. Prefix fields with `weapon.` or
`equip.` when both are present: attack and equip requirements are independent.
With only one behavior the prefix is optional. `equip="weapon"` can instead
copy the weapon's level, magic level, premium, and vocation requirements to
the equip behavior. Equipment scripts are stored in `data/equipment/scripts`.
The older nested equipment format is also supported.

`slotType="two-handed"` requires both hands; its equip events can run in either
hand. In `config.lua`, `classicEquipmentSlots = true` keeps the classic hand
rules. With `false`, weapons use the left hand, shields the right hand, and
dual wielding is disabled.

Legacy movements-style equipment entries remain available in
`data/equipment/equipment.xml`. Avoid defining the same behavior in both
files: the `items.xml` definition takes precedence. Floor and environmental
events belong in `data/movements/movements.xml`.

When adapting an older item configuration, locate its old `Equip` and
`DeEquip` registrations, check the item's existing `equipment` block and
properties, and configure the intended behavior in one place. A compact
`equip` block registers the equip rule and the standard de-equip function;
inspect custom legacy scripts before replacing them and do not assume that a
custom de-equip callback is reproduced by a standard block. An existing item
definition overrides the corresponding legacy equipment rule or mod rule,
and the server may log an override warning. The legacy examples in
`equipment.xml` are commented out; they are not active registrations.

For example, the existing might ring, ID 2164, defines its absorption,
charges and `equipment` ring slot together in `items.xml`. By contrast, the
stone tile StepIn event for item 416 belongs to `movements.xml`. These are
existing examples to inspect, not entries to register a second time. When
changing a timed item, also check its transformed ID, unequip behavior and
remaining duration after equipping, removing, logout and login.

After editing, reload items or equipment, or restart the server. Check the
console for errors and test the changed item in game, including equipping,
removal, and any transformations or scripts.

## A safe editing workflow

1. Back up the files and use a separate test world. Locate the exact server ID
   in `data/items/items.xml`; read the entire item and any transformed state
   before editing. A client sprite ID is not a replacement for the server ID.
2. Decide which behavior is changing. Item properties and the built-in
   `equipment` block belong to `items.xml`; item-use registrations belong to
   `data/actions/actions.xml`; environmental `StepIn` and `StepOut` events
	  belong to `data/movements/movements.xml`.
3. If an `equipment` block already handles the item, do not add another active
   registration for the same behavior in `equipment.xml` or a mod. If the old
   rule uses a custom script, compare the script's equip and de-equip effects
   before replacing it.
4. Save the changed file, reload the relevant system as described above, and
   read the log. Test an eligible character and an ineligible one, equipping,
   removing, transformations, remaining charges or duration, and reconnecting.
   Restart and repeat persistence checks when the item must survive a restart.

For the existing might ring, search `items.xml` for ID `2164` and inspect its
`equipment`, `charges` and protection attributes together. For an
environmental example, search `movements.xml` for item `416` and follow its
`tiles.lua` script. These are inspection examples; do not duplicate them.
