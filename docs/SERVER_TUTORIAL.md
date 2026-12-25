# Server Administration and Content Tutorial

This tutorial is a guided map of the current server configuration. It links to the detailed references instead of replacing them. Make a backup and use a separate test world before changing game data. Paths are relative to the repository root, the folder containing `config.lua` and `data`.

[Documentation index](README.md) | [Source and debugging tutorial](SOURCE_DEBUGGING.md)

## Contents

1. [Find the right folder](#1-find-the-right-folder)
2. [Houses and depots](#2-houses-and-depots)
   - [House transaction checklist](#house-transaction-checklist)
3. [Cast and Account Manager](#3-cast-and-account-manager)
   - [Test a cast and its rewards](#test-a-cast-and-its-rewards)
4. [Items, equipment and movements](#4-items-equipment-and-movements)
5. [Outfits](#5-outfits)
6. [Worlds and database](#6-worlds-and-database)
7. [Scripts, libraries and notation](#7-scripts-libraries-and-notation)
   - [Signs and readable text](#signs-and-readable-text)
8. [NPCs: classic and catalogs](#8-npcs-classic-and-catalogs)
   - [Follow an NPC conversation](#follow-an-npc-conversation)
9. [Talk actions and mods](#9-talk-actions-and-mods)
10. [Building and debugging](#10-building-and-debugging)

## 1. Find the right folder

| Location | Purpose |
|---|---|
| `config.lua` | Global settings, database connection, standalone world and outfit mode. |
| `data/items` | Item definitions and the server item database. |
| `data/actions`, `data/movements`, `data/equipment` | Item-use actions, environmental movement events and equipment behavior, respectively. |
| `data/creaturescripts`, `data/globalevents`, `data/spells`, `data/talkactions` | Creature events, timed/global events, spells and player or staff commands. Each has its own registrations and scripts. |
| `data/lib` | Shared Lua libraries; the numbered files help organize the library set. |
| `data/npc`, `data/monster` | Individual NPC and monster definitions and their related scripts. |
| `data/XML` | Server definitions such as outfits, vocations and worlds. |
| `data/world` | The map and its associated spawn and house files. |
| `mods` | Mod XML files. The loader reads XML files directly in this folder; `mods/disable` holds disabled examples, and other subfolders can hold supporting content. |
| `schemas` | Database schemas and compatibility scripts. |
| `sources` | Server implementation; see the [source and debugging tutorial](SOURCE_DEBUGGING.md). |

Do not move registrations or scripts simply to tidy the folders: their paths are part of how they are loaded. Keep a single authoritative registration for a behavior. After an edit, check the server log for loading errors and test the behavior in game.

When maintaining a feature, first identify its registration file, then the script named by that registration and any shared helpers it calls. For example, an entry in `data/actions/actions.xml` can point to `data/actions/scripts/other/changegold.lua`; an equipment entry uses the equipment system instead. XML comments and files in `mods/disable` do not become active just because they are present. NPC definitions in `mods/npc` are a separate supported NPC search path, not top-level mod registrations.

Before publishing a change, compare the affected IDs and paths, test in a separate world, and inspect warnings as well as errors. Keep your database backup and edited content together so the tested configuration can be restored. Do not copy real account credentials into examples or issue reports.

## 2. Houses and depots

A map defines house tiles and doors; the house XML and database store associated house information. The included map files are `data/world/forgotten.otbm`, `forgotten-house.xml` and `forgotten-spawn.xml`. House prices, rent, requirements and protection are configured in `config.lua` under **Houses and Guild Halls**. Check `buyableAndSellableHouses`, `houseNeedPremium`, `levelToBuyHouse`, `housesPerAccount`, `houseRentPeriod` and `houseProtection` before testing.

To try a purchase with a test character, stand by an unowned house door, face it and say `alana res`. The price is reserved from the bank balance; ownership is assigned at the next Global Save, not an ordinary `/save`. The purchase, cancellation, sale, guest and sub-owner commands are explained step by step in [House commands](COMMANDS.md#house-commands). A house sale can deliver portable belongings to the former owner's **house inbox** at the depot; deliveries that do not fit remain in a persistent queue. Do not remove pending database records manually to force completion.

A depot is the character's storage, separate from the house inbox and mail deliveries. `defaultDepotSize` and `defaultDepotSizePremium` in `config.lua` control the configured depot limits; `data/lib/105-depot.lua` provides shared depot helpers. Test deposit, withdrawal, logout and login with nested containers before modifying storage behavior. For sales, test the Global Save and verify the inbox, bank and logs. Back up the database before maintenance involving houses or stored items.

The included configuration requires Premium and level 1 for a personal house, allows up to 10 houses per account, and uses weekly rent. A guild hall must be purchased by its guild leader, and a guild cannot already own another hall. House buying and selling, banking, player saving, and the daily Global Save must be enabled for transactions; check availability and any pending auction. These are configuration-dependent rules, not guarantees for every installation.

### House transaction checklist

1. Confirm the house door and tiles belong to the intended map house, the player meets its ownership requirements, and the bank contains the purchase price. Check the world and Global Save settings before using a test character.
2. Face the door and say `alana res`. Verify the reservation and bank balance. To cancel before the Global Save, face the same door and say `alana res cancel` after the applicable cooldown; confirm the refund rather than assuming it completed.
3. If you keep the reservation, wait for the Global Save and verify ownership at the door afterward. Test `aleta sio` for guests and `aleta som` for sub-owners; `aleta grav` edits the access list of the door being faced.
4. For a player-to-player sale, the owner says `alana grav Buyer, 50000` inside the house; the buyer says `alana grav accept, Owner`. Replace the names and price with the test values. Verify the buyer's reserved bank funds and wait for Global Save to complete the transfer.
5. Afterward verify owner, balances, access lists and the old owner's house inbox. If a database, save, delivery or uncertain-commit error is reported, preserve the log and investigate the transaction state before attempting another operation. The detailed [house command guide](COMMANDS.md#house-commands) describes limits, refunds and failure behavior.

For depot diagnosis, check whether an item is in ordinary depot storage, mail, the house inbox or the delivery queue; these are not interchangeable. The inbox cannot be opened when empty, and queued deliveries are not counted as items already in the inbox. Test a full depot and a full delivery container separately from an ordinary deposit.

### Guild management

With `ingameGuildManagement` enabled, a player who is not already in a guild can use `!createguild <name>` in the default channel. The included `config.lua` requires level 1, zero Premium days, and a valid name from 4 to 20 bytes; server owners can change these limits. A leader or vice-leader can invite a character with `!invite <character>` in the guild channel, after which that character can use `!joinguild <name>` in the default channel.

Guild-channel commands cover membership, invitations, rank names and order, leadership, messages, balance and wars according to rank permissions. `!guildcommands` opens the available command list. Custom member ranks retain member permissions; changing their display order does not create additional privilege levels. The leader can pass leadership to a vice-leader who meets the level requirement. To disband, withdraw the guild balance, resolve pending or active wars, and complete any guild hall sale and other pending hall transactions before using `!disbandguild confirm`. See [Guild commands](COMMANDS.md#guild-commands) for command syntax, database requirements and failure handling.

## 3. Cast and Account Manager

The Cast module and its full usage notes are in [`mods/module-cast-system.xml`](../mods/module-cast-system.xml). With the module enabled, an owner can say `!cast on`, `!cast status` and `!cast off` in game. `!cast help` lists the available controls. `!cast bonus experience` and `!cast bonus loot` select one reward category at a time; viewers do not receive the owner's reward.

The `<castRewards>` block in that mod controls `enabled`, `viewerBlockSize`, `bonusPercentPerBlock`, `maxBonusBlocks` and `accountMinimumPlayerLevel`. A complete eligible-viewer block adds the configured percentage to the already calculated reward; a partial block gives no bonus. The included settings require 10 eligible viewers per block, add 10% per block up to five blocks, and require a non-deleted character of at least level 20 on the authenticated account. With a base experience rate of 5x, one block produces 5.5x and five produce 7.5x, before other relevant modifiers. Loot mode adjusts loot chance, not quantity or the number of rolls; Cast does not change stamina rules.

To count, a viewer must be connected and use `!auth <account>` with an existing account whose qualifying character in the current world has previously logged in from the viewer's current IP. The owner's account, duplicate accounts or IPs, and spies do not count. Authentication must be repeated after switching to another Cast. Closing only the chat does not disconnect the viewer. Password protection controls entry; `!cast auth on` controls chat authentication, while bonus eligibility still requires `!auth` when chat authentication is off. Read the mod's notes for the remaining controls. After changing the mod, reload mods or restart during maintenance, then verify the log and test with separate eligible accounts.

Cast and Account Manager have separate purposes. In the login flow, account `10` is reserved for the Cast list; an empty account is routed to that flow. With `accountManager = true`, account `1` opens the Account Manager without a password. When casts exist, use account `10` for the Cast list and account `1` for the manager; when none are online, the login message also explains manager access. The required account records must exist. Once inside the manager, say `account` and follow its prompts. Never post account passwords in chat or documentation. See [multiworld setup](LOGIN_SERVER.md) and `data/creaturescripts/scripts/login.lua` for the initial manager messages.

### Test a cast and its rewards

1. With separate test accounts, have the owner say `!cast on` and confirm `!cast status`. A viewer connects through the Cast list and follows the owner's password requirement if one was set.
2. The viewer first logs in normally with their own account from the same IP, then enters the cast and uses `!auth <account>`, replacing the placeholder with the complete account name or number. This command does not ask for a password. The account must have a non-deleted character in the current world whose last login IP matches. The configured minimum level applies to bonus eligibility; successful chat authentication alone does not guarantee a bonus. The owner's account and duplicate accounts/IPs do not count.
3. With the example configuration of 10 eligible viewers per block and 10% per block, 0–9 grant 0%, 10–19 grant 10%, and 50 grant 50% if the maximum is five blocks. A 5x experience base becomes 5.5x for one block or 7.5x for five blocks, before other applicable modifiers. The base is not multiplied by five a second time.
4. Select `!cast bonus experience` **or** `!cast bonus loot` and check the owner-facing status. Test switching modes and viewers joining or leaving. Stamina remains governed by the server's ordinary stamina rules.
5. Use `!cast off` to stop, and verify viewers are disconnected. For password, chat authentication, kick, mute and ban commands, consult the module's usage manual or [Cast commands](COMMANDS.md#cast-commands). A viewer switching to another owner's cast must authenticate again for that owner.

If the Cast list or Account Manager is unavailable, inspect the actual login message, whether `accountManager` is enabled, whether the required records exist and whether the intended world is online. Do not create or alter account records in a production database without a backup and an appropriate maintenance plan.

## 4. Items, equipment and movements

The actual files are **`data/items/items.xml`**, **`data/equipment/equipment.xml`** and **`data/movements/movements.xml`**. Use these paths when navigating the repository or registering behavior.

Some item and monster implementations and definitions, including work on `items.xml`, were adapted from or inspired by [Canary](https://github.com/opentibiabr/canary). Third-party material retains its applicable notices and licenses.

**The equipment part of the old movement registrations is now organized with equipment.** The built-in `Equip` and `DeEquip` behavior is configured through the item's `equipment` block in `items.xml`; the server's equipment system registers it. This does **not** mean all movement events moved: floor, door, trap and other environmental events remain in `movements.xml`. Item-use actions remain in `actions.xml`.

1. Find the server item ID in `items.xml`. This file describes names and properties such as slots, damage, protection, charges, transformations and duration. IDs must match the server item database and client assets; changing XML alone does not create a new sprite.
2. Define normal weapon/equip behavior in the item's `equipment` block. `data/equipment/equipment.xml` also supports legacy equip/de-equip entries, but the item definition takes precedence. Do not register the same equipment behavior twice. Equipment scripts live in `data/equipment/scripts`.
3. Use `movements.xml` and `data/movements/scripts` for environmental events, such as stepping on floors, traps and door-related movement—not duplicated equipment events. Item use actions are registered separately in `data/actions/actions.xml`.
4. Check related item states and IDs. For doors, `items.xml` supplies type and transformations; actions and movement scripts enforce the applicable restrictions. Corpse decay uses the item's `duration` and `decayTo`.
5. Reload items or equipment, or restart the world; reload movements if its registrations changed. Inspect the log and test using, equipping, removing, transformation and decay as applicable.

The [item format guide](ITEM_CONFIGURATION.md) includes complete explanations and examples. A reload is not a substitute for testing persisted items after a restart.

For a concrete example to **inspect, not duplicate**, item 2124 is the crystal ring in `items.xml`: `slotType` identifies it as a ring, and its `equipment` block registers the ring slot. In contrast, the existing movement entry below runs `tiles.lua` when a creature steps onto item 416:

```xml
<movevent type="StepIn" itemid="416" event="script" value="tiles.lua"/>
```

The corresponding script is `data/movements/scripts/tiles.lua`. The item ID selects an existing tile; `StepIn` is the event and `value` is the script path relative to the movement scripts directory. Check matching StepOut behavior before changing either entry.

When a door or trap has several item states, trace each state rather than editing only the one initially visible. For a door, inspect its `type`, `primarytype`, and `transformUseTo` in `items.xml`, then check the corresponding action and movement restrictions, including action IDs. A locked door can have special behavior; a quest door is marked `<!--questdoor-->` in the item definitions. Test permitted and denied access from both sides, transformations, and closing with an occupied tile before deploying.

To understand the equipment migration, compare the existing might ring (ID 2164) in `items.xml` with the commented legacy `Equip`/`DeEquip` examples in `equipment.xml`. The ring's protections, charges and `equipment` slot are together in its item definition; the legacy examples are inactive. The compact `equip` block registers the standard removal behavior as well. If an older registration used a custom de-equip script, inspect that behavior before changing it: a standard removal callback is not automatically equivalent. An `items.xml` rule overrides the corresponding legacy or mod rule; the loader can emit an override warning. Keep one authoritative rule rather than enabling a duplicate.

For equipment, inspect the item's slot and attributes first, followed by its `equipment` registration and any named script. Test an eligible character and one that does not meet the requirements; equip, remove, relog and compare the actual bonuses. When stack counts or charges matter, check both separately, especially for runes and consumables. Do not assume a visible count represents the internal charges of one object.

## 5. Outfits

`data/XML/outfits.xml` defines available appearances and the classic XML attributes. `data/lib/108-outfit_attributes.lua` defines advanced attributes by outfit, addon and vocation group. In `config.lua`, choose exactly one `outfitAttributesMode`:

| Value | Behavior |
|---|---|
| `"lua"` | Apply Lua addon attributes; an absent Lua rule does not fall back to XML attributes. |
| `"xml"` | Apply the classic XML outfit attributes. |
| `"none"` | Disable both attribute systems, not the appearance itself. |

Changing this mode requires a **server restart**; `/reload config` keeps the current mode until then. Outfit bonuses are rebuilt on login rather than resetting base skills or equipment effects. The Lua file explains the supported effects and vocation groups, including `isMage` and `isPaladinKnight`. Addons 1 and 2 have independent entries; their configured effects are combined when both are worn, according to the file's merge rules. `/reload libs` reloads the shared Lua libraries; `/reload outfits` reloads outfit definitions. Test each addon, both together, different vocations, equipment and reconnecting. The current XML may contain only example attributes in comments; verify actual active entries before expecting a classic bonus.

For an existing Lua example, find the `registerOutfit` entry for Hunter look types 129 and 137. It applies to `vocation.isPaladin`: addon 1 specifies distance and shielding, while addon 2 specifies health regeneration and elemental absorption. Summoner uses `vocation.isMage`, showing how one rule can cover both magical vocations. Read the helper definitions before changing percentages or merging effects; a look type, outfit ID, addon bit and vocation ID are different values.

Record the character's base skills and equipment effects, then compare no addon, addon 1, addon 2 and both addons with an eligible and an ineligible vocation. Repeat after reconnecting and after switching mode with a full restart. Check that the selected system applies its own values without removing unrelated equipment bonuses; do not zero base skills or database values to force the change.

## 6. Worlds and database

`data/XML/servers.xml` lists world IDs, names, addresses and ports. With `loginOnlyWithLoginServer = true`, start the central Login Server first and use its Windows GUI or console to start the configured worlds. With `false`, `worldId` in `config.lua` selects the standalone world. The server and client must use reachable addresses and compatible ports. Follow the [Login Server and multiworld guide](LOGIN_SERVER.md) for complete steps and shutdown instructions.

MySQL or MariaDB stores accounts, characters, house data and items. `config.lua` supplies `sqlHost`, `sqlPort`, `sqlUser`, `sqlPass` and `sqlDatabase`; do not share real credentials. [`schemas/mysql.sql`](../schemas/mysql.sql) is for a **new empty database** and contains destructive `DROP TABLE` statements. Stop the Login Server and worlds and make a verified backup before maintenance; never import the clean schema over an existing installation. See [database setup and MyAAC](MYAAC.md) for import instructions and existing-installation precautions.

The current clean schema inserts account ID/name `1` for the Account Manager, its `Account Manager` player record, and account ID/name `10` for the Cast list. Cast is selected by account **name** `10`; it is not an ordinary player character and needs no separate sample player. The existing database is not updated merely by editing or importing a schema elsewhere. If either account is missing or name `10` is already used in an existing installation, stop and inspect the records and dependencies after a verified backup; do not overwrite or duplicate an account blindly. Account creation and access to live data require authorization.

For a new installation, follow the database guide to create the database and user, import the clean schema only into that new database, and configure the connection. Start a test world and inspect the startup log before attempting login. For multiworld, verify each world ID, address and port in `servers.xml`, then confirm each world actually finishes loading; registering a world does not itself start it. Use a test client to check that each listed world is reachable from the client's network.

## 7. Scripts, libraries and notation

A registration connects an event to a script. For example, `data/talkactions/talkactions.xml` maps command words to files in `data/talkactions/scripts`; `data/actions/actions.xml` does the equivalent for item use. Read the registration and target script together before editing. NPCs, spells, equipment and events have their own registration formats and directories.

In Lua, `--` starts a single-line comment, quoted text is a string, `true` and `false` are booleans, and tables use `{ }`. In XML, `<!-- ... -->` marks an inactive comment, while `<tag key="value"/>` is an active entry. Do not remove comment markers from examples without checking their IDs, permissions and dependencies. Item IDs, action IDs, unique IDs and player storage keys are different identifiers; search their existing uses before assigning one. Avoid publishing database or account passwords in scripts, comments, examples or logs.

Shared helpers in `data/lib` can affect multiple systems. After changing only those libraries, use `/reload libs`; it reloads the libraries, not all system XML registrations. Reload the appropriate system if its registration or script also changed, or restart. Commands are typed in the **game client** by an authorized character; they are not shell commands. See the [reload reference](COMMANDS.md#reload-commands) and verify the result in the log.

For a practical trace, find the existing `online.lua` registration in `data/talkactions/talkactions.xml`, then read `data/talkactions/scripts/online.lua`. Its `onSay` receives the invoking creature ID, command words, parameter and channel; it builds a list and uses `doPlayerPopupFYI` to show the result. Shared helpers such as `checkExhausted` are resolved outside that script. When changing a helper, find its other callers and test their behavior too. Do not treat `cid`, an item UID or an action ID as interchangeable values.

To follow an item-use action, search `data/actions/actions.xml` for `other/changegold.lua`, then open `data/actions/scripts/other/changegold.lua`. The registration names item IDs `2148`, `2152` and `2160`; the script's `onUse` looks up the used coin, checks its count and calls item functions to transform it or deliver change. Read return values and error handling before editing the script. In a separate world, try both a complete stack and a single higher-value coin, then check the resulting items and log; do not duplicate the registration.

Text inside Lua quotes is a message or other string, not a directory name or function. Change a player-facing sentence only after checking how it is assembled and whether it contains values supplied by the script. Keep function names, XML attributes and placeholders unchanged unless their implementation is deliberately being changed. For example, changing `!online` in `talkactions.xml` changes the registered command, while editing the popup text in `online.lua` changes what the player reads.

### Signs and readable text

The item definitions include signs, for example IDs 1429–1434 in `data/items/items.xml`, with `allowDistRead`. That attribute concerns reading from a distance; it is not a substitute for checking whether the item is readable or writable and where its text comes from. Map-placed text and script-assigned text are separate concerns. In `data/actions/actions.xml`, the existing text action for IDs 1957, 7722 and 10122 points to `other/text.lua`, which sets text through `doSetItemText`. Inspect the actual item and its action before adding another registration. Test reading, writing where allowed, logout and map or item persistence in a disposable world; do not assume every sign uses this script.

## 8. NPCs: classic and catalogs

Both styles use individual definitions; do not create or depend on a global `npc.xml`. A classic NPC definition is in `data/npc`, its script normally in `data/npc/scripts`, and common helpers in `data/npc/lib`. NPC definitions can also be loaded from `mods/npc`. For example, `Hunter Merchant.xml` uses `hunter_merchant.lua`; its item list and fixed prices are maintained in the Lua script. The merchant buys creature products from players.

Catalog NPC definitions are in `data/npc/catalogs`; shared interaction XML is in `data/npc/catalogs/lib`, shared Lua helpers in `data/npc/catalogs/scripts`, and NPC-specific event scripts in its `events` subfolder. See the catalog examples and [NPC catalog overview](README.md#npc-catalogs). Shop item tables should identify the real item name alongside the ID; check `items.xml` for names and keep prices explicit.

For example, `data/npc/catalogs/merchant glut.xml` includes `merchant_catalog.xml` from the catalog library. Compare that definition with `Hunter Merchant.xml` and its Lua script to see the two styles; changing a shared catalog include can affect more than one NPC.

Choose one definition/name for the NPC used by the map spawn. After editing definitions or catalog helpers, `/reload npcs` or restart; if `data/lib` also changed, reload libraries first. Test greeting, conversation focus, trade, prices, cancellation and walking away.

For Hunter Merchant, locate the NPC XML and the `creatureProducts` table in its Lua script. Each listed product uses a readable name, item ID and fixed price; compare names and IDs to `items.xml` before editing, and verify that the price is the amount the NPC pays the player. For a catalog NPC, find the `<include>` and relevant interaction in its individual definition, then inspect the shared file before editing: a shared change can affect several NPCs. Confirm the NPC name in the map's spawn file and check the log for missing scripts or invalid items. Say `hi`, try the offered dialog and trade, close the shop, then move out of range and return to check focus handling.

### Follow an NPC conversation

Use a test character and an NPC that is actually present in the world. The following examples describe the existing files; they are not instructions to add a second NPC or registration.

1. For the classic Hunter Merchant, open `data/npc/Hunter Merchant.xml`. Its `script` attribute identifies `hunter_merchant.lua`, and `message_greet` is the greeting shown to the player. The `|PLAYERNAME|` token is a placeholder, not a literal character name to replace in the XML. The greeting directs players to `trade`.
2. Open `data/npc/scripts/hunter_merchant.lua` and find `creatureProducts`. Each entry contains an item name, server ID and fixed price. `registerBuyOffer(creatureProducts)` registers these as items the NPC buys from players; do not mistake that for a list of products the NPC sells. Verify an item's name and ID in `data/items/items.xml` before changing a price or entry.
3. For the catalog example, open `data/npc/catalogs/merchant glut.xml`. Its `<include file="merchant_catalog.xml"/>` refers to `data/npc/catalogs/lib/merchant_catalog.xml`. The individual NPC's `hi` interaction has `focus="1"`; its `bye` interaction has `focus="0"`. The response contains tokens such as `|NAME|` and suggested keywords such as `{wares}`; preserve their syntax when editing the surrounding message.
4. In the test client, approach the intended NPC, say `hi`, then follow its actual greeting: use `trade` for Hunter Merchant or `wares` for Merchant Glut. Check the displayed offer and price, close the trade window, say `bye`, and try again after walking out of range. Verify focus and the server log as well as the visible text.
5. After changing an NPC definition, its script or a catalog helper, use `/reload npcs` or restart the world. If `data/lib` also changed, reload libraries first. Shared catalog includes can affect multiple NPCs, so test each NPC that uses a changed include.

## 9. Talk actions and mods

Talk-action permissions belong in `data/talkactions/talkactions.xml`; staff commands and player commands are registered separately. The `value` identifies the script, and group/access settings control who can invoke it. A command that acts on a character should accept a target parameter rather than hardcoding a name. Verify the actual loader semantics and permission examples in [Commands reference](COMMANDS.md), rather than assuming an XML range enforces a maximum.

The talkaction commands formerly implemented directly in the server now use Lua scripts. Their registration remains in `talkactions.xml` or an enabled mod, while the server handles lookup, permission checks and script execution. Changes to a Lua command may require a talkaction reload; changes to server-side bindings require a rebuild and restart.

Mod XML files directly inside `mods` are loaded as modules. `mods/disable` is not loaded by that top-level scan. A mod may register multiple event types or include Lua in its XML: inspect the entire file and avoid duplicating a core registration. `/reload talkactions` also reloads registered mods for that system; `/reload mods` reloads several core modules as well as mods. Review the [reload reference](COMMANDS.md#reload-commands), log messages and in-game permissions after a change.

To diagnose a command, search its exact words in `talkactions.xml` and enabled top-level mods, identify the registered script and check group/access and channel attributes. Test with both an authorized and an unauthorized character. A successful load message does not establish that the command's effects or permissions are correct; exercise invalid parameters and check the result after reconnecting when the command changes persistent state.

## 10. Building and debugging

Use the [build guide](BUILD.md) for the branch, dependencies and detailed Windows, Linux and WSL steps. Windows dependencies are supplied in the Windows SDK; Linux uses its own bundled Asio and system packages. Do not copy Windows libraries into a Linux build. `!software` reports build and dependency information for the running binary; it does not report the database server version.

| Component | Purpose and where to check it |
|---|---|
| Standalone Asio 1.32.0 | Networking headers supplied separately for Windows and Linux. |
| Lua 5.5 | Runs server scripts; Windows uses the SDK and Linux uses its system development package. |
| pugixml 1.16 | Reads XML on Windows; Linux uses its system package, whose installed version must be checked separately. |
| MySQL/MariaDB connector | Connects the server to the database; its client library version is not the database server version. |
| MPIR on Windows / GMP on Linux | Platform-specific arithmetic dependency. |
| zlib and Dear ImGui | Windows build dependencies; Dear ImGui supplies the administration interface. |

Windows links the Microsoft runtime using `/MT`. The current CMake executable was checked for direct DLL imports; see the [Windows build requirements](BUILD.md#windows-requirements) for what that check establishes and how to inspect a particular binary. Do not replace SDK files or update a library in isolation on a production installation: verify platform compatibility, rebuild and test. The build guide includes package checks, CMake presets and executable locations.

For beginners on Windows, install the prerequisites listed in the build guide, open the repository folder in Visual Studio for CMake configuration, or use its documented Developer PowerShell commands from the repository root. On Linux, install the guide's system packages and run the documented Linux CMake preset from the same root. Check the actual configure and build output, not merely an old executable's presence. Keep platform dependencies separate and follow the guide for the appropriate output path and runtime requirements.

For breakpoints, the matching Debug executable and PDB, dump files, and how to attach without changing the working directory, see [Source and Debugging Tutorial](SOURCE_DEBUGGING.md). A successful build or an isolated test does not replace checking login and game behavior in a test world.
