# Login Server and Multiworld Setup

[Documentation index](README.md) | [Build guide](BUILD.md) | [Database setup](MYAAC.md)

These instructions explain how to run OTX Server 2 after building it. For related game systems, see [Cast and Account Manager](SERVER_TUTORIAL.md#3-cast-and-account-manager) and [worlds and database](SERVER_TUTORIAL.md#6-worlds-and-database).

## Contents

- [Common configuration](#common-configuration)
- [Windows: choosing the interface](#windows-choosing-the-interface)
  - [Start the graphical interface](#start-the-graphical-interface)
  - [Using the graphical interface](#using-the-graphical-interface)
  - [Console interface](#console-interface)
  - [Automatic fallback and troubleshooting](#automatic-fallback-and-troubleshooting)
- [Native Linux](#native-linux)
- [Ubuntu WSL from PowerShell](#ubuntu-wsl-from-powershell)
- [Automatic Windows role selection](#automatic-windows-role-selection)

## Common configuration

Worlds are defined in `data/XML/servers.xml`. Each entry contains the world ID, name, address, game port, Login Server and status ports, and world type.

Shared configuration is stored in `config.lua`:

```lua
loginOnlyWithLoginServer = true
```

When this option is enabled, the Login Server must run as the central registry before the worlds are started. `worldId` selects the standalone world when `loginOnlyWithLoginServer = false`.

To choose a mode, stop the server, open `config.lua` in a text editor, change the existing `loginOnlyWithLoginServer` value and save the file. For standalone mode, also set the existing `worldId` to an ID from `servers.xml`. Do not add a second copy of either setting. Start again from the repository root and check the log to confirm the intended role and world. The repository currently sets standalone mode with world ID `0`; an edited installation can differ.

Example `data/XML/servers.xml`:

```xml
<servers>
	<server id="0" name="OTXSERVER PvP" versionMin="860" versionMax="860" address="127.0.0.1" port="7172" loginPort="7171" statusPort="7175" worldType="open"/>
	<server id="1" name="OTXSERVER No-PvP" versionMin="860" versionMax="860" address="127.0.0.1" port="7173" loginPort="7171" statusPort="7176" pvpType="optional"/>
	<server id="2" name="OTXSERVER Enforced" versionMin="860" versionMax="860" address="127.0.0.1" port="7174" loginPort="7171" statusPort="7177" worldType="hardcore"/>
</servers>
```

The following arguments describe the process roles. On Windows, managed worlds are started by the Login Server, not by typing a world argument yourself.

| Process | Role argument | Example game port | Example status port |
|---|---|---:|---:|
| Central Login Server | `--login-server` | Not used | 7170 |
| World 0 | `--world-id=0` | 7172 | 7175 |
| World 1 | `--world-id=1` | 7173 | 7176 |
| World 2 | `--world-id=2` | 7174 | 7177 |

Start the Login Server only once, and start each world only once. In multiworld mode the world's name, address, ports and type are taken from `servers.xml`; keep the settings in `config.lua` for standalone mode. In the example, `127.0.0.1` is suitable only for clients on the same computer. The root `<servers>` element may specify the Login Server's `loginPort` and `statusPort`; their defaults are 7171 and 7170.

## Windows: choosing the interface

The same Windows executable can use either the graphical administration interface (GUI) or a console. It starts the GUI automatically when available; `--console` starts the console directly, and `--gui` explicitly requests the default GUI. Do not use both options together. This choice is separate from the server role selected by `config.lua`:

- `loginOnlyWithLoginServer = true`: start the central Login Server first, then use it to start configured worlds. Keep it running while those worlds are active.
- `loginOnlyWithLoginServer = false`: start the standalone world selected by `worldId` in `config.lua`. The ID must exist in `data/XML/servers.xml`; there is no separate Login Server to manage worlds in this mode.

Stop the server before changing these settings. Configure the database and ports before startup. Do not run multiple instances against the same ports or database unless the setup explicitly supports it.

Open PowerShell in the repository root: the folder containing `config.lua`, `data` and the executable. If PowerShell opens elsewhere, type the following command after replacing the placeholder with the path to your own folder:

```powershell
Set-Location '<path-to-repository>'
```

The examples use the Release executable produced by CMake, `theotxserver-cmake.exe`. If you built the traditional Visual Studio solution, replace that name with `theotxserver.exe`; for a CMake Debug build use `theotxserver-cmake-debug.exe` instead. Keep a Debug executable and its matching PDB together.

### Start the graphical interface

From the repository root, start the server without an interface argument:

```powershell
.\theotxserver-cmake.exe
```

The graphical interface opens automatically without an interface selection dialog. After startup completes, click **Console mode** and confirm to switch that process to console control without stopping the server. GUI-only controls then become unavailable; stop and restart that process to restore them. A Login Server switched to console starts subsequently requested worlds in console mode; already running worlds keep their own interface. If a world's GUI cannot initialize, that world attempts console mode before loading.

To request the GUI explicitly, run this from the repository root instead:

```powershell
.\theotxserver-cmake.exe --gui
```

`--gui` still checks OpenGL; if initialization fails, the server attempts console mode before loading.

### Using the graphical interface

With `loginOnlyWithLoginServer = true`, the Login Server window displays **World Servers**, with buttons generated from the IDs and names in `servers.xml`. Once startup completes, click a closed world's button to request its start. Check the world's window and log to confirm it loaded successfully; an accepted start request alone is not confirmation. Do not start a managed world by running the executable directly.

With `loginOnlyWithLoginServer = false`, the window belongs to the standalone world instead. World controls include administration, reload and player panels. If startup asks a confirmation question, use the displayed response controls. To stop the environment, use **Shutdown** in the Login Server window and confirm; a world's own **Shutdown** controls only that world.

### Console interface

To choose the console even when the GUI is available, start from the repository root with:

```powershell
.\theotxserver-cmake.exe --console
```

You can also switch to **Console mode** from the GUI after startup. The server reports that special GUI functions are unavailable. If no console window is available or standard streams are redirected, the switch is refused and the GUI stays open. After startup completes, type a command in the console and press Enter:

| Command | Purpose |
|---|---|
| `help` | Show the available console commands. |
| `worlds` | List configured world IDs, names and reported states; Login Server only. |
| `start 0` | Ask the Login Server to start world ID `0`; replace `0` with an ID from `servers.xml`. |
| `shutdown` | Request a coordinated shutdown from the Login Server, or save and stop the current world. |

The example ID `0` is not a requirement; use the ID configured for your world. Check the logs and status after `start`: a request can fail, for example if a port is unavailable. A second request for the same world is rejected while its managed process is starting or running. A managed world started by a console-mode Login Server receives its own console. The commands `worlds` and `start` are not available for a standalone world or in a world console.

To use multiworld in the Windows console:

1. Stop the server. In `config.lua`, set `loginOnlyWithLoginServer = true` and save the file. Check the world IDs, names, addresses and distinct ports in `data/XML/servers.xml`.
2. From the repository root, start `.\theotxserver-cmake.exe --console`. This starts the Login Server; it does not automatically start the worlds.
3. Wait until the Login Server finishes loading. Type `worlds` and press Enter to see the configured IDs and their reported states.
4. Type `start 0` and press Enter to request world 0. Use its own console and `worlds` to check that it loaded. Repeat `start` with other configured IDs as needed; do not launch their executables directly.
5. Keep the Login Server open while the worlds run. To stop the environment, type `shutdown` in the Login Server console and wait for the world processes to exit.

If `loginOnlyWithLoginServer = false`, the executable starts the standalone `worldId` instead, so `worlds` and `start` cannot manage other worlds.

For startup confirmation questions, type `y` or `n` and press Enter. To stop the environment, type `shutdown` or press Ctrl+C in the Login Server console and wait for the managed processes to exit. If the shutdown request cannot be written, inspect the reported error and retry. Forced termination, closing the console window, logoff or Windows shutdown may impose time limits; completion of saves is not guaranteed.

The console does **not** provide the GUI's special administration, reload, player or serial-review panels. In particular, serial review requires the GUI and will stop rather than perform a review when the GUI is unavailable. The console mode is not a Windows Service. Startup requires usable standard input, standard output and standard error; server logs use standard output. Redirected streams are retained, but closing standard input after startup requests shutdown. Each managed world's console is separate from the Login Server's redirected output.

The chosen window is restored if minimized and the server asks Windows to bring it to the foreground. Windows can deny foreground focus; if that happens, select the flashing window from the taskbar.

### Automatic fallback and troubleshooting

The server attempts the actual OpenGL context and GUI backend initialization, including the graphics resources required by the interface. If initialization fails, it reports the problem and attempts to start in console mode instead. Check the console for the error and the `[CONSOLE]` notice. If the GUI stops unexpectedly afterward, startup is aborted or a coordinated shutdown is requested rather than switching interfaces. If usable console streams cannot be established, startup cannot continue. Update the graphics driver if you want to restore the GUI, or select `--console` intentionally for a machine without working graphics support.

## Native Linux

For multiworld, set `loginOnlyWithLoginServer = true` and check `data/XML/servers.xml` first. From the repository root in a Linux terminal, start the Login Server:

```bash
./theotxserver --login-server
```

In another terminal, start a world:

```bash
./theotxserver --world-id=0
```

Keep each process in its own terminal, replacing `0` with the configured ID when necessary. Check both logs for successful startup. Stop the worlds first, then stop the Login Server. These role arguments are for the Linux process layout; on Windows, use the Login Server controls described above for managed worlds.

## Ubuntu WSL from PowerShell

Stop any previous test worlds and Login Server through their normal shutdown controls before starting another test. Do not terminate unrelated server processes.

Start the Login Server from the mounted repository root:

```powershell
wsl -d Ubuntu-26.04 -- bash -c 'cd "/mnt/c/Users/<user>/<server-folder>" && exec ./theotxserver --login-server'
```

Start world 0 in another window:

```powershell
wsl -d Ubuntu-26.04 -- bash -c 'cd "/mnt/c/Users/<user>/<server-folder>" && exec ./theotxserver --world-id=0'
```

Replace the distribution name if yours differs, both path placeholders with the actual repository location, and `0` with the configured world ID if needed. These examples use your distribution's default user; ensure that user can access the repository and executable. Set `loginOnlyWithLoginServer = true` for this multiworld example.

Wait for messages similar to:

```text
[WORLD] Initializing world
[NETWORK] Binding services
[READY] Everything looks good -> starting game engine
[READY] OTXSERVER is ONLINE
```

Check the ports from PowerShell:

```powershell
Test-NetConnection 127.0.0.1 -Port 7171
Test-NetConnection 127.0.0.1 -Port 7172
```

Both commands should show `TcpTestSucceeded : True`. The 8.60 client should connect to `127.0.0.1`; do not enter the port in the IP Changer address field.

## Automatic Windows role selection

Without a role argument, the server starts the Login Server when `loginOnlyWithLoginServer` is enabled and its ports are available. When it is disabled, `worldId` selects the standalone world. Managed worlds are started by the Login Server interface, not by a graphical selector or a direct command.
