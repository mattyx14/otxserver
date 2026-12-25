# Modern, optimized RELEASE Makefile for TheOTXServer (Ubuntu 20+, C++14)
# ---------------------------------------------------------------------
# Quick usage:
#   make -> build optimized RELEASE binary ./theotxserver
#   make clean -> remove objects and binary
#
# Notes:
#   - C++14 is used: -std=c++14
#   - You can enable LTO by setting ENABLE_LTO=1 (default 0).
#   - Standalone Asio is included in the Linux SDK.
#   - Linux uses system packages for Lua, MySQL/MariaDB, GMP, and pugixml.
# ---------------------------------------------------------------------

# Binary
ROOT_DIR := ..
BIN := $(ROOT_DIR)/theotxserver
.DEFAULT_GOAL := all

# Compiler and basics
CXX ?= g++
CXXSTD := -std=c++14
OBJDIR := objects

# Use all available CPU cores unless the user specifies a job count explicitly.
JOBS ?= $(shell nproc 2>/dev/null || echo 1)
ifneq ($(filter -j%,$(MAKEFLAGS)),)
else ifneq ($(filter --jobs=%,$(MAKEFLAGS)),)
else
  MAKEFLAGS += -j$(JOBS)
endif

# You can override these from environment or command line:
#   make CXX=g++-9 ENABLE_LTO=1
ENABLE_LTO ?= 0
STRIP_ON_SUCCESS ?= 0
USE_CCACHE ?= 1

ifeq ($(USE_CCACHE),1)
  ifneq ($(shell command -v ccache 2>/dev/null),)
	CXX := ccache $(CXX)
  endif
endif

# Linux dependencies are obtained from the system through pkg-config.
LUA_CFLAGS := $(shell pkg-config --cflags lua5.5 2>/dev/null)
LUA_LIBS   := $(shell pkg-config --libs lua5.5 2>/dev/null)
ifeq ($(strip $(LUA_CFLAGS)$(LUA_LIBS)),)
  $(error Lua 5.5 development files are required. Install the lua5.5 development package or set PKG_CONFIG_PATH)
endif

MYSQL_CFLAGS := $(shell pkg-config --cflags mysqlclient 2>/dev/null)
MYSQL_LIBS   := $(shell pkg-config --libs mysqlclient 2>/dev/null)
ifeq ($(strip $(MYSQL_CFLAGS)$(MYSQL_LIBS)),)
  $(error MySQL/MariaDB client development files are required. Install default-libmysqlclient-dev)
endif

PUGIXML_CFLAGS := $(shell pkg-config --cflags pugixml 2>/dev/null)
PUGIXML_LIBS   := $(shell pkg-config --libs pugixml 2>/dev/null)
ifeq ($(strip $(PUGIXML_CFLAGS)$(PUGIXML_LIBS)),)
  $(error pugixml development files are required. Install libpugixml-dev)
endif

# Include paths
ASIO_DIR ?= otx-linux-sdk/asio/include
INCLUDE := -I. $(LUA_CFLAGS) $(MYSQL_CFLAGS) $(PUGIXML_CFLAGS) -I"$(ASIO_DIR)"

# Common defines & warnings
DEFINES := -D_REENTRANT -DNDEBUG -D__ROOT_PERMISSION__ -D__SSE2__ -DASIO_STANDALONE
WARNINGS := -Wall -Wextra -Wshadow

# Release flags.
# Do not use -march=native: retain compatibility when the binary is moved to
# another x86-64 processor.
OPT_FLAGS := -O3
COMMON_FLAGS := -pipe -pthread -fno-strict-aliasing -fdiagnostics-color=auto

# LTO support (optional)
ifeq ($(ENABLE_LTO),1)
  LTO_FLAGS := -flto
else
  LTO_FLAGS :=
endif

CXXFLAGS := $(CXXSTD) $(INCLUDE) $(DEFINES) $(WARNINGS) $(OPT_FLAGS) $(COMMON_FLAGS) $(LTO_FLAGS)

PCH := otpch.h.gch

# Linker flags (base libs)
LDFLAGS_BASE := $(LUA_LIBS) -lgmp \
	$(MYSQL_LIBS) $(PUGIXML_LIBS)

