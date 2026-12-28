# OTX Server

## Builds
[![CI](https://github.com/mattyx14/otxserver/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/mattyx14/otxserver/actions/workflows/ci.yml?query=branch%3Amain)

The CI workflow includes checks, Lua tests, and builds for Windows, Linux, macOS, and Docker. Build jobs run when the relevant files change or when the workflow is started manually.

## About the project

OTX Server is an open-source OpenTibia server based on [Canary](https://github.com/opentibiabr/canary). This branch contains the modern OTX Server codebase, with C++ sources, Lua scripts, game data, and tools for building and running the server.

## Project highlights

- C++ server with Lua scripts and configurable game data.
- CMake and vcpkg configuration, with Windows, Linux, macOS, and Docker builds in CI.
- MySQL/MariaDB database support and a server schema.
- Automated checks and Lua tests through GitHub Actions.

## Documentation

- [Windows build guide](https://github.com/mattyx14/otxserver/wiki/Compiling-on-Windows-(OTX-6-))
- [GitHub Actions](https://github.com/mattyx14/otxserver/actions)
- [Project license](LICENSE)

## OpenTibia community

Community sites with downloads, support, tutorials, scripts, and other resources:
* [OTServ Brasil](https://docs.opentibiabr.com/) - [Português/English]
* [Tibiaking](https://tibiaking.com/) - [Português]
* [OTLand](https://otland.net/) - [English]
* [Tibia Face](https://tibiaface.foroactivo.com/) - [Español]

## Other OTX Server generations

[OTX Server 2](https://github.com/mattyx14/otxserver/tree/otxserv2) is the actively maintained classic server, based on the TFS 0.3.7/0.4 generation and focused on 8.6. It has its own code, data, documentation, and license.

[![OTX Server 2 CMake builds](https://github.com/mattyx14/otxserver/actions/workflows/cmake-build.yml/badge.svg?branch=otxserv2)](https://github.com/mattyx14/otxserver/actions/workflows/cmake-build.yml?query=branch%3Aotxserv2)

This workflow builds OTX Server 2 with CMake on Windows and Linux.

The former OTX Server 3, 4, 5, and 6 branches are preserved as [historical archive tags](https://github.com/mattyx14/otxserver/tags). They remain available for reference but are no longer active development branches.

## License

The `main` branch includes the [GNU General Public License, version 2](LICENSE). OTX Server 2 has a separate [GNU General Public License, version 3](https://github.com/mattyx14/otxserver/blob/otxserv2/LICENSE) in its own branch. Check the license in the branch you use.

## Contacts OTX Server 2:
- <b>Matty(English & Spanish):</b><br>
Facebook: https://www.facebook.com/Mattyx14/<br>
E-mail: darkylive@live.com.mx<br>
Whatsapp: +5213173832937<br>

- <b>Reason(English & Portuguese):</b><br>
Discord: Reason#2913

- <b>FeeTads(Portuguese):</b><br>
E-mail: felps18.082@gmail.com<br>
Whatsapp: +55 41 9 84036942<br>
Discord: FeeTads#0246

## Special Thanks

- Our contributors ([Canary](https://github.com/opentibiabr/canary/graphs/contributors) | [OTServBR-Global](https://github.com/opentibiabr/otservbr-global/graphs/contributors)).

## Supporting the upstream project

The [OTServBR donation page](https://docs.opentibiabr.com/home/donate) supports the upstream project, Canary. To support OTX Server 2 instead, see the [OTX Server 2 README](https://github.com/mattyx14/otxserver/tree/otxserv2#support-otx-server-2).

## Project supported by JetBrains

We extend our heartfelt gratitude to Jetbrains for generously granting us licenses to collaborate on this and various
other open-source initiatives.

<a href="https://jb.gg/OpenSourceSupport/?from=https://github.com/opentibiabr/canary/">
  <img src="https://resources.jetbrains.com/storage/products/company/brand/logos/jb_beam.svg" alt="JetBrains" width="150" />
</a>

## Partners

[![Supported by OTServ Brasil](https://raw.githubusercontent.com/otbr/otserv-brasil/main/otbr.png)](https://forums.otserv.com.br)