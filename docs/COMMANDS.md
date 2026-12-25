# In-Game Commands Reference

[Documentation index](README.md) | [Server administration and content tutorial](SERVER_TUTORIAL.md)

This guide describes the commands registered in `data\talkactions\talkactions.xml` and the enabled mods directly inside `mods`. Files in `mods\disable` and commented-out registrations are not active commands. Some commands depend on configuration or game state.

Talkaction commands previously implemented directly in the server now use Lua scripts. The server still handles command lookup, configured access and execution; core registrations point to `data\talkactions\scripts`, while enabled mods may register their own Lua commands.

The command list can also be opened in game:

- `!commands` shows player commands and, for authorized staff, a separate section of administrative commands.

The in-game lists omit hidden commands, including several guild-channel commands documented below. They also list only words beginning with `!` or `/`, so the house phrases are not included. Use the command prefix and spelling exactly as shown. Staff commands require the access and group permissions configured in `data/talkactions/talkactions.xml`.

Type these commands in the game client, not in the server console or a system terminal. In the examples, replace names, IDs, prices, and coordinates with the values you need. Text between `<` and `>` is required; text between `[` and `]` is optional. Do not type the brackets themselves.

For a safe first check, sign in with a test character, open the default game chat and type `!commands` followed by Enter. Choose a command from the list that your character is allowed to use. For example, `!online` displays the visible players; it does not require you to enter a target. If a command is absent or rejected, check the exact words, the character's permissions, the registration and the server log before changing anything. Use a disposable world and a backup for commands that create, remove or change persistent data.

Many commands have a cooldown. When a remaining-time message appears, wait for that time before trying again. Durations and costs can change with configuration.

Unless a channel is specified, use the default chat channel. Registrations without a channel restriction can also be handled in other channels. Guild-channel entries explicitly require channel ID `0`; hidden means omitted from the general command list, not unrestricted. Registered talk actions also have a general one-second exhaustion condition unless the character has the no-exhaustion flag, and ordinary players are subject to the configured custom-action delay. The Account Manager character cannot execute talk actions. Additional script checks and cooldowns still apply.

In `config.lua`, `commandCooldownSeconds = 2` sets the cooldown duration for general commands that previously used ten seconds, including `!commands`, information commands, house commands, `!tradeoff`, `!war`, `!balance`, `/spy`, and `!gc`. Use a non-negative whole number of seconds; `0` disables this cooldown. Each command and character retains its own timer. Changing the setting affects new timers; an existing timer retains its original expiry. Setting it to `0` ignores existing timers without clearing them, so an unexpired timer applies again if the setting is re-enabled. Other system-specific waits, such as `!saveme`, `!changename`, and cast controls, remain separate. After editing the setting, use `/reload config`; when first installing the updated scripts and libraries, use `/reload config`, `/reload libs`, and `/reload talkactions` in that order, or restart the server.

## Contents