LDFLAGS := $(LDFLAGS_BASE)

EXTRASOURCES :=

# Source list (keep updated)
CXXSOURCES := actions.cpp allocator.cpp baseevents.cpp beds.cpp \
	chat.cpp combat.cpp condition.cpp configmanager.cpp \
	connection.cpp container.cpp creature.cpp creatureevent.cpp crashsave.cpp \
	cylinder.cpp database.cpp databasemanager.cpp databasemysql.cpp \
	depot.cpp dispatcher.cpp equipment.cpp fileloader.cpp \
	game.cpp $(EXTRASOURCES) globalevent.cpp group.cpp \
	gameservers.cpp \
	house.cpp housetile.cpp ioban.cpp ioguild.cpp sha1.cpp \
	iologindata.cpp iomap.cpp iomapserialize.cpp item.cpp \
	itemattributes.cpp items.cpp luascript.cpp mailbox.cpp \
	map.cpp monster.cpp monsters.cpp \
	movement.cpp networkmessage.cpp npc.cpp otpch.cpp \
	otserv.cpp outfit.cpp outputmessage.cpp party.cpp \
	player.cpp position.cpp protocol.cpp protocolgame.cpp \
	protocollogin.cpp quests.cpp \
	raids.cpp rsa.cpp scheduler.cpp scriptmanager.cpp \
	server.cpp spawn.cpp spectators.cpp spells.cpp \
	stats.cpp status.cpp talkaction.cpp teleport.cpp textlogger.cpp \
	thing.cpp tile.cpp tools.cpp trashholder.cpp \
	waitlist.cpp vocation.cpp xtea.cpp

# Derived variables
CXXOBJECTS := $(patsubst %.cpp,$(OBJDIR)/%.o,$(CXXSOURCES))
DEPS := $(CXXOBJECTS:.o=.d)

# Phony targets
.PHONY: all clean info asio pch

all: asio pch $(BIN)

pch: $(PCH)

$(PCH): otpch.h asio
	@mkdir -p $(dir $@)
	@printf "\033[K\033[0;32m[PCH]\033[0m $@ \033[1;33m[compiling...]\033[0m\r"
	@$(CXX) $(CXXFLAGS) -x c++-header -o $@ $< && { printf "\033[K\033[0;32m[PCH]\033[0m $@ \033[0;32m[OK]\033[0m\n"; }

# Verify that the repository-provided Asio headers are available.
asio:
	@test -f "$(ASIO_DIR)/asio.hpp" || { echo "Missing bundled Asio headers: $(ASIO_DIR)"; exit 1; }

# Main link rule
$(BIN): $(CXXOBJECTS)
	@echo "Linking $@"
	@$(CXX) $(CXXFLAGS) -o $@ $(CXXOBJECTS) $(LDFLAGS)
ifneq ($(STRIP_ON_SUCCESS),0)
	@strip --strip-unneeded $@ || true
endif
	@printf "\n\033[0;32m-----------[Successful compilation]-----------\033[0m\n\n"

# Compile rule (creates directories)
$(OBJDIR)/%.o: %.cpp $(PCH)
	@mkdir -p $(dir $@)
	@printf "\033[K\033[0;32m[CC]\033[0m $@ \033[1;33m[compiling...]\033[0m\r"
	@$(CXX) -c $(CXXFLAGS) -MMD -MP -o $@ $< && { printf "\033[K\033[0;32m[CC]\033[0m $@ \033[0;32m[OK]\033[0m\n" || true; }

# Include generated dependency files if they exist
-include $(DEPS)

clean:
	@printf "\033[1;33mCleaning...\033[0m\n"
	@rm -rf $(OBJDIR) $(BIN) ./$(PCH)

# Print build configuration (useful for CI logs)
info:
	@printf "Configuration:\n"
	@printf "  CXX=%s\n" "$(CXX)"
	@printf "  CXXFLAGS=%s\n" "$(CXXFLAGS)"
	@printf "  LDFLAGS=%s\n" "$(LDFLAGS)"
	@printf "  ASIO_DIR=%s\n" "$(ASIO_DIR)"
	@printf "  Sources: %d files\n" "$(words $(CXXSOURCES))"




