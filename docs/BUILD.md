# Build OTX Server 2

[Documentation index](README.md) | [Database setup](MYAAC.md) | [Login Server setup](LOGIN_SERVER.md)

This guide explains how to build the server on Windows, native Linux and Ubuntu in WSL. Run the commands from the repository root unless a step says otherwise. CMake is the official build path; a traditional Windows solution and a legacy Linux Makefile are also included.

## Contents

- [Download the repository](#download-the-repository)
- [Platform support](#platform-support)
- [GitHub Actions](#github-actions)
- [Windows requirements](#windows-requirements)
  - [CMake from a terminal](#windows-cmake-from-a-terminal)
  - [CMake in Visual Studio](#windows-cmake-in-visual-studio)
  - [Traditional Visual Studio solution](#windows-traditional-visual-studio-solution)
- [Linux and Ubuntu in WSL requirements](#linux-and-ubuntu-in-wsl-requirements)
  - [Native Linux: CMake](#native-linux-cmake)
  - [Ubuntu in WSL: CMake](#ubuntu-in-wsl-cmake)
  - [Legacy Linux Makefile](#legacy-linux-makefile)
- [Linux build with Docker](#linux-build-with-docker)
- [Optional pooled allocator](#optional-pooled-allocator)
- [Running the server](#running-the-server)
- [Troubleshooting](#troubleshooting)
- [GitHub Actions artifacts](#github-actions-artifacts)

## Download the repository

Open PowerShell on Windows or a terminal on Linux, and type:

```text
git clone --branch otxserv2 --single-branch --recurse-submodules https://github.com/mattyx14/otxserver.git
cd otxserver
```

The first command downloads the `otxserv2` branch and its pinned ImGui submodule, which is required for Windows builds. The second enters the repository root, which contains `CMakeLists.txt`, `config.lua` and `data`. If you already cloned without submodules, run `git submodule update --init --recursive` from the repository root before building.

## Platform support

The supported targets are Windows x64, native Linux x86-64 and Ubuntu x86-64 in WSL. The processor must support SSE2. Do not use `-march=native` when building a binary for other computers, because it may make the binary incompatible with their processors.

## GitHub Actions

Pushes and pull requests targeting `otxserv2` build the submitted revision using the Windows and Linux Release presets. The workflow initializes the pinned ImGui submodule and uploads the resulting binaries as artifacts. It checks compilation and binary creation; it does not test the GUI, multiworld operation, or crash recovery.

The Windows job uses `windows-2025-vs2026` to match the Visual Studio 2026 preset. GitHub has [started deprecating the Visual Studio 2026 runner labels](https://github.com/actions/runner-images/issues/15373); check runner availability before a release and update the build configuration when a supported replacement has been validated.

## Windows requirements

Install Visual Studio Community 2026 with the desktop development workload, MSVC v145 x64 tools, CMake tools and a compatible Windows 11 SDK. Install Git for Windows and the [Microsoft Visual C++ Redistributable x64](https://aka.ms/vc14/vc_redist.x64.exe) as part of Windows setup. The Windows dependencies, including standalone Asio 1.32.0, Lua 5.5, pugixml 1.16, MariaDB Connector/C, MPIR and zlib, are supplied under `sources\otx-windows-sdk`; do not prepare Asio separately.

The Windows builds use `/MT`, which links the Microsoft runtime statically. The current Windows x64 CMake executable was inspected and directly imports Windows system DLLs, not separate Lua, MySQL or Microsoft runtime DLLs. This observation applies to that executable, not every custom build or DLL loaded later. Do not remove Windows system DLLs or assume a different binary has the same dependencies.

To inspect a particular binary, open **Developer PowerShell for VS 2026** in the repository root and run `dumpbin /dependents .\theotxserver-cmake.exe`, replacing the executable name if needed. The output lists its direct DLL imports; it does not prove which libraries another component may load at runtime.

### Windows: CMake from a terminal

Open **Developer PowerShell for VS 2026**, change to the repository root and type:

```powershell
cmake --preset windows
cmake --build --preset windows-release --clean-first --parallel
```

The first command configures the Windows x64 build in `build\windows-all-static`. The second removes the previous build outputs and compiles Release in parallel. The executable is `theotxserver-cmake.exe` in the repository root. For Debug, use `cmake --build --preset windows-debug --parallel` after configuration; the output is `theotxserver-cmake-debug.exe`.

### Windows: CMake in Visual Studio

1. Open Visual Studio and choose **File > Open > Folder**.
2. Select the repository root, not just the `sources` directory.
3. Wait for CMake configuration to finish.
4. Select `windows-release` and choose **Build > Build All** or press `Ctrl+Shift+B`.

This produces the CMake executable described above. Configuration errors must be resolved before building.

### Windows: traditional Visual Studio solution

Open `sources\msvc\TheOTXServer.sln`, select `Release` and `x64`, then choose **Build > Rebuild Solution**. The result is `theotxserver.exe` in the repository root.

Alternatively, in Developer PowerShell from the repository root, run:

```powershell
msbuild .\sources\msvc\TheOTXServer.sln /t:Rebuild /p:Configuration=Release /p:Platform=x64 /m
```

This rebuilds the traditional solution with the static Microsoft runtime. For Debug, select `Debug|x64` in the IDE or change `Configuration=Release` to `Configuration=Debug` in the command.

The traditional Debug build creates `theotxserver-debug.exe` and its PDB in the repository root. Keep a Debug executable and its matching PDB together when investigating a crash. Windows crash diagnostics write `crash_report.log`, `crash_dump.dmp` and historical dumps under `server-runtime/crash`.

## Linux and Ubuntu in WSL requirements

Use an Ubuntu terminal, including the Ubuntu terminal inside WSL. Install the build tools and system packages:

```bash
sudo apt update
sudo apt install -y git build-essential cmake pkg-config \
  lua5.5 liblua5.5-dev libpugixml-dev default-libmysqlclient-dev libgmp-dev
```

The Lua 5.5 development packages must be available in the configured Ubuntu repositories. Linux uses system libraries and the bundled standalone Asio 1.32.0 headers at `sources/otx-linux-sdk/asio/include`; it does not use the Windows SDK.

Check the required package metadata before configuring:

```bash
pkg-config --modversion lua5.5
pkg-config --modversion pugixml
pkg-config --modversion mysqlclient
pkg-config --modversion gmp
```

If a package cannot be found, install its development package or correct the system's `pkg-config` configuration. If bundled Asio is missing, restore the repository's Linux SDK before configuring; CMake does not download it.

### Native Linux: CMake

In the Linux terminal, change to the repository root and run:

```bash
cmake --preset linux
cmake --build --preset linux-release --clean-first --parallel
```

The first command configures `build/linux`; the second removes previous build outputs and compiles Release. The executable is `theotxserver` in the repository root.

For a Debug build, configure the same directory explicitly for Debug, then build it:

```bash
cmake --preset linux -DCMAKE_BUILD_TYPE=Debug
cmake --build build/linux --clean-first --parallel
```

The Debug output is `theotxserver-debug`. To return to Release, repeat the Release commands above; the `linux` preset sets the build type back to Release.

### Ubuntu in WSL: CMake

Open Ubuntu from the Windows Start menu. If the repository is on a Windows drive, use its actual mounted path, for example:

```bash
cd "/mnt/c/Users/<user>/<repository-folder>"
```

Replace both placeholders with your own directory names. From the repository root, run:

```bash
cmake --preset wsl-ubuntu
cmake --build --preset wsl-ubuntu-release --clean-first --parallel
```

The first command configures `build/wsl-ubuntu`; the second cleans and builds Release. Run these commands inside Ubuntu, not in PowerShell. The executable is `theotxserver` in the repository root.

For a WSL Debug build, use these commands inside Ubuntu:

```bash
cmake --preset wsl-ubuntu -DCMAKE_BUILD_TYPE=Debug
cmake --build build/wsl-ubuntu --clean-first --parallel
```

The Debug output is `theotxserver-debug`. Repeat the Release commands above to reconfigure this directory for Release.

### Legacy Linux Makefile

A traditional `sources/Makefile` is present for existing workflows, but CMake is the official path. With the Linux dependencies and bundled Asio already installed, its default build can be run from the repository root:

```bash
make --directory=sources clean
make --directory=sources
```

The first command removes the Makefile's previous objects and its `theotxserver` output; the second compiles the default Release build. The optional allocator settings below are documented for CMake and the traditional Windows solution, not this legacy Makefile.

## Linux build with Docker

The repository includes a Docker build environment based on Ubuntu 26.04. Install Docker on the Linux host and verify that the Docker service is running. The image installs the Linux build dependencies itself, but the repository must contain the bundled Linux Asio headers. This method builds the server; it does not start the server or configure a database.

From a terminal in the repository root, run:

```bash
docker build --tag otxserver-builder .
docker create --name otxserver-builder-output otxserver-builder
docker cp otxserver-builder-output:/src/theotxserver ./theotxserver-docker
docker rm otxserver-builder-output
```

Run the next command only if the previous one succeeds. The commands build the image, create a stopped container, copy its Linux executable to `theotxserver-docker` in the repository root, and remove that container. Depending on your Docker configuration, you may need to run each command with `sudo`.

## Optional pooled allocator

An allocator manages memory requested by the server while it is running. This optional allocator works the same way on Windows, Linux and WSL: it keeps a limited number of freed small memory blocks so they can be reused instead of requesting new blocks from the system each time. Larger blocks are returned to the system when freed. The operating system releases the cached memory when the server exits; retaining this bounded cache while it runs is intentional.

Reusing memory may reduce allocation overhead, but it does not guarantee better performance. Measure it with your own server workload before deciding whether to use it. It affects allocations made through the server's global allocation operators, not every allocation made by external libraries.

The allocator is **disabled by default**, preserving the existing allocation behavior. This is a build-time option, not a setting in `config.lua`: changing it requires configuring and rebuilding the server. `OTX_ALLOCATOR_H` is the activation definition used by the build.

### When and how to try it

Leave the allocator disabled if your server runs well or you have not measured an allocation-related performance problem. Consider testing it when a busy server repeatedly creates and removes many objects, handles frequent messages, or runs large fights with many players and monsters. These situations do not necessarily mean the allocator will help.

To compare it safely on Windows, Linux or WSL:

1. Use a separate test environment with its own database and configuration; do not experiment with your live world or start two servers on the same ports.
2. Build with the allocator **off**, start the test server, and repeat a representative scenario, such as a busy fight. Record CPU usage, memory usage and any noticeable delays. On Windows, Task Manager can show CPU and memory; on Linux or WSL, use a system monitor such as `top`.
3. Stop the test server. Follow the appropriate **ON** build commands below, then start the test server again. Repeat the same scenario for a similar amount of time with a comparable number of players and monsters.
4. Compare the results. Keep the allocator enabled only if the improvement is repeatable and the server remains stable. If performance is unchanged or worse, or problems appear, rebuild with it **off** using the instructions below.

The allocator keeps some memory cached until the process exits, so memory usage alone does not establish a leak or an improvement. The current executable is not changed until you rebuild it with the chosen setting.

### Build with the allocator

To enable it for Windows CMake, run from the repository root in Developer PowerShell:

```powershell
cmake --preset windows -DOTX_POOL_ALLOCATOR=ON
cmake --build --preset windows-release --clean-first --parallel
```

For the traditional Windows solution, run from the repository root in Developer PowerShell:

```powershell
msbuild .\sources\msvc\TheOTXServer.sln /t:Rebuild /p:Configuration=Release /p:Platform=x64 /p:OTXPoolAllocator=true /m
```

To enable it for native Linux, run from the repository root in a Linux terminal:

```bash
cmake --preset linux -DOTX_POOL_ALLOCATOR=ON
cmake --build --preset linux-release --clean-first --parallel
```

For Ubuntu in WSL, run from the repository root inside Ubuntu:

```bash
cmake --preset wsl-ubuntu -DOTX_POOL_ALLOCATOR=ON
cmake --build --preset wsl-ubuntu-release --clean-first --parallel
```

Each CMake build directory retains its own setting. To return to the default allocator, repeat the appropriate configure command with `-DOTX_POOL_ALLOCATOR=OFF`, then run its clean build command. For the traditional Windows solution, omit `OTXPoolAllocator` or set it to `false` and rebuild.

The allocator was compiled and tested on Windows; its Linux and WSL builds have not yet been validated.

## Running the server

Run the server from the repository root so it can locate `config.lua` and `data`. Configure the database and world settings first. See [the Login Server guide](LOGIN_SERVER.md) for startup instructions. On Windows, the Login Server manages world startup.

On Windows, start `.\theotxserver-cmake.exe` from PowerShell in the repository root. The graphical interface starts automatically when OpenGL is available; `--console` starts directly in console mode. After startup, the GUI's **Console mode** button switches the current process to console control without stopping the server. Restart that process to restore the GUI. If OpenGL initialization fails, the server attempts to start in console mode. The console requires usable standard input, standard output and standard error, and server logs are written to standard output. It does not provide the GUI-only administration panels. See [the Login Server guide](LOGIN_SERVER.md#windows-choosing-the-interface) for standalone versus multiworld setup, world startup, console commands, shutdown and troubleshooting.

## Troubleshooting

- **CMake selects a Linux generator on Windows:** open Developer PowerShell and use the `windows` preset. Do not run Linux or WSL presets from PowerShell.
- **Lua 5.5 or another package is missing on Linux:** install the corresponding development package and check it with `pkg-config` inside the same Linux or WSL environment.
- **Asio is missing on Linux:** restore `sources/otx-linux-sdk/asio/include` from the repository; do not point Linux at the Windows SDK.
- **`data` or `config.lua` cannot be found:** start the server from the repository root.
- **Database connection fails:** building does not require a running database, but running the server requires a configured MySQL or MariaDB instance.

## GitHub Actions artifacts

The `.github/workflows/cmake-build.yml` workflow builds Windows and Linux Release binaries for the `otxserv2` branch. After a successful run, open the workflow summary on GitHub and download `theotxserver-windows-x64` for Windows or `theotxserver-linux-x64` for Linux. These artifacts contain the corresponding CMake executable.

For database setup, see [the MyAAC and database guide](MYAAC.md). The [documentation index](README.md) lists the other guides.