- [Player commands](#player-commands): information, reset, AutoLoot, and offline trade.
  - [Software and build information](#software-and-build-information)
  - [AutoLoot examples](#autoloot-examples)
  - [Offline trade examples](#offline-trade-examples)
- [House commands](#house-commands): reservations, sales, access, and protection.
  - [Buy a free house](#buy-a-free-house)
  - [Sell a house to the server](#sell-a-house-to-the-server)
  - [Sell a house to another player](#sell-a-house-to-another-player)
  - [After the Global Save](#after-the-global-save)
- [Guild commands](#guild-commands): membership, ranks, permissions, wars, and funds.
  - [Set or remove a guild nickname](#set-or-remove-a-guild-nickname)
  - [Manage guild ranks](#manage-guild-ranks)
  - [Guild message of the day](#guild-message-of-the-day)
  - [Disband a guild](#disband-a-guild)
  - [Transfer guild leadership](#transfer-guild-leadership)
  - [Guild wars and balance](#guild-wars-and-balance)
- [Staff commands](#staff-commands): world, moderation, saves, and reloads.
  - [Items, creatures, and world tools](#items-creatures-and-world-tools)
  - [Server and player administration](#server-and-player-administration)
	- [Editing the thing in front: `/attr` and `/edition`](#editing-the-thing-in-front-attr-and-edition)
  - [Save and shutdown](#save-and-shutdown)
  - [Reload commands](#reload-commands)
- [Enabled mod commands](#enabled-mod-commands): premium, character settings, guild tools, and cast.
  - [Cast commands](#cast-commands)

## Player commands

The player entries are written with `access="0-3"` in XML. The current loader accepts a single integer, not a range, so this value does not impose an upper access limit: the default minimum access remains 0. Script restrictions, channel requirements and game state still apply. The staff registrations separately require both group ID 4 and minimum access 3; group 4 is an exact group restriction, not a minimum group number. Staff uses are logged.

| Command | Usage | Purpose |
|---|---|---|
| `!autoloot` | `!autoloot`, `!autoloot on`, `!autoloot add, item name` | Displays or changes AutoLoot settings through Lua; the server retains item, limit and persistence operations. |
| `!reset` | `!reset` | Performs a reset in a protection zone if the system is enabled and the configured requirements are met. |
| `!resetcheck` | `!resetcheck` | Displays reset information for the character. |
| `!tradeoff` | `!tradeoff`, `!tradeoff add, 1000`, `!tradeoff info, 123` | Shows help or manages offline trade offers. |
| `!frags` | `!frags` | Displays the character's frag information when the frag handler is enabled. |
| `!online` | `!online` | Shows up to 15 visible players, sorted by descending level, and the number of additional visible players. GM and ghost visibility depend on configuration and the viewer's privileges. |
| `!uptime` | `!uptime` | Displays server uptime. |
| `!serverinfo` | `!serverinfo` | Displays server information. |
| `!commands` | `!commands` | Shows player commands and permitted administrative commands in separate sections. |
| `!pvp` | `!pvp` | Displays the current world PvP type. |
| `!software` | `!software` | Displays the running server's identity, build information and dependency versions in the client console; see below. |

`!resetcheck` has its own two-second cooldown, independently of whether reset is enabled. `!reset` checks `resetSystemEnable`, a protection zone, the configured maximum and the next required level before applying the reset and saving the character. If `resetUseBackLevel` is enabled, the character's level is returned to the configured `resetBackLevel`. Consult the reset configuration before using it: this changes the character. `!frags` requires `useFragHandler`; `advancedFragList` selects the detailed popup instead of the simpler console output. `!serverinfo` reports rates and protection level; when stages are enabled its experience rate is calculated for the character. Reload the relevant scripts after configuration changes to refresh values captured when scripts load.

### Software and build information

Use `!software` in the game client. It prints the server name, full version including the minor version, codename and developers; pointer-width architecture, operating system, compilation date and time, and compiler; and the standalone Asio and pugixml **header** versions plus the Lua **runtime** major/minor version. It also reports the database client and GMP or MPIR runtime versions. Windows builds report the zlib runtime version, and builds with the Windows GUI report the Dear ImGui header version. These are client-side library versions, not the database server version. The current source identifies itself as `OTX Server 2.20.0`, codename `ZNX Eclipsium`; an older running binary may report different values. The timestamp is when the software-information code was compiled, not the current time or necessarily the last link time. Header versions describe what the binary was built against; this command does not detect or report a separate XML runtime version. Actual values depend on the running binary and environment; do not assume they match another build. This command uses the configured general command cooldown.

Reload talk actions or restart the server after changing the registration or scripts. Changes to the native software-information functions require rebuilding and restarting the server.

### AutoLoot examples

- `!autoloot on` or `!autoloot off` enables or disables collection.
- `!autoloot add, dragon ham` adds an item; `!autoloot remove, dragon ham` removes it. Several item names can be separated by commas.
- `!autoloot list` or `!autoloot lista` shows the list; `!autoloot clear` or `!autoloot clean` removes all entries.
- `!autoloot money, bank` or `!autoloot money, bag` selects where collected money goes.

AutoLoot must be enabled in the server configuration; when disabled, every form of the command reports that it is disabled instead of showing or changing settings. Available slots depend on the configured free and premium limits. A non-premium character cannot enable AutoLoot after reaching the configured free-slot limit; premium status bypasses that activation check and uses the configured premium-slot limit.

### Offline trade examples

Place the item in the arrow slot before creating an offer. The command displays the offer ID, which is needed for the other actions.

| Command | Use |
|---|---|
| `!tradeoff add, 1000` | Offer the item in the arrow slot for 1,000 gold. |
| `!tradeoff add, dragon ham, 5` | Offer the item in exchange for five dragon hams. The requested quantity is for a stackable item. |
| `!tradeoff active` | List your own active offer IDs. |
| `!tradeoff info, 123` | Inspect offer ID 123. |
| `!tradeoff buy, 123` | Buy offer ID 123. |
| `!tradeoff remove, 123` | Cancel your own offer ID 123. |

The current script limits each character to 10 offers and a gold price of 2,000,000,000. It rejects certain configured items and attributes. A listed container cannot contain another container that itself contains items. When an offer is bought or cancelled, the script sends its item by parcel to the recipient's depot; gold sales credit the seller's bank balance. Trade-off uses the shared configured cooldown with its own timer, separate from house sales.

## House commands

The two-word house spells use the configured `word-spaced` syntax:

| Command | Usage | Purpose |
|---|---|---|
| `alana res` | `alana res` or `alana res cancel` | Face a free house door to reserve a purchase, or face the same door to cancel your reservation. Ownership is assigned at the next Global Save. |
| `alana grav` | `alana grav`, `alana grav <buyer>, <price>`, `alana grav accept, <seller>`, `alana grav cancel` | Schedule a sale to the server, offer a sale to a player, accept an offer, or cancel your own sale. |
| `alana sio` | `alana sio [player]` | Kick a player from a house, subject to house access rights. With no name, or if the name cannot be resolved, leave the current house yourself. |
| `aleta grav` | `aleta grav` | Edit the access list of the house door in front of you, subject to house access rights. |
| `aleta sio` | `aleta sio` | Open the guest access list. |
| `aleta som` | `aleta som` | Open the sub-owner access list. |
| `alana som` | `alana som` | The owner, or the guild leader for a guild hall, gives up the house; pending transactions can prevent this. |
| `!houseprotect` | `!houseprotect [on\|off]` | Toggle house protection, or explicitly enable or disable it. When enabled, invited players from other accounts cannot use items on house tiles or move items on those tiles, including items in ground containers. Requires `houseProtection` in `config.lua` and ownership, except for GMs with the game-master privileges flag. |

### Buy a free house

1. Stand next to a free house door, turn toward it, and say `alana res`.
2. The price is reserved immediately from your **bank balance**, not from coins in your inventory. The house remains unowned until the next Global Save completes the purchase.
3. To cancel before the Global Save, face the same door and say `alana res cancel` after the configured command cooldown. Repeating `alana res` also cancels the reservation. The reserved payment is returned to your bank balance.

House buying, the bank system, player saving, and the daily Global Save must be enabled. Normal houses also follow the configured premium, minimum-level, ownership, and account limits. These requirements are checked again at the Global Save; if they are no longer met, the reservation is cancelled and refunded when it can be safely updated. To buy a guild hall, the buyer must be the guild leader and the guild must not already own a hall. A house with an active auction cannot be purchased this way. A normal `/save` does not complete a reservation.

### Sell a house to the server

1. The owner stands **inside the house** and says `alana grav` without a player name or price.
2. The sale remains pending until the next Global Save. The server pays the house's current configured price minus `houseSaleCommissionPercent` in `config.lua`; for example, 10% commission on a 50,000-gold price pays 45,000 gold.
3. Before the sale is applied, the seller may say `alana grav cancel` to cancel it. The seller does not need to be inside the house to cancel.

### Sell a house to another player

For example, if Bob owns the house and Alice is the buyer:

1. Bob stands inside the house while Alice is online and says `alana grav Alice, 50000`.
2. Alice receives the offer and says `alana grav accept, Bob`. Alice does not have to stand inside or near the house. The agreed 50,000 gold is reserved from Alice's bank balance immediately.
3. The ownership change, payment to Bob, and delivery of Bob's belongings happen at the next Global Save. Before then, Bob can say `alana grav cancel`; an accepted buyer's reserved payment is returned.

The buyer must satisfy the applicable ownership, account, premium, level, or guild-hall requirements. The price must be a positive whole number of gold, no greater than 9,007,199,254,740,991. Only the seller can cancel the sale. An unaccepted offer remains pending until cancelled or until the house ownership checks reclaim the house; an accepted sale remains protected for Global Save processing. Guild leaders with both a personal house and a guild hall select which one to sell by standing inside it. Each character has a separate house-sale timer using the shared configured cooldown.

Buying, selling and leaving use separate cooldown timers. `alana sio` and the `aleta` access-list commands do not have a command-specific cooldown, although general talk-action restrictions still apply.

### After the Global Save

The previous owner receives the sale payment in the bank and portable belongings in backpacks in the `house inbox` at the depot. The house inbox cannot be opened when empty. The depot switch reports house inbox items separately from depot items and mail deliveries; its item count includes containers and their contents, including the delivery backpacks currently in the box. Deliveries that do not fit remain in a persistent queue until space is available and are not included in the box count. Nonportable decorations added by players are removed; original map fixtures and beds remain. House access lists are cleared.

Characters whose saved positions are inside the sold house are moved to their own town's temple, including the buyer, guests, and characters already offline. If a sale conflicts with changed ownership or buyer requirements, the reserved payment is refunded when it can be safely updated. Database, save, delivery, or invalid temple errors are logged and can stop the world rather than continue with an uncertain transaction.

During a Global Save, players are disconnected and new logins are blocked while the server saves and processes house transactions. Depending on `shutdownAtGlobalSave`, the world then reopens or shuts down. Do not run `schemas\mysql.sql` on an existing database: it is a clean-install script that drops tables.

## Guild commands

Open the guild channel and type `!guildcommands` to see the commands available to your guild rank and their usage in a popup. Use `!guildcommands 2` and subsequent page numbers to see the rest. When the leader or a vice-leader opens the guild channel, a separate message lists the commands on each page. This index does not change the guild's message of the day. The separate `!commands` command lists general player and permitted staff commands.

| Command | Usage | Purpose |
|---|---|---|
| `!guildcommands` | `!guildcommands [page]` | Shows a page of guild-channel commands and usage. |
| `!createguild` | `!createguild <name>` | Creates a guild if in-game guild management is enabled and the name, level, and premium requirements are met. |
| `!joinguild` | `!joinguild <guild>` | Joins the named guild if in-game guild management is enabled and the player has been invited. |
| `!disbandguild` | `!disbandguild`, `!disbandguild confirm` | Shows the warning or permanently disbands your guild after confirmation; only its leader can do this. |
| `!disband` | `!disband` | Directs the leader to the `!disbandguild confirm` command; does not disband the guild itself. |
| `!leave` | `!leave` | Leaves the guild; members and vice-leaders can use this in the guild channel when not at war. |
| `!setmotd`, `!cleanmotd` | `!setmotd <message>`, `!cleanmotd` | Sets or clears the guild's message of the day in the guild channel; only its leader can do this. |
| `!passleadership` | `!passleadership <character>` | Transfers leadership to a vice-leader, whether online or offline, in the guild channel. |
| `!invite`, `!revoke` | `!invite <character>`, `!revoke <character>` | Invites a character or revokes an invitation; leaders and vice-leaders can use these in the guild channel. |
| `!promote`, `!demote` | `!promote <character>`, `!demote <character>` | Changes a member to vice-leader or a vice-leader to member; only the leader can do this in the guild channel. |
| `!kick` | `!kick <character>` | Removes a lower-ranked member from the guild; only the leader can do this in the guild channel. |
| `!nick` | `!nick <character>, <nickname>`, `!nick <character>,` | Changes or removes a lower-ranked member's guild nickname; leaders and vice-leaders can also change or remove their own. |
| `!setrankname` | `!setrankname <name>` | Creates a rank with member permissions. Only the leader can do this in the guild channel. |
| `!ranks` | `!ranks [page]` | Lists the guild's ranks, permission levels, and member counts. |
| `!rankorder` | `!rankorder <member rank>, <member position>` | Changes the order of member ranks only; leader only. |
| `!members` | `!members [page]` | Lists guild members by rank and level with their vocations and guild nicknames. |
| `!setrank` | `!setrank <character>, <rank>` | Moves a member or vice-leader to a member rank; only the leader can do this. |
| `!renamerank` | `!renamerank <old name>, <new name>`, `!renamerank <old name>,` | Renames a rank or restores its default name; only the leader can do this. |
| `!deleterank` | `!deleterank <rank>`, `!deleterank <rank>, <replacement>` | Deletes an empty rank; default and vice-leader ranks require an empty replacement. |
| `!war` | `!war invite, <guild>[, frags, payment, days]`, `!war accept, <guild>` | Manages guild war invitations and endings. |
| `!balance` | `!balance`, `!balance donate <amount>`, `!balance pick <amount>` | Shows or changes the guild balance. |

Guild creation requires InnoDB for the `guilds`, `guild_ranks`, and `players` tables and the default guild-rank trigger. The server creates the guild, its ranks, and its leader in one transaction. If the commit cannot be verified, do not retry; contact an administrator and inspect the database before restarting the world.

To create a guild, write `!createguild Knights` in the default channel, replacing `Knights` with the desired name. A leader or vice-leader can invite a character by writing `!invite Character Name` in the guild channel. The invited character can then write `!joinguild Knights` in the default channel. Guild members who are not leaders can leave by writing `!leave` in the guild channel, unless their guild is at war. There is no global `!leaveguild` command. Leaders must transfer leadership or disband the guild instead.

Use `!revoke Character Name` in the guild channel to cancel an invitation. Both commands work with online or offline characters. An online character's invitations are saved with the character; offline updates are transactional. If an offline update cannot be verified, do not retry before an administrator checks the database.

In the guild channel, the leader can use `!promote Character Name` or `!demote Character Name`, whether the character is online or offline. Rank changes are transactional; if a change cannot be verified, do not retry and contact an administrator before restarting the world.

To remove a member, the leader can use `!kick Character Name` in the guild channel. The character may be online or offline, but must have a lower guild rank, and the guild must not be at war. The `/kick` command is reserved for administrators and disconnects a player from the server; it does not remove guild membership. If the guild expulsion cannot be verified, do not retry; contact an administrator before restarting the world.

### Set or remove a guild nickname

1. Open the guild channel. As leader or vice-leader, write `!nick Alice, Scout` to set the nickname of a lower-ranked member named Alice. To change your own nickname, use your own character name, for example `!nick Bob, The Simple`.
2. To remove a nickname, write the character name followed by a comma and leave the rest empty: `!nick Alice,` or `!nick Bob,` for your own. The comma is required; writing only the name does not remove it.
3. Look at the character to check the description. The member may be online or offline; when offline, check the description after they log in.

The same rank permissions apply when setting and removing nicknames. A nonempty nickname must be 3 to 20 bytes and meet the server's name validation rules. If the change cannot be verified, do not retry; contact an administrator before restarting the world.

### Manage guild ranks

Use the guild channel for these commands. Every guild member can use `!ranks` to see the names, permission levels and number of characters in each rank in a popup. The default member rank is marked. Use `!ranks 2` and subsequent page numbers to see additional ranks. Only the leader can make changes.

Use `!members` in the guild channel to list online and offline guild members, grouped by rank and ordered by level within each rank. Each entry shows level, character name, vocation and guild nickname (`-` means no nickname). Use `!members 2` and subsequent page numbers to see the rest. Online character details are read from their current state.

The permission level is independent of the displayed rank name. A renamed vice-leader rank remains the vice-leader rank: `!promote Alice` assigns Alice to that rank, whatever its name. `!demote Alice` moves her to the default member rank. Multiple characters can hold the vice-leader rank.

The leader rank is always first and cannot be moved with `!rankorder`. The vice-leader rank remains below the leader and above all member ranks; it cannot be moved with this command either. Their permission levels are unchanged if their names are customized.

The numbers shown beside member ranks are **member positions only**, not positions in the complete guild hierarchy. For example, `Member #1` means the first member rank, which is still below the leader and vice-leader. To move Guardian to the second member position, the leader can write `!rankorder Guardian, 2`; this does not move the leader or change permissions. The same member order appears in `!members` and persists across restarts. New member ranks are added at the end. Custom member-rank hierarchy permissions are not implemented.

1. Write `!setrankname Guardian` to create a rank. New ranks have member permissions; their names must be unique within the guild, contain 3 to 20 bytes and pass the server's name validation.
2. Write `!setrank Alice, Guardian` to move Alice into that rank. Alice can be online or offline. Moving a vice-leader to a member rank removes vice-leader permissions. Use `!promote` to assign the vice-leader rank and `!passleadership` to transfer leadership.
3. Use `!renamerank Guardian, Scout` to change a rank's displayed name without changing its permissions. The leader and vice-leader ranks can also be renamed. To restore a default name, leave the part after the comma empty, for example `!renamerank Scout,`; this fails if another rank already uses the default name for that permission level.
4. To remove an empty custom rank, write `!deleterank Scout`. First move every character out of it, including offline characters. An occupied rank cannot be deleted.

The default member rank used for new members and the vice-leader rank require an empty member rank as replacement: for example, `!deleterank Member, Recruit` or `!deleterank Vice-Leader, Officer`. The replacement for the vice-leader rank becomes the new vice-leader rank, so do not select the default member rank. The leader rank cannot be deleted; it can be renamed.

Changes are transactional and online members are updated immediately. If an operation cannot be verified, do not retry; contact an administrator before restarting the world.

Before updating an existing server, back up its database. On startup, the server adds `is_default` and `display_order` to `guild_ranks` if missing, so its database user needs permission to alter that table. If the upgrade or verification fails, startup stops and reports the error. Existing ranks and their names are preserved. Do not import `schemas\mysql.sql` into an existing database; it is only for clean installations.

### Guild message of the day

In the guild channel, the leader can write `!setmotd Welcome to the guild` to set a message of 3 to 224 bytes, or `!cleanmotd` to remove it. These commands require in-game guild management to be enabled.

New guilds receive a simple welcome message visible to all members. The command index is a separate message shown only to the leader and vice-leader. Existing guild messages are stored in the database and are not changed automatically; the leader can update an older message with `!setmotd` or remove it with `!cleanmotd`.

The `mods\command-guild-custom.xml` mod provides `!guildmeb [guild]` to list guilds or a guild's members, `!gc [type,]message` to send a message to online guild members (leader or vice-leader), and `!go` to apply the leader's outfit to other online guild members when they can wear it (leader only). These commands work in any channel and appear in the guild help only when registered and permitted for the player's rank. `!gc` and `!go` are hidden from the general command list; `!guildmeb` remains available there to all players.

For `!gc`, use `!gc` without a message to see all available types and their display locations, or write for example `!gc green, Hello guild!`. The chosen type is saved per character; `!gc Hello again` reuses it. The initial type is `warning`. Supported types are `red`, `orange`, `event-orange`, `blue`, `green`, `info`, `warning`, `advance`, `event`, `white`, `status`, and `small`. `small` appears at the bottom of the game window rather than in the console. To include a comma in a message, specify the type first, for example `!gc blue, First part, second part`.

### Disband a guild

To delete a guild, its leader can first write `!disbandguild` in the default channel to see the warning, then write `!disbandguild confirm`. This permanently removes the guild, its memberships, invitations, and associated war history. The old `!disband` guild-channel command directs the leader to this confirmation. Before disbanding, withdraw all guild funds with `!balance pick <amount>` in the guild channel, resolve pending or active wars, and sell any guild hall and wait for Global Save. Pending guild hall purchases, sales, or auctions must also be resolved first. Guild and house tables must use InnoDB. If the disband commit cannot be verified, do not retry; contact an administrator and inspect the database before restarting the world.

### Transfer guild leadership

To transfer leadership, the current leader writes `!passleadership Alice` in the guild channel. Alice must already be a vice-leader and meet `levelToFormGuild`; she may be online or offline. The previous leader becomes a vice-leader. Transfers update the guild owner and both ranks in one transaction. If a transfer cannot be verified, do not retry; contact an administrator and inspect the database before restarting the world. The disband operation verifies the stored guild owner; transfers made by an older server may need an administrator to correct a previously inconsistent owner.

The disband rules and database statements are implemented in `data\talkactions\scripts\guild.lua`. They use the server's `db.atomic` callback to keep the database connection locked until commit or rollback; its callback must use transactional statements and must not start another transaction. Because the server exposes the transaction and live-state primitives, changes to those bindings require a server restart, not only a script reload.

### Guild wars and balance

For example, `!war invite, Enemy Guild, 100, 0, 0` sends a war invitation. A guild leader can also use `accept`, `reject`, `cancel`, `end`, or `finish` followed by the other guild name. War actions use the shared configured cooldown and depend on the current invitation or war state.

Write these commands in the guild channel. `invite` defaults to 100 frags, zero payment and zero days; the script clamps frags to 10–1000 and a positive payment to 100,000–1,000,000,000. The inviting guild needs the payment in its guild balance, and the accepting guild must also have the required balance. `reject` addresses an incoming invitation; `cancel` addresses your own outgoing invitation. `end` and `finish` depend on the war's direction and status; a timed war can prevent an end request. **Known limitation:** the current acceptance code calculates the end timestamp from the invitation's begin/end values in a way that does not reliably preserve the requested number of days. Do not rely on timed-war duration without checking the actual war state.

For guild funds, `!balance donate 1000` donates carried money, while `!balance pick 1000` lets the guild leader withdraw funds. `!balance` without parameters displays the balance. These commands use the shared configured cooldown and send their responses to the guild channel.

## Staff commands

The following commands require the staff permissions configured in the XML, currently `group="4" access="3"` for the administrative entries.

### Items, creatures, and world tools

| Command | Usage | Purpose |
|---|---|---|
| `/i`, `/items` | `/i item[, amount[, tile[, look]]]` | Creates an item. `tile` or `ground` places it on the map; with that option, `look` or `target` selects the tile in front. |
| `/m`, `/monster` | `/m MonsterName[, PlayerName]` | Creates a monster at your position or the named online player's position; the parameter does not select an attack target. |
| `/n`, `/npc` | `/n NpcName[, PlayerName]` | Creates an NPC at your position or the named online player's position. |
| `/s`, `/summon` | `/s MonsterName[, PlayerName]` | Summons a monster for you or the specified online player. |
| `/r`, `/remove` | `/r`, `/r amount`, `/r all`, `/r full` | Removes a creature, field, or item on the tile in front. `all` and `full` clean the tile including loaded map items. A numeric value limits the item amount removed. |
| `/clean` | `/clean`, `/clean <minutes>`, `/clean stop`, `/clean tile[, true]` | Cleans the map, schedules or cancels a clean, or cleans the tile you stand on. `true` also requests removal of loaded map items. |
| `/t`, `/town` | `/t [PlayerName]`, `/town <TownNameOrId>[, PlayerName]` | Teleports a player to their home town or a selected town. |
| `/send` | `/send PlayerName, destination` | Sends a player to another player, creature, or waypoint. |
| `/to` | `/to PlayerName`, `/to CreatureName` | Teleports yourself to a player or creature. |
| `/here` | `/here PlayerName` | Pulls a player or creature to your position. |
| `/pos` | `/pos X,Y,Z` | Teleports yourself to the specified position or a nearby free tile. |
| `/tiles` | `/tiles amount[, PlayerName]` | Moves a player forward by tiles based on the player's direction. |
| `/up`, `/down` | `/up [amount]`, `/down [amount]` | Changes the player's floor. |
| `/goto` | `/goto PlayerName`, `/goto waypoint` | Teleports yourself to a player, creature, or waypoint. |
| `/waypoint` | `/waypoint [name]` | Creates a waypoint or lists available waypoints. |

For example, `/i 2160, 10` creates ten crystal coins in the backpack, and `/i 2148, 100, tile, look` places 100 gold coins on the tile in front. Non-movable items are placed on the map; stackable quantities are limited to 100. For charged non-stackable items, the amount specifies charges up to the item's limit. An existing backpack is needed for ordinary inventory items; containers have a separate fallback when no backpack is equipped.

For `/i`, omit the amount to create one item, or to use the maximum allowed charges for a charged item. The `look` or `target` option only selects the tile in front when the preceding option is `tile` or `ground`; otherwise a map item is placed at your position. The server may create a nested backpack when the equipped backpack is full. If a container is created without a backpack, normal engine placement can put it in an available player slot or on the ground. Check the confirmation and the destination before repeating the command.

Use `/pos 100,100,7` for coordinates. For named destinations, `/send Alice, Bob` sends Alice to Bob, and `/goto depot_thais` goes to the named waypoint. Waypoints created with `/waypoint name` are temporary. Although comments in the teleport script mention coordinate forms for `/send`, `/to`, and `/goto`, their current argument parsing does not reliably accept them; use `/pos` for coordinates.

`/t` and `/town` search for a suitable tile at or near the temple. `/up` and `/down` act on the caller, with one floor as the default. `/tiles 3, Alice` moves Alice three tiles in her own facing direction. A teleport can fail if no suitable destination is available; verify the result in the client.

**Destructive operations:** `/r` can remove a player or, through its fallback tile scan, other map items; `/r all` and `/r full` request loaded-item removal. `/clean tile, true` also requests removal of loaded items on the tile under you. Test carefully and back up the world before using removal, ownership or bulk-creation commands. `/clean <minutes>` accepts a value greater than zero up to 1440 and replaces an earlier scheduled clean.

### Server and player administration

| Command | Usage | Purpose |
|---|---|---|
| `/serverdiag` | `/serverdiag` | Shows world, protocol and tracked connection counts (including pending connections) when server diagnostics are enabled at build time; otherwise displays the existing unavailable message. |
| `/closeserver`, `/openserver` | `/closeserver` or `/openserver` | Closes or opens the server according to the configured script behavior. |
| `/shutdown` | `/shutdown [minutes][, reason]`, `/shutdown cancel`, `/shutdown kill` | Schedules a shutdown, cancels it, or exits without saving. With no parameter, starts a one-minute countdown; use `0` for immediate shutdown. |
| `/mode` | `/mode <open\|hardcore\|optional>` | Changes the world PvP type. |
| `/storage` | `/storage PlayerName, key[, value]` | Displays or changes a player's storage value. |
| `/config` | `/config optionName` | Displays one public configuration value. |
| `/mkick` | `/mkick *`, `/mkick 5`, `/mkick 5, 5, true` | Kicks eligible online players globally or within a radius. The optional third parameter includes other floors. It excludes the caller and protects equal/higher-access players. |
| `/owner` | `/owner PlayerName[, true\|false]` or `/owner none` | Requests a house ownership change while standing inside. The optional flag controls cleaning and defaults to true. Pending sales can prevent the change. |
| `/save` | `/save`, `/save global`, `/save 5`, `/save stop` | Saves normally, starts a Global Save, schedules a regular save, or cancels a scheduled save. |
| `/b` | `/b <message>` | Sends a broadcast message. |
| `/bc` | `/bc <message type> <message>` | Broadcasts using a configured message type, not a vocation or player group. |
| `/kick` | `/kick [PlayerName]` | Kicks the named online player or, without a name, your current attack target if it is a player, subject to access protection. |
| `/ban` | `/ban <character or account>[, delete\|namelock\|ip\|full]` | Applies account banishment and, depending on the mode, other sanctions. `delete` and `full` request account deletion; use with care. |
| `/unban` | `/unban <character or account>` | Removes applicable sanctions. An account-name lookup stops after removing the account ban; use a character name for linked character and IP sanctions. |
| `/raid` | `/raid raidName` | Starts a raid by name. |
| `/newtype` | `/newtype <lookType or monster or item>[, PlayerName[, value]]` | Changes your outfit or an online player's. The third value is interpreted as a duration for monster/item outfits and as a mount look type for numeric creature outfits. |
| `/info` | `/info <PlayerName>` | Displays player information. |
| `/ghost` | `/ghost` | Toggles ghost mode. Command handling is in `data/talkactions/scripts/ghost.lua`; the server coordinates visibility, contacts and party/trade state. |
| `/spy` | `/spy` | Shows the cast list; it does not toggle a spy view. |
| `/additemip` | `/additemip itemId, amount` | Gives items to one online character per distinct IP and broadcasts the action. |
| `/addskill`, `/upgrade` | `/addskill PlayerName, skill[, amount]` | Changes a player's level, magic level, or skill value. |
| `/attr`, `/edition` | `/attr actionid 1000`, `/attr set int key 5`, `/attr health 100` | Changes the top visible item or creature on the tile in front. Actions and arguments are space-separated; quote arguments containing spaces. Multiple actions can be combined in one command. Use with care. The Lua handler supports item attributes and teleport destinations, creature properties and storage, and player properties including guild, group, town, rates, stamina, saving and command execution. |
| `/rankset`, `/ranksetd` | `/rankset PlayerName[, group name or ID]` | Changes the online player's server access group, not their guild rank. See the limitation below before using `/ranksetd`. |
| `/cliport`, `/squelch`, `/light` | `/cliport`, `/squelch`, `/light` | Registered but currently rejected by their handler; see the limitations below. |
| `/notations` | `/notations <character or account>` | Displays account notations in a popup; it does not create or remove them. |
| `/baninfo` | `/baninfo <account or character>`, `/baninfo player, <character>` | Shows account banishment by default, or character banishment with the `player` prefix. The command logic is in `data/talkactions/scripts/baninfo.lua`. |
| `/helpmute`, `/mute`, `/unmute`, `/desmute` | `/mute Alice, 60`, `/helpmute Alice, 60`, `/unmute Alice` | Mutes an online player for a number of seconds (default 60), or removes mute conditions. `/desmute` is registered but currently rejected by the handler. |

For `/attr` and `/edition`, maximum health must be 1-65535, maximum mana and base speed 0-65535, and capacity 0-21474836. Item `attack`, `defense` and `armor` must be integers from 0 to 65535; `extraattack` and `extradefense` allow -65535 to 65535, `criticalhitchance` 0 to 100 and `hitchance` -100 to 100. These checks also apply to quoted and combined actions before any action runs. An invalid bounded value rejects the entire command. Health and mana changes, unlike their maximums, are signed adjustments.

For example, `/attr health -20 mana 10` applies both changes to the same creature, and `/attr set string description "A special item"` sets text containing spaces. `/attr storage key 001` preserves the value as text. Loot modes are `0` (full), `1` (prevented) and `2` (none). A group change must remain below the issuing player's group. Invalid numeric values are rejected rather than silently converted to zero.

#### Editing the thing in front: `/attr` and `/edition`

These are equivalent registered Lua commands. Turn toward the target; the handler selects the top visible thing on the adjacent tile. Supply space-separated operations and arguments, not comma-separated ones. Double-quote an argument containing spaces. All operations in a line address the same selected thing. Changes can affect live game state and persistent data: use only with authorization and a backup. A valid earlier operation can already have been applied if a later operation fails during execution; this is not a transaction.

| Target | Operation and arguments | Effect / aliases |
|---|---|---|
| Item | `actionid N` | Set action ID; `action` and `aid` are aliases. A value of 0 or less erases it. |
| Item | `uniqueid N` | Set unique ID 1000–65535; `unique` and `uid` are aliases. |
| Item | `destination X Y Z` | Set a destination; aliases `position`, `pos`, `dest`, `location`, `loc`. Coordinates must be integers: X/Y 0–65535, Z 0–255. |
| Item | `set TYPE KEY VALUE` | Set a typed attribute; `add` and `new` are aliases. Types `int`/`integer`/`num`/`number`, `float`/`double`, and `bool`/`boolean` select those types; any other type selects string. Boolean true values are `yes`, `true`, or a positive integer; others are false. |
| Item | `erase KEY` | Erase a raw attribute; aliases `remove`, `delete`. |
| Creature or player | `health N`, `mana N` | Apply signed adjustments, not absolute values. |
| Creature or player | `maxhealth N`, `maxmana N`, `basespeed N`, `droploot N`, `speaktype N` | Set the corresponding property. Loot mode numbers are explained above. |
| Creature or player | `storage KEY VALUE`, `cannotmove BOOL`, `lossskill BOOL` | Set text storage, movement restriction, or skill-loss flag. Booleans follow the rule above. |
| Creature or player | `skull VALUE`, `shield VALUE`, `emblem VALUE` | Set a visual indicator. Unknown values clear the indicator. |
| Player only | `fyi "message"`, `tutorial N`, `guildnick "text"`, `guildlevel N`, `guildrank N` | Display a message or tutorial, or set guild information. |
| Player only | `group N`, `vocation N`, `sex N`, `gender N`, `town NAME`, `temple NAME` | Set group, vocation, sex or home town; `gender` aliases `sex`, `temple` aliases `town`. Group must be lower than your own. |
| Player only | `capacity N`, `cap N`, `balance N`, `marriage N`, `partner N`, `idle N`, `stamina N` | Set capacity, bank balance, partner ID, idle time or stamina; `cap` aliases `capacity`, `partner` aliases `marriage`. |
| Player only | `rates TYPE VALUE`, `saving`, `save` | Set a rate by numeric type and value, or toggle saving (`save` aliases `saving`). |
| Player only | `execute CHANNEL "command" BOOL` | Execute a talk action as the target using the numeric channel and boolean access flag. This is especially dangerous. |

Indicator names: skull `yellow`, `green`, `white`, `red`, `black` (also 1–5); emblem `green`/`ally`, `red`/`enemy`, `blue`/`neutral` (also 1–3); shield `whiteblue`, `whiteyellow`, `blue`, `yellow`, `blueshareon`, `yellowshareon`, `blueshareblink`, `yellowshareblink`, `blueshareoff`, `whitenoshareoff` (also 1–10). For example, face an item and type `/edition actionid 1000`, or face a player and type `/attr fyi "Please contact staff"`. The handler's `whitenoshareoff` spelling is intentional here; use the spelling shown.

Examples: `/mkick 5, 5, true` acts within the given horizontal and vertical radii on multiple floors; `/mkick *` acts globally. `/storage Alice, 12345` reads an online player's numeric storage, while `/storage Alice, 12345, 1` changes it. `/addskill Alice, level, 1` adds one level; only level accepts a negative amount.

For `/mkick`, each radius must be between 0 and 50; when the second radius is omitted, the first is used for both axes. The caller and players with equal or higher access are excluded. `/owner nobody` and `/owner 0` also request that ownership be cleared. `/config` blocks sensitive key names; it is not a way to inspect passwords or database credentials. `/raid <name>` requires a registered raid and can fail if another raid is already running.

`/additemip 2160, 10` selects one online character per distinct IP and attempts to give each ten crystal coins. The broadcast is sent before delivery and the script does not check each delivery result; the message does not prove that every item was received. Confirm deliveries before repeating it.

For `/addskill` and `/upgrade`, skill names include `fist`, `club`, `sword`, `axe`, `distance`/`dist`, `shielding`/`shield`, `fishing`/`fish`, `level`, and `magic`. The amount defaults to 1 and must be a nonzero integer; the target must be online. `/mode` additionally accepts `1`, `optionalpvp`, `opt`, `o`; `2`, `openpvp`, `op`; or `3`, `hardcorepvp`, `hc`, `h`. `/bc` accepts message types `advance`, `event`, `white`, `orange`, `info`, `green`, `small`, `blue`, `red`, `warning`, and `status`, for example `/bc warning Server maintenance`; an unrecognized first word is broadcast as part of the message using the default type.

**Known command limitations:** `/cliport`, `/squelch`, and `/light` are registered under names that their handler does not recognize, so they report an invalid command. `/desmute` is also rejected; use `/unmute` instead. `/ranksetd` currently follows the same default direction as `/rankset` rather than reliably demoting. An unrecognized explicit group can also fall back to that default direction; check the resulting group and do not assume the requested name was applied. `/owner` does not check the ownership update's return value before reporting success: independently verify the owner, especially when a pending transaction may block the change. These limitations describe current code; the guide does not claim they are fixed.

`/helpmute` affects the Help channel; `/mute` applies a global mute. `/unmute` clears both. Targets must be online and lower-access, not protected by the cannot-be-muted flag; higher ghost access can also prevent lookup. For help mutes, staff below access 4 cannot request more than 100,000 seconds. `/ban` always first attempts an account sanction; with a character, the default also attempts a player ban, `namelock` adds a name lock, `ip` adds an IP ban, and `full` requests deletion, player ban, namelock and IP ban. An account-name lookup stops after the account sanction. Confirm each result: operations are separate, not an atomic transaction. `/info` exposes account and IP details; handle them privately.

### Save and shutdown

Regular saves do not complete pending house transactions. `/save global` starts a Global Save immediately when the server permits it; it processes pending house transactions and disconnects players. See the house section before using it.

| Command | Effect |
|---|---|
| `/save` | Saves the server immediately. |
| `/save 5` | Schedules one regular save in five minutes; the allowed range is greater than 0 through 1440 minutes. |
| `/save stop`, `/save status` | Cancels or reports a scheduled regular save. |
| `/save Alice` | Saves an online player named Alice. |
| `/save async` | Starts the asynchronous save path. |
| `/save safe`, `/save force` | Runs a guarded save or forces a save despite the script's protections. |
| `/save allplayers` | Saves all online players. |
| `/save cancel-all`, `/save cancel-shutdown` | Cancels the corresponding save/shutdown events tracked by the scripts. |
| `/save profile Alice`, `/save history`, `/save monitor` | Shows the save profile/history or toggles monitoring. |
| `/shutdown`, `/shutdown 5, Maintenance` | Starts a one-minute countdown or a countdown with the given reason. |
| `/shutdown 0`, `/shutdown stop`, `/shutdown kill` | Saves and shuts down immediately, cancels a countdown, or requests immediate shutdown without the normal save path. |

Save commands have a shared three-second script cooldown. `/save cancel-all` clears tracked scheduled save and shutdown events and resets the async flag; the script does not retain an event handle to cancel an already queued async callback, so it is not a reliable way to stop that save. `/shutdown kill` can lose unsaved changes; do not use it as a normal shutdown.

An empty `/shutdown` starts its countdown directly, before the checks used by the numeric form for a running async save, scheduled save or existing shutdown. Check those states first; do not use the empty form to replace an existing countdown. A positive numeric delay is rounded up to whole minutes. `/save <player>` and `/save profile <player>` require that player to be online.

### Reload commands

The reload command is available as `/reload <type>`. Supported types and aliases are:

- `libs`, `libraries`, `library` — reloads `data/lib`.
- `actions`, `action`.
- `chat`, `channels`.
- `config`, `configuration`.
- `creatureevents`, `creature events`, `creaturescripts`, `creature scripts`, `creatureevent`, `creature event`, `creature script`, `creaturescript`, `creature`.
- `gameservers`, `game servers`, `servers` — available in Login Server builds.
- `globalevents`, `global events`, `globalevent`, `global event`, `global`.
- `groups`, `playergroups`, `group`.
- `highscores`, `scores`, `highscore`, `score`.
- `items`, `item`.
- `monsters`, `monster`.
- `moveevents`, `move events`, `movements`, `move`, `movement`.
- `npcs`, `npc`.
- `outfits`, `outfit`.
- `quests`, `quest`.
- `raids`, `raid`.
- `spells`, `spell`.
- `stages`, `experience`.
- `talkactions`, `talk actions`, `talk`, `commands`, `talkaction`, `talk action`.
- `vocations`, `vocation`.
- `equipment`, `equip`.
- `mods`, `modifications`.
- `all`, `everything` — reloads everything and requires access level 3.

For example, use `/reload talkactions` after editing a command script, `/reload libs` after editing `data/lib`, or `/reload mods` after editing an enabled mod. If both libraries and command scripts changed, reload libraries first and then talkactions. Reloading talkactions also reloads mods. `/reload mods` reloads several related systems before loading the mods again; it is not limited to one XML file. `/reload libs` reloads the libraries, not system XML registrations. Check the server log for reload failures. Reloading scripts does not apply changes to the server executable or startup database migrations; those require a rebuild and restart.

## Enabled mod commands

These commands are defined by enabled files in `mods/`.

The cast mod omits an `enabled` attribute; the mod loader treats that as enabled. A mod may nevertheless fail to load or be disabled by an administrator; check the server log and current configuration. Mod entries do not specify a channel or access restriction in their registrations, but their scripts apply the checks described here.

| Command | Usage | Purpose |
|---|---|---|
| `!buypremium` | `!buypremium` | Buys 90 premium days for 10,000 gold by default, with a 360-day maximum. Values come from `mods/command-buy-premium.xml`; the command takes no parameters. |
| `!changender` | `!changender` | Changes gender for 3 premium days by default. The command cannot be used by unsupported sex values. |
| `!info` | `!info`, `!info mana`, `!info exp`, `!info ml`, `!info level` | Shows mana, experience, magic level, or level information. It has a 3-second cooldown. |
| `!saveme` | `!saveme` | Saves the character, with a 3-minute cooldown. It cannot run while an asynchronous save is active. |
| `!spells` | `!spells`, `!spells on`, `!spells off`, `!spells none` | Toggles Emote Spells. It is available only when `emoteSpells` is enabled. |
| `!changename` | `!changename New Name` | Changes the character name subject to validation, premium payment, protection-zone check, and cooldown. |
| `!guildmeb` | `!guildmeb`, `!guildmeb Guild Name` | Lists guilds in the current world or lists the members and ranks of the named guild. It does not require guild membership. |
| `!gc` | `!gc`, `!gc green, Hello guild!` | Shows message-type help or sends a message to online guild members; leader or vice-leader only. |
| `!go` | `!go` | Applies the leader's outfit to online guild members where permitted; leader only. |
| `!cast` | `!cast on`, `!cast off`, `!cast help` | Controls the character's cast stream. |

The configured defaults are a five-second wait for `!buypremium`, `!changender`, and `!guildmeb`; three seconds for `!info`; two seconds for `!spells`; three minutes for `!saveme`; and 30 seconds for `!go`. `!gc` uses `commandCooldownSeconds`. The name change costs three premium days and has a seven-day cooldown by default. Configuration and successful-action conditions determine when these limits apply.

For `!changename`, the configured name rules, premium cost, and protection-zone requirement are checked before changing the name. The script also accepts a second boolean force parameter, but ordinary use should omit it; forcing bypasses the normal name-availability check. A successful change disconnects the character after a short delay.

By default the new name is at most 15 characters, has only letters and single spaces, at least three letters overall and at least three letters per word, no three identical consecutive characters, and none of the configured blacklisted substrings. The default disconnect delay is two seconds. Unlimited premium is not reduced for `!changename` or `!changender`; `!buypremium` refuses an already unlimited account. Premium purchase can charge money even if the subsequent grant fails; contact an administrator rather than retrying blindly. `!spells` cycles through off, on and disabled without a parameter and has a two-second script cooldown even for invalid options; `emoteSpells` is read when the script loads.

### Cast commands

| Command | Purpose |
|---|---|
| `!cast on`, `!cast yes`, `!cast enable`; `!cast off`, `!cast no`, `!cast disable` | Start or stop your broadcast. |
| `!cast status`, `!cast info`; `!cast show`, `!cast count`, `!cast see` | Show broadcast status or the names of connected viewers. |
| `!cast password [password\|off\|no\|disable]`, `!cast guard [password\|off\|no\|disable]` | Check, set or remove the password needed to enter the broadcast. |
| `!cast auth on`, `!cast auth off` | Require or remove viewer authentication for cast chat. This is separate from the entry password. |
| `!cast kick <name>`, `!cast kick all` | Remove a viewer or all viewers. |
| `!cast ban <name>`, `!cast unban <name>`, `!cast bans` | Block or unblock a viewer and list blocked names. |
| `!cast mute <name>`, `!cast unmute <name>`, `!cast mutes` | Mute or unmute a viewer and list muted names. |
| `!cast bonus`, `!cast bonus experience`, `!cast bonus loot` | Show or select one exclusive reward category; the accepted category names are `experience` and `loot`. |
| `!cast help` | Show the in-game help. |

Starting, stopping, and using the password command share a five-second cooldown; even checking the password without a parameter starts that cooldown. The other cast subcommands do not use that script cooldown. Ban, unban, mute and unmute require an active broadcast; `bans` and `mutes` can list saved entries even when the broadcast is inactive. Other moderation actions also depend on the applicable viewer or saved list. Supported aliases include `yes`/`enable`, `no`/`disable`, `info`, `count`/`see`, `guard`, `protect`/`protection`/`protected`, `remove`, `block`/`unblock`, `banlist`, `squelch`/`unsquelch`, and `mutelist`. The auth control without `on` or `off` reports the current state; `!cast password` reports the current password, so keep its output private.

In a cast, a viewer uses `!auth <account>` to authenticate for chat when required and to become eligible for the owner's bonus. Enter the complete account name or number, not a password. The account must have a non-deleted character in the current world that previously logged in from the viewer's current IP; the owner's own account is rejected. Authentication attempts have a five-second wait. A successful authentication can permit chat even if the character is below the configured level or rewards are disabled, in which case it does not count for rewards. Authentication must be repeated after changing cast. Closing the cast chat alone does not leave the broadcast.

The viewer-side cast handler also accepts `/show` to list spectators and `/name <name>` to set a guest display name of 3–25 characters; it appends ` [G]`, rejects duplicate guest names and clears the viewer's authenticated chat state. These viewer commands are handled separately from normal player and staff talk actions. Re-authenticate with `!auth` when necessary.

Only complete blocks of eligible viewers grant a bonus. With the current `<castRewards>` configuration, each block of 10 eligible viewers adds 10% of the already calculated reward, up to five blocks; the minimum character level is 20. Partial blocks do not count. Duplicate accounts and IPs, spies, and the owner do not add eligible viewers. The selected category is experience or loot, never both at once; disabling rewards leaves the cast itself available. For example, a 5x base experience reward with one full block becomes 5.5x before other modifiers; five full blocks make it 7.5x. Values are configurable in `mods\module-cast-system.xml` and take effect when the mod loads.
