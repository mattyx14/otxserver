# OTX Server 2 Documentation

This directory is the documentation index for OTX Server 2. The server supports Windows x64, native Linux x86-64, and Ubuntu through WSL. Links are relative to the repository so they also work when browsing on GitHub.

If you are new to the project, start with **Getting started** and follow the guides in order. Building creates an executable; it does not create the database or start a world. If you already have a server, back up its files and database before trying changes, and use a separate test environment first.

## Getting started

1. [Build the server](BUILD.md) — platform requirements, libraries, CMake, the traditional Windows solution and the legacy Linux Makefile.
2. [Prepare a database](MYAAC.md) — MySQL/MariaDB, backups, the clean-install schema and optional MyAAC integration.
3. [Start a standalone world or multiworld environment](LOGIN_SERVER.md) — configuration, Windows GUI and console, world startup and shutdown.
4. [Learn administration and content](SERVER_TUTORIAL.md) — game systems, configuration, scripts and where to find their files.
5. [Explore the sources and debugger](SOURCE_DEBUGGING.md) — implementation areas, tracing, breakpoints, matching symbols and crash dumps.

## Guides by topic

| Topic | Tutorial and related reference |
|---|---|
| Repository folders and content organization | [Data and mods layout](SERVER_TUTORIAL.md#1-find-the-right-folder); [scripts and notation](SERVER_TUTORIAL.md#7-scripts-libraries-and-notation). |
| Houses and depots | [Houses and depots](SERVER_TUTORIAL.md#2-houses-and-depots); [house commands and transactions](COMMANDS.md#house-commands). |
| Cast and Account Manager | [Cast and Account Manager](SERVER_TUTORIAL.md#3-cast-and-account-manager); [Cast commands](COMMANDS.md#cast-commands); [Cast module settings](../mods/module-cast-system.xml). |
| Items, equipment, movements and actions | [Equipment movement migration and item definitions](SERVER_TUTORIAL.md#4-items-equipment-and-movements); [item format and equipment reference](ITEM_CONFIGURATION.md#equipment); [crafting actions](#crafting-actions). |
| Outfits | [Outfit modes and addons](SERVER_TUTORIAL.md#5-outfits); [Lua outfit configuration](../data/lib/108-outfit_attributes.lua); [XML definitions](../data/XML/outfits.xml). |
| Multiworld and database | [Worlds and database overview](SERVER_TUTORIAL.md#6-worlds-and-database); [Login Server setup](LOGIN_SERVER.md); [database setup](MYAAC.md). |
| NPCs and monsters | [Classic and catalog NPCs](SERVER_TUTORIAL.md#8-npcs-classic-and-catalogs); [NPC catalog reference](#npc-catalogs); [monster ranged attacks](monster-ranged-hit-chance.md); [monster loot names](#monster-loot-names). |
| Talk actions, mods and reloads | [Talk actions and mods](SERVER_TUTORIAL.md#9-talk-actions-and-mods); [commands reference](COMMANDS.md); [reload commands](COMMANDS.md#reload-commands). |
| Compilation and libraries | [Building and dependencies overview](SERVER_TUTORIAL.md#10-building-and-debugging); [build guide](BUILD.md). |
| Sources, network, serialization and debugging | [Source map](SOURCE_DEBUGGING.md#2-source-map-and-important-behavior); [Visual Studio debugger](SOURCE_DEBUGGING.md#4-attach-the-visual-studio-debugger-on-windows); [crash dumps](SOURCE_DEBUGGING.md#5-investigate-a-crash-dump). |
| Item maintenance and training | [Stackable items](#stackable-items); [duplicate item serials](#duplicate-item-serials); [offline training statues](#offline-training-statues). |

All game commands in the command reference are entered in the game client, not the server console. Stop the relevant server processes and back up existing databases before database maintenance; the clean-install schema is destructive.

## Reading names and examples

Paths beginning with `data`, `mods`, `sources` or `schemas` are relative to the repository root. Slash direction in a documentation link follows GitHub conventions; in a Windows terminal use the Windows path shown in that guide. Code blocks are examples: read the surrounding explanation, replace the indicated placeholders and never copy credentials from another installation. Backticks identify a literal name or value; they are not part of what you type.

The guides distinguish a **command** typed by a player in the game client, a **console command** typed in the server window, and a **shell command** entered in PowerShell or a Linux terminal. They are not interchangeable. An NPC conversation is typed in the game client near the NPC; a server setting belongs in its named configuration file.

## Reference topics on this page

- [Reading names and examples](#reading-names-and-examples)
- [Repository configuration](#repository-configuration)
- [NPC catalogs](#npc-catalogs)
- [Crafting actions](#crafting-actions)
- [Stackable items](#stackable-items)
- [Duplicate item serials](#duplicate-item-serials)
  - [Reviewing duplicates on Windows](#reviewing-duplicates-on-windows)
- [Monster loot names](#monster-loot-names)
- [Offline training statues](#offline-training-statues)
- [Documentation scope](#documentation-scope)

## Repository configuration

- Main configuration: [`config.lua`](../config.lua)
- Multiworld registry: [`data/XML/servers.xml`](../data/XML/servers.xml)
- Windows and Linux build configuration: [`CMakeLists.txt`](../CMakeLists.txt) and [`CMakePresets.json`](../CMakePresets.json)
- Traditional Linux/WSL Makefile: [`sources/Makefile`](../sources/Makefile)
- Database schema: [`schemas/mysql.sql`](../schemas/mysql.sql)
- Project license: [`LICENSE`](../LICENSE)

## NPC catalogs

Traditional NPC definitions remain in `data/npc`, with their shared Lua helpers in `data/npc/lib` and scripts in `data/npc/scripts`. NPCs using shared XML interactions, such as Merchant Glut and Mailman Maily, are defined directly in `data/npc/catalogs`. Their included interaction XML files are in `data/npc/catalogs/lib`. Shared catalog Lua helpers are loaded from `data/npc/catalogs/scripts`; NPC-specific event scripts are in `data/npc/catalogs/scripts/events` and are loaded only by their NPC definitions.

The traditional `The Oracle` remains available for the existing map spawn. The two XML alternatives are named `The Catalog Oracle` and `The Catalog Oracle II`; add either name to a spawn to use it. Both catalog oracles offer the current map's Varak and Rhyves choices.

Helmut lists enabled instant and conjure spells for the player's current vocation, including promotions. Say `spells`, use `spells 2` and later page numbers to browse, and say a spell's full name or words for its requirements. Spells that do not require learning are not sold. For spells configured to require learning, the estimated training price is 25 gold per required level, rounded to the nearest 50 gold with a minimum of 100 gold; these are server-specific estimates, not official Tibia prices. The player must confirm the quoted price. Catalog conversations time out after five minutes of inactivity, like traditional NPC conversations.

Bankman Billy uses the same bank library as the Banker in `mods/npc`. Say `help` for balance, deposit, withdrawal, transfer and coin-change instructions; transactions require confirmation, and coin changes are limited to 100 units per request. Ruby offers travel to Rhyves and Jorvik and trades brass equipment; say `trade` for her prices.

After changing NPC definitions, interactions, or catalog helpers, use `/reload npcs` or restart the server to reload them. If `data/lib` also changed, use `/reload libs` before `/reload npcs`, or restart the server.

## Crafting actions

Riona sells a saw for 95 gold. Use it on wood to make wooden ties. Use a scythe on harvestable sugar cane to collect a bunch of sugar cane. Donald sells flour, baking trays, and garlic alongside his existing food selection. Wheat can be ground into flour at any of the four millstone orientations. Combine flour with water or milk to make bread or cake dough; combine cake dough with a chocolate bar to make chocolate dough. Holy water and flour make holy water dough, which can be combined with garlic for garlic dough. Bake the dough on an oven, or put garlic dough on a baking tray and bake it into twelve garlic cookies. If inventory delivery is unavailable, a resulting item is placed at the player's feet when possible. Reload actions and NPCs, or restart the world, after changing these scripts.

Donald also sells juice squeezers and empty special flasks. Use a squeezer on a supported fruit or vegetable while carrying an empty special flask to fill it with juice; coconuts produce coconut milk.

An obsidian knife can also carve the available ice cubes into an ice mammoth or shape a piece of marble into a statue. An unsuccessful carving attempt destroys the material. The existing mutated pumpkin corpse rewards retain their configured probabilities; restart the world after changing corpse item definitions.

A large seashell closes 60 seconds after use, allowing another player to open it. Each player still has a separate 20-hour cooldown. Restart the world after changing item definitions.

## Stackable items

Compatible items are combined when they are delivered to a container or moved onto another stack, up to 100 items per stack. Items with different IDs, charges, or other attributes stay separate. Storage serials do not prevent otherwise identical items from stacking. Actively decaying items stay separate so their individual timers are preserved; splitting such a stack retains its existing decay schedule. Unique items cannot be merged or split.

## Duplicate item serials

New item serials use a longer random format, but the database does not guarantee their uniqueness across all storage tables; existing serials are retained. At world startup, the server reports repeated serials in the console and appends their locations to `anti_dupe.log`. For player storage it identifies the player by name, ID, account ID, and world; for a house it identifies the current owner, or the current guild leader for a guild hall, as well as the house and guild. The current house owner is not necessarily the owner of every item in the house. Missing owners are reported as unavailable. It also reports how many rows have serials of zero or one character, which cannot be checked for duplicates this way. A repeated serial is a warning, not proof that any particular row is an illegitimate copy or that a player is responsible: old collisions or interrupted transfers may also produce matches. The server does not automatically delete matching items.

When player inventory, depot, inbox, or house items are saved, a missing or empty serial is generated before the item attributes are written. If a nonempty serial in saved attributes disagrees with the database column during loading, the server warns and keeps the column value. Existing nonempty serials, including older formats, are preserved.

### Reviewing duplicates on Windows

1. Stop **all** worlds, the Login Server, older server versions, and every external application that can write to the same database. Make a database backup. Database locks coordinate updated OTX instances only; they cannot prevent writes by older servers or external tools.
2. The database account needs `SELECT` and `TRIGGER` privileges granted directly on the whole database or globally, so the review can inspect all foreign keys and triggers; permissions inherited only through roles are not sufficient for this check. It also needs permission to create and write the audit table and delete the selected item rows. In `config.lua` at the repository root, set `serialReviewMode = true`, then start the server from that directory. The server enters maintenance without loading a world or opening player services. In the main administration window, choose **Start review** only after completing step 1.
3. The review panel lists all matching locations and displays the selected row first. Choose **Keep** to leave that row, **Delete** and then **Confirm delete** in the same panel to remove it, or **Stop review** to finish without further changes. **Delete player duplicates** instead previews the pending duplicate rows attributed to the selected player across serials. Review the complete list, then choose **Delete listed rows** and **Confirm delete**, or cancel. Repeat for another player if needed. Rows previously kept are not included, and at least one copy of each serial remains. An unidentified player cannot be selected for a batch. A matching serial alone does not establish that an item is illegitimate. The current house owner or guild leader is not necessarily the person who placed the item.
4. The server checks that every row in the relevant serial group still matches, preserves at least one copy, and saves the complete deleted row and owner details in the InnoDB table `otx_serial_review_audit` in the same transaction. An item containing child rows is kept and must be investigated separately. A player batch commits each row separately: an error can stop it after some rows have already been deleted and audited. Serial values of zero or one character cannot be reviewed this way. Errors stop the review; if a commit fails, inspect the audit table and the original location before retrying because the outcome may be uncertain.
5. After the review closes, set `serialReviewMode = false` before starting normally. The review requires the Windows administration GUI; do not use `--console`. If the GUI is unavailable, the review stops without deleting items.

Review every inventory, depot, or tile location, including its `SID` and parent `PID`, alongside related item and transfer records. These row identifiers can change when items are saved; do not rely on an old report after the world resumes.

## Monster loot names

Monster XML loot entries may use an item name from `data\items\items.xml`, for example `<item name="gold coin" countmax="20" chance="40000"/>`. Names are matched case-insensitively. If a name is missing or belongs to more than one item ID, the entry is rejected with a warning; use the intended `id` instead for ambiguous names. `names` also accepts semicolon-separated alternatives, all of which must resolve uniquely. Existing `id` and `ids` entries remain supported.

## Offline training statues

In the map editor, set action ID `57321` on each statue intended as a training station. This action ID is reserved for offline training. Only these server item IDs are supported: `1444` (sword), `1449` (axe), `3705` (club), `3739` (distance), and `1448` (magic). Leave decorative statues without that action ID; an item in a container cannot be used as a station. Save the map and restart the world after editing it. The included map's inspected statues do not have this action ID, so stations must be placed or marked before players can use them.

A player must be premium, including free premium or an always-premium group, and must be able to leave combat and log out from the current tile. `savePlayerData` in `config.lua` and saving for that player must be enabled. Using the station logs the player out; training is calculated on the next login after at least ten minutes offline, using the available training time and `rateSkillOffline` or `rateMagicOffline`. The server stores `offlinetraining_time` (seconds), `offlinetraining_skill`, and `lastlogout` in the `players` database table and saves skill progress through the normal player save. The fresh database schema already contains these columns; verify an older database has them before using this feature.

## Documentation scope

The supported multiworld setup is defined by `data/XML/servers.xml` and the runtime arguments `--login-server` and `--world-id=N`.
