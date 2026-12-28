# Source and Debugging Tutorial

This guide identifies where to start when investigating the server. It describes the current implementation and examples of relevant changes; it is **not** a claim that every file has been completely audited or that every combination has been tested. For configuration and game content, start with the [server administration tutorial](SERVER_TUTORIAL.md). Paths below are relative to the repository root.

[Documentation index](README.md) | [Server administration and content tutorial](SERVER_TUTORIAL.md)

## Contents

1. [Follow a feature across its boundaries](#1-follow-a-feature-across-its-boundaries)
2. [Source map and important behavior](#2-source-map-and-important-behavior)
   - [Database and player lifecycle](#database-and-player-lifecycle)
   - [An item-use request from client to storage](#an-item-use-request-from-client-to-storage)
   - [Map, spawns and creatures](#map-spawns-and-creatures)
   - [Network, login and startup](#network-login-and-startup)
   - [Party and resource accounting](#party-and-resource-accounting)
   - [Example traces](#example-traces)
   - [Item serials and serialized attributes](#item-serials-and-serialized-attributes)
   - [Lua, scripts and libraries](#lua-scripts-and-libraries)
3. [Build a matching Debug executable](#3-build-a-matching-debug-executable)
4. [Attach the Visual Studio debugger on Windows](#4-attach-the-visual-studio-debugger-on-windows)
5. [Investigate a crash dump](#5-investigate-a-crash-dump)
6. [Verify a change end to end](#6-verify-a-change-end-to-end)
7. [Interpret performance logs](#7-interpret-performance-logs)

## 1. Follow a feature across its boundaries

A symptom visible to a player may cross several components. For example, an item used in game can pass through `protocolgame.cpp`, `game.cpp`, `actions.cpp`, a Lua script and item or database persistence. A successful Lua callback alone does not establish that the object was saved correctly. Identify the entry point, validate inputs, trace state changes and callbacks, and then check the result after logout and restart when persistence is involved.

For changes, preserve existing behavior and use a separate test environment. Read matching declarations in `.h` files as well as definitions in `.cpp` files. Review logging and error paths; an error or an uncertain transaction result is not a successful operation. Do not copy SDK or third-party files into the server source tree to fix a build.

To investigate an item transfer, start with `Game::internalMoveItem` in `sources/game.cpp`, then follow its callers and the destination container. Check the requested and transferred quantities, the return value and any subsequent save. The [item-use trace](#an-item-use-request-from-client-to-storage) follows this path in more detail.

## 2. Source map and important behavior

| Area and files | What to inspect |
|---|---|
| MySQL: [`database.cpp`](../sources/database.cpp), [`database.h`](../sources/database.h), [`databasemysql.cpp`](../sources/databasemysql.cpp) | Connection setup, read/write timeouts, scheduled keep-alive, queries and transactions. `DBTransaction` handles commit and rollback; a failed rollback can invalidate the connection. Check the actual transaction outcome before retrying an operation. |
| Login and player persistence: [`iologindata.cpp`](../sources/iologindata.cpp), [`player.cpp`](../sources/player.cpp) | Account and player loading, saved base skills, conditions, inventory and depot items. Player runtime modifiers are separate from base skills. Outfit and equipment effects need to be reapplied without resetting unrelated effects. |
| Game coordination: [`game.cpp`](../sources/game.cpp), [`game.h`](../sources/game.h) | World state, creature placement, item operations, combat and reload dispatch. Reload operations may involve multiple systems; read the specific branch rather than assuming every reload is isolated. |
| Lua bridge: [`luascript.cpp`](../sources/luascript.cpp), [`luascript.h`](../sources/luascript.h), [`scriptmanager.cpp`](../sources/scriptmanager.cpp) | Native functions exposed to scripts, script environments, loading libraries and mods. Check argument ranges, object lifetime and callback reentrancy. A creature ID and an item UID are not interchangeable. |
| Monsters and NPCs: [`monsters.cpp`](../sources/monsters.cpp), [`monster.cpp`](../sources/monster.cpp), [`npc.cpp`](../sources/npc.cpp) | Individual definition loading, monster targets, spawn behavior, NPC focus, conversations and trade. Check the specific definition and script; do not assume a global `monsters.xml` or `npc.xml`. |
| Startup and GUI: [`otserv.cpp`](../sources/otserv.cpp), [`windows_gui.cpp`](../sources/windows_gui.cpp), [`textlogger.cpp`](../sources/textlogger.cpp) | Server startup, Login Server/world roles, console controls, graphical initialization and log output. On Windows the GUI is attempted when available; the console is used on startup failure or selected with `--console`. The GUI can switch the running process to console mode. |
| Actions: [`actions.cpp`](../sources/actions.cpp), [`luascript.cpp`](../sources/luascript.cpp) | Item-use dispatch, action registration and script callbacks. Check the target position and item, the handler's return value and the effects of transformations or removal. |
| Containers and depots: [`container.cpp`](../sources/container.cpp), [`depot.cpp`](../sources/depot.cpp), [`player.cpp`](../sources/player.cpp) | Capacity, nested items, moves, stacking and depot/house-inbox behavior. Compatible stacks have a limit of 100; attributes and active decay affect whether items can merge. Test full containers and save/reload as well as successful moves. |
| Files and map loading: [`fileloader.cpp`](../sources/fileloader.cpp), [`iomap.cpp`](../sources/iomap.cpp), [`map.cpp`](../sources/map.cpp) | Reading structured map data, tiles, towns, waypoints, map attributes and the associated spawn/house paths. Check the map and referenced files together. Unknown or invalid data can produce warnings or errors in the startup log. |
| Map and item persistence: [`iomapserialize.cpp`](../sources/iomapserialize.cpp), [`item.cpp`](../sources/item.cpp), [`iologindata.cpp`](../sources/iologindata.cpp) | Saving/loading house tiles, containers and item attributes, including item serials. Storage row relationships and serialized attributes both matter. Follow parent/child items and verify round trips; back up the database before working with persisted data. |
| Protocol: [`protocolgame.cpp`](../sources/protocolgame.cpp), [`protocollogin.cpp`](../sources/protocollogin.cpp) | Login and game messages, client actions, player state, Cast navigation and Account Manager listings. Trace manual item use, use-with-target and battle-window routes separately where behavior must match. Protocol field widths and message ordering must remain compatible with the supported client. |
| Network: [`connection.cpp`](../sources/connection.cpp), [`networkmessage.cpp`](../sources/networkmessage.cpp), [`protocol.cpp`](../sources/protocol.cpp) | Asynchronous connections, read/write timers, packet-size and rate checks, and bounded message reads/writes. These checks are defensive layers, not a guarantee of security. Do not log account credentials or packet contents containing them. |
| Spawns: [`spawn.cpp`](../sources/spawn.cpp), [`iomap.cpp`](../sources/iomap.cpp) | Loading the map's spawn file, creature placement and respawn scheduling. Verify the actual spawn position, floor, radius, delay and creature definition in a test world. |
| Party: [`party.cpp`](../sources/party.cpp), [`party.h`](../sources/party.h), [`spells.cpp`](../sources/spells.cpp) | Membership, invitations, shared experience and spell execution. Validate party size, target and resource costs across both validation and consumption; do not assume fixed XML costs cover dynamic spells. |
| Houses: [`house.cpp`](../sources/house.cpp), [`housetile.cpp`](../sources/housetile.cpp), [`iomapserialize.cpp`](../sources/iomapserialize.cpp) | Ownership, permissions, house tiles, database state, pending transactions and item deliveries. Test Global Save, bank balances and the house inbox; avoid partial database edits. |

### Database and player lifecycle

Start a persistence investigation at the point where state is changed, not only at the eventual SQL statement. `IOLoginData::savePlayer` calls separate save routines, including skills and conditions; `IOLoginData::loadPlayerSkills` reconstructs skills during login. Check the return value and the surrounding save path, whether the change is a base value or a temporary runtime modifier, and whether the same value is restored after reconnect. Outfit regeneration conditions identified as outfit effects are discarded during loading so the active outfit system can rebuild them; equipment and unrelated conditions are not a reason to reset base skills.

`database.cpp` and `databasemysql.cpp` define the connection and transaction interfaces used by callers. For a failed purchase, delivery or save, record whether a transaction began, which steps ran, whether commit succeeded and whether rollback could be completed. A lost connection around commit can leave an uncertain outcome; inspect the durable records and relevant log before retrying. Never inspect or change a production database without authorization and a verified backup.

### An item-use request from client to storage

1. In `protocolgame.cpp`, find the relevant entry: `parseUseItem`, `parseUseItemEx` or `parseBattleWindow`. They represent different client input paths. Record the position, sprite/item identifier, target and hotkey state supplied to each route; do not assume one path proves the others work.
2. Follow the queued request into `Game::playerUseItem`, `Game::playerUseItemEx` or `Game::playerUseBattleWindow` in `game.cpp`, and then the action lookup in `actions.cpp`. Check distance, target validity, registered event and the script's return value. A callback can change or remove an object, so inspect its lifetime before using it again.
3. If Lua handles the action, inspect the registration, the script and the relevant native function in `luascript.cpp`. Confirm the meaning and valid range of each UID, ID and count. An item ID describes a type, while a runtime UID identifies a particular object in its applicable context.
4. Follow a move or removal through `Game::internalMoveItem` or `Game::internalRemoveItem` and the relevant cylinder/container. Check stack compatibility, available capacity, the number actually transferred, and failure handling. A visible stack count and charges on one item are distinct concepts.
5. If the result must persist, trace the correct player/depot or house save and load path. Compare the parent container and serialized attributes before and after logout, login and restart in a test world. A successful client message is not proof of durable storage.

### Map, spawns and creatures

`fileloader.cpp` reads the structured map stream; `IOMap::parseMapDataAttributes` in `iomap.cpp` handles map description and external spawn/house file references, including invalid or unknown attributes. Locate the map named in the world's configuration, then inspect its associated XML files and the startup log. Do not repair a referenced file in isolation if the map points elsewhere.

`spawn.cpp` schedules creature placement; `monsters.cpp` loads definitions and `monster.cpp` implements monster behavior. Diagnose an unexpected chase or missing return using the actual spawn position, floor, radius, target and movement state. Include a target moving to another floor and the delay in `Monster::updateLookDirection`, not just horizontal distance. NPC focus and dialogue go through `npc.cpp` and the NPC's own script or catalog; test greeting, shop, timeout and leaving range. Individual NPC and monster files are authoritative for their definitions.

### Network, login and startup

For a login issue, follow `protocollogin.cpp` from account lookup to the character or Cast list, then `protocolgame.cpp` when a character is selected. Account name `10` has a special Cast path, while Account Manager uses account ID `1` when enabled. Check which process and world received the request, the actual account records and the returned message. Do not add packet or password logging to diagnose credentials.

At the connection layer, `Connection::parseHeader` checks the message size and packet rate and schedules a read timeout; `protocolgame.cpp` also checks its game packet rate. `networkmessage.cpp` provides message reading and writing. Inspect the error, connection state and caller before changing limits: a limit is one layer, not a proof of complete protection, and changing a protocol field can break client compatibility.

In `otserv.cpp` and `windows_gui.cpp`, distinguish the Login Server controls from the world that must finish starting. `textlogger.cpp` participates in console/GUI logging; check the real startup output and timestamps when comparing the two views. For a GUI-to-console transition, verify the running process, loaded world and streams as well as the window state.

### Party and resource accounting

`party.cpp` manages membership and shared experience; `spells.cpp` handles spell execution. When a party spell computes a cost from its members, trace resource validation, the Lua callback, any intermediate state changes and final consumption together. Test costs below and above the XML fixed cost, zero and maximum mana, flags and relevant world types. A dynamic cost is not automatically equivalent to the fixed value; do not present this path as fully resolved merely because one scenario worked.

### Example traces

- **An item disappears after reconnecting:** inspect the move in `game.cpp` and `container.cpp`, its attributes in `item.cpp`, and player/depot or house persistence in `iologindata.cpp` or `iomapserialize.cpp`. Verify parent container, quantity, charges, decay and serial on both sides of the save/load cycle.
- **An NPC does not respond:** locate its individual definition and registered script or catalog include, then inspect `npc.cpp` for loading and conversation callbacks. Test focus and distance as well as shop behavior; inspect the load log before changing the NPC.
- **A monster fails to return:** compare its definition, the map's spawn entry and `spawn.cpp`, then follow targeting, range and movement in `monster.cpp`. Include a test where the player changes floors.
- **A client action differs by input method:** compare the relevant handlers in `protocolgame.cpp`, their calls into `game.cpp` and the script or item handler. Manual use, hotkeys and battle-window use may enter through different routes.
- **A world fails to appear:** inspect `servers.xml`, startup messages and the Login Server controls in `otserv.cpp` and `windows_gui.cpp`, then check the world's own log. A launch request alone does not confirm that the world finished loading.

### Item serials and serialized attributes

A serial warning is an investigation aid, not proof that an item is illegitimate. Existing serial values can be retained; database-wide uniqueness is not guaranteed. The Windows maintenance review has explicit backup, isolation and confirmation requirements. See [Duplicate item serials](README.md#duplicate-item-serials) before performing any review or deletion. When changing serialization, check old and new records, nested containers, the attribute stream and database columns; do not alter a real database without a backup and authorization.

### Lua, scripts and libraries

To trace a script, begin with its XML registration in `data` or a mod in `mods`, then follow its Lua functions through `data/lib` and finally their native bridge in `luascript.cpp` when necessary. `/reload libs` reloads shared libraries without rebuilding unrelated system XML; an individual system reload can also reload registered mods. An outfit mode change still requires a restart. Validate both a successful path and an invalid or expired object, and keep a regression test when practical.

## 3. Build a matching Debug executable

Follow the [build guide](BUILD.md) for all prerequisites and supported Windows, Linux and WSL build methods. The project keeps platform dependencies separate: Windows uses the bundled Windows SDK, while Linux uses its own bundled Asio headers and system packages. The documented Windows dependencies include standalone Asio 1.32.0, Lua 5.5 and pugixml 1.16; verify the actual built version using `!software` or the startup banner rather than assuming every installation matches.

For a Windows Debug build, open **Developer PowerShell for VS 2026**, change to the repository root, and run:

```powershell
cmake --preset windows
cmake --build --preset windows-debug --parallel 1
```

The first command configures the Windows build; the second builds Debug using one parallel job. It produces `theotxserver-cmake-debug.exe` and its matching PDB in the repository root. Keep the executable, PDB and source revision together. Rebuilding one without the other can make stack traces or breakpoints misleading. The traditional Visual Studio solution has a separate Debug executable and PDB; do not mix the two builds.

## 4. Attach the Visual Studio debugger on Windows

Use an isolated test database and world. Pausing a process pauses its work and can disconnect players or interrupt timed operations; do not attach to a live environment without planning maintenance. If the Login Server starts a world as another process, attach to the world process that exhibits the problem, not only to the Login Server.

1. Open PowerShell in the repository root. Check that `config.lua` and `data` are present. Start the server **from that same directory** with:

   ```powershell
   Set-Location '<path-to-repository>'
   .\theotxserver-cmake-debug.exe
   ```

   Replace the placeholder with your own root path. The first command sets the working directory; the second starts the Debug server. Do not start it from `sources` or from the IDE with another working directory: the configuration and data paths are relative to the root.
2. Open Visual Studio and open `sources/msvc/TheOTXServer.sln` for source navigation. Select **Debug > Attach to Process**, select the correct Debug server process by name and process ID, and attach using native code debugging. If necessary, enable the option to show processes from all users, subject to your normal permissions.
3. Open the relevant source file and click the left margin next to a statement to set a breakpoint. Reproduce the issue with a test character. A solid breakpoint means Visual Studio has bound it; if it is hollow, inspect the **Modules** window and load the matching PDB. A Release binary or a PDB from a different build may not map to the source accurately.
4. When execution pauses, inspect **Call Stack**, **Locals** and **Threads**. Use **Continue** (F5) to resume. Step over (F10) or into (F11) only as needed. Be careful when inspecting pointers or modifying variables; avoid executing expressions with side effects.
5. Record the steps, log, timestamp, executable and PDB used, and the relevant stack. Remove or disable temporary breakpoints after testing. Stop the test server through its normal shutdown path and wait for saves to finish.

Attaching does not itself reproduce a crash or prove a fix. For a hang, note which thread is paused and compare stacks over time; one stack alone does not establish a deadlock.

For a first trace, search `protocolgame.cpp` for `parseUseItem`, set a breakpoint in the relevant handler and use an item with a test character. In **Call Stack**, inspect the caller and then follow the request toward `Game::playerUseItem` in `game.cpp` and the registered action. A queued call may execute later on another thread, so a breakpoint in the first handler does not by itself establish the outcome. Repeat separately for a target-based or battle-window action if that route matters. Do not use this exercise against a live world.

## 5. Investigate a crash dump

Windows crash diagnostics write `crash_report.log`, `crash_dump.dmp` and historical dumps under `server-runtime/crash`. Preserve the exact executable, matching PDB and source revision before rebuilding. In Visual Studio, open the relevant dump using **File > Open > File**, then choose native debugging. In **Modules**, verify that symbols correspond to the executable that produced the dump; use the **Call Stack** and **Threads** windows to locate the failure and the caller.

A dump is a snapshot, not a recording of every preceding action. Correlate it with the server log and reproduction steps. Dumps, logs and databases can contain private player information and credentials: handle them as sensitive data, remove secrets where appropriate, and do not upload them to external services without authorization.

## 6. Verify a change end to end

1. Reproduce the original symptom in a disposable or backed-up test world, and record the precise result.
2. Trace the relevant data, registration, server handler and persistence path. Check for callbacks and for other entry routes.
3. Make the smallest complete change, including matching declarations and related documentation. Preserve platform compatibility and existing tests.
4. Run targeted regression tests and the appropriate build from [BUILD.md](BUILD.md). Keep full build output visible and check errors and warnings.
5. Restart with the intended executable and test the behavior in game, including failure, logout/login and restart paths where applicable. Report exactly what was tested and what remains unverified.

## 7. Interpret performance logs

Setting `useServerLogs = true` enables statistics files in `logsDirectory`, including `dispatcher.log`, `lua.log` and `sql.log` when they have recorded calls. Reports are written approximately every 30 seconds and on shutdown. Slow-call logs are separate. These logs can contain sensitive data, including query text; handle them accordingly.

`Time (ms)` is the sum of recorded elapsed wall-clock durations, and `Share %` is their share of that file's recorded time. `Elapsed / period %` divides those durations by the actual period length; it is not CPU utilization. Calls are collected after completion, can overlap or span periods, and may be reported in a later period, so the percentage can exceed 100%. Very short durations can appear as zero milliseconds because the time column is rounded down. Use a process profiler for CPU and memory measurements and representative test scenarios for capacity planning.
