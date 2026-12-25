cmake_minimum_required(VERSION 3.16)

project(TheOTXServer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(OTX_UNITY_BUILD "Build source files in unity batches" ON)
option(OTX_POOL_ALLOCATOR "Enable the optional pooled global allocator" OFF)
set(CMAKE_UNITY_BUILD ${OTX_UNITY_BUILD})
set(CMAKE_UNITY_BUILD_BATCH_SIZE 16)


set(OTX_SOURCE_DIR "${CMAKE_SOURCE_DIR}/sources")

if(NOT ASIO_DIR)
	if(WIN32)
		set(ASIO_DIR "${OTX_SOURCE_DIR}/otx-windows-sdk/asio/include" CACHE PATH "Standalone Asio include directory")
	elseif(EXISTS "${OTX_SOURCE_DIR}/otx-linux-sdk/asio/include/asio.hpp")
		set(ASIO_DIR "${OTX_SOURCE_DIR}/otx-linux-sdk/asio/include" CACHE PATH "Standalone Asio include directory")
	else()
		message(FATAL_ERROR "Bundled standalone Asio was not found in sources/otx-linux-sdk/asio/include")
	endif()
endif()

if(WIN32)
	set(PUGIXML_SOURCE "${OTX_SOURCE_DIR}/otx-windows-sdk/pugixml/include/pugixml.cpp")
endif()

set(OTX_SOURCES
	"${OTX_SOURCE_DIR}/actions.cpp"
	"${OTX_SOURCE_DIR}/allocator.cpp"
	"${OTX_SOURCE_DIR}/baseevents.cpp"
	"${OTX_SOURCE_DIR}/beds.cpp"
	"${OTX_SOURCE_DIR}/chat.cpp"
	"${OTX_SOURCE_DIR}/combat.cpp"
	"${OTX_SOURCE_DIR}/condition.cpp"
	"${OTX_SOURCE_DIR}/configmanager.cpp"
	"${OTX_SOURCE_DIR}/connection.cpp"
	"${OTX_SOURCE_DIR}/container.cpp"
	"${OTX_SOURCE_DIR}/creature.cpp"
	"${OTX_SOURCE_DIR}/creatureevent.cpp"
	"${OTX_SOURCE_DIR}/crashsave.cpp"
	"${OTX_SOURCE_DIR}/cylinder.cpp"
	"${OTX_SOURCE_DIR}/database.cpp"
	"${OTX_SOURCE_DIR}/databasemanager.cpp"
	"${OTX_SOURCE_DIR}/databasemysql.cpp"
	"${OTX_SOURCE_DIR}/depot.cpp"
	"${OTX_SOURCE_DIR}/dispatcher.cpp"
	"${OTX_SOURCE_DIR}/fileloader.cpp"
	"${OTX_SOURCE_DIR}/game.cpp"
	"${OTX_SOURCE_DIR}/gameservers.cpp"
	"${OTX_SOURCE_DIR}/globalevent.cpp"
	"${OTX_SOURCE_DIR}/group.cpp"
	"${OTX_SOURCE_DIR}/house.cpp"
	"${OTX_SOURCE_DIR}/housetile.cpp"
	"${OTX_SOURCE_DIR}/ioban.cpp"
	"${OTX_SOURCE_DIR}/ioguild.cpp"
	"${OTX_SOURCE_DIR}/iologindata.cpp"
	"${OTX_SOURCE_DIR}/iomap.cpp"
	"${OTX_SOURCE_DIR}/iomapserialize.cpp"
	"${OTX_SOURCE_DIR}/item.cpp"
	"${OTX_SOURCE_DIR}/itemattributes.cpp"
	"${OTX_SOURCE_DIR}/items.cpp"
	"${OTX_SOURCE_DIR}/luascript.cpp"
	"${OTX_SOURCE_DIR}/mailbox.cpp"
	"${OTX_SOURCE_DIR}/map.cpp"
	"${OTX_SOURCE_DIR}/monster.cpp"
	"${OTX_SOURCE_DIR}/monsters.cpp"
	"${OTX_SOURCE_DIR}/movement.cpp"
	"${OTX_SOURCE_DIR}/networkmessage.cpp"
	"${OTX_SOURCE_DIR}/npc.cpp"
	# Keep explicitly listed to match the MSVC project and ensure consistent PCH generation.
	"${OTX_SOURCE_DIR}/otpch.cpp"
	"${OTX_SOURCE_DIR}/otserv.cpp"
	"${OTX_SOURCE_DIR}/outfit.cpp"
	"${OTX_SOURCE_DIR}/outputmessage.cpp"
	"${OTX_SOURCE_DIR}/party.cpp"
	"${OTX_SOURCE_DIR}/player.cpp"
	"${OTX_SOURCE_DIR}/position.cpp"
	"${OTX_SOURCE_DIR}/protocol.cpp"
	"${OTX_SOURCE_DIR}/protocolgame.cpp"
	"${OTX_SOURCE_DIR}/protocollogin.cpp"
	"${OTX_SOURCE_DIR}/quests.cpp"
	"${OTX_SOURCE_DIR}/raids.cpp"
	"${OTX_SOURCE_DIR}/rsa.cpp"
	"${OTX_SOURCE_DIR}/scheduler.cpp"
	"${OTX_SOURCE_DIR}/scriptmanager.cpp"
	"${OTX_SOURCE_DIR}/server.cpp"
	"${OTX_SOURCE_DIR}/sha1.cpp"
	"${OTX_SOURCE_DIR}/spawn.cpp"
	"${OTX_SOURCE_DIR}/spectators.cpp"
	"${OTX_SOURCE_DIR}/spells.cpp"
	"${OTX_SOURCE_DIR}/stats.cpp"
	"${OTX_SOURCE_DIR}/status.cpp"
	"${OTX_SOURCE_DIR}/talkaction.cpp"
	"${OTX_SOURCE_DIR}/teleport.cpp"
	"${OTX_SOURCE_DIR}/textlogger.cpp"
	"${OTX_SOURCE_DIR}/thing.cpp"
	"${OTX_SOURCE_DIR}/tile.cpp"
	"${OTX_SOURCE_DIR}/tools.cpp"
	"${OTX_SOURCE_DIR}/trashholder.cpp"
	"${OTX_SOURCE_DIR}/vocation.cpp"
	"${OTX_SOURCE_DIR}/waitlist.cpp"
	"${OTX_SOURCE_DIR}/equipment.cpp"
	"${OTX_SOURCE_DIR}/xtea.cpp"
)

if(WIN32)
	list(APPEND OTX_SOURCES "${PUGIXML_SOURCE}")
	list(APPEND OTX_SOURCES
		"${OTX_SOURCE_DIR}/windows_gui.cpp"
		"${CMAKE_SOURCE_DIR}/sources/thirdparty/imgui/imgui.cpp"
		"${CMAKE_SOURCE_DIR}/sources/thirdparty/imgui/imgui_draw.cpp"
		"${CMAKE_SOURCE_DIR}/sources/thirdparty/imgui/imgui_tables.cpp"
		"${CMAKE_SOURCE_DIR}/sources/thirdparty/imgui/imgui_widgets.cpp"
		"${CMAKE_SOURCE_DIR}/sources/thirdparty/imgui/backends/imgui_impl_win32.cpp"
		"${CMAKE_SOURCE_DIR}/sources/thirdparty/imgui/backends/imgui_impl_opengl3.cpp"
		"${CMAKE_SOURCE_DIR}/sources/thirdparty/imgui/misc/cpp/imgui_stdlib.cpp"
	)
endif()

add_executable(theotxserver ${OTX_SOURCES})
if(OTX_POOL_ALLOCATOR)
	target_compile_definitions(theotxserver PRIVATE OTX_ALLOCATOR_H)
endif()
set_target_properties(theotxserver PROPERTIES UNITY_BUILD_MODE GROUP)

# Keep regular sources in one unity group; legacy IO files use isolated groups.
set_source_files_properties(${OTX_SOURCES} PROPERTIES UNITY_GROUP "core_module")

if(WIN32)
	# Keep the Windows amalgamated implementation in its own Unity translation unit.
	set_source_files_properties(
		"${PUGIXML_SOURCE}"
		PROPERTIES UNITY_GROUP "core_module_pugixml"
	)
	set_source_files_properties(
		"${OTX_SOURCE_DIR}/windows_gui.cpp"
		"${CMAKE_SOURCE_DIR}/sources/thirdparty/imgui/imgui.cpp"
		"${CMAKE_SOURCE_DIR}/sources/thirdparty/imgui/imgui_draw.cpp"
		"${CMAKE_SOURCE_DIR}/sources/thirdparty/imgui/imgui_tables.cpp"
		"${CMAKE_SOURCE_DIR}/sources/thirdparty/imgui/imgui_widgets.cpp"
		PROPERTIES UNITY_GROUP "windows_gui_imgui"
	)
	set_source_files_properties(
		"${OTX_SOURCE_DIR}/windows_gui.cpp"
		PROPERTIES UNITY_GROUP "windows_gui"
	)
	set_source_files_properties(
		"${CMAKE_SOURCE_DIR}/sources/thirdparty/imgui/backends/imgui_impl_win32.cpp"
		PROPERTIES UNITY_GROUP "windows_gui_win32"
	)
	set_source_files_properties(
		"${CMAKE_SOURCE_DIR}/sources/thirdparty/imgui/backends/imgui_impl_opengl3.cpp"
		PROPERTIES UNITY_GROUP "windows_gui_opengl3"
	)
	set_source_files_properties(
		"${CMAKE_SOURCE_DIR}/sources/thirdparty/imgui/misc/cpp/imgui_stdlib.cpp"
		PROPERTIES UNITY_GROUP "windows_gui_stdlib"
	)
endif()
set_source_files_properties(
	"${OTX_SOURCE_DIR}/iologindata.cpp"
	PROPERTIES UNITY_GROUP "core_module_iologindata"
)
set_source_files_properties(
	"${OTX_SOURCE_DIR}/iomapserialize.cpp"
	PROPERTIES UNITY_GROUP "core_module_iomapserialize"
)
set_source_files_properties(
	"${OTX_SOURCE_DIR}/equipment.cpp"
	PROPERTIES UNITY_GROUP "equipment"
)

target_include_directories(theotxserver PRIVATE
	"${OTX_SOURCE_DIR}"
	"${ASIO_DIR}"
)

if(WIN32)
	target_include_directories(theotxserver PRIVATE
		"${CMAKE_SOURCE_DIR}/sources/thirdparty/imgui"
	)
	target_compile_definitions(theotxserver PRIVATE OTX_ENABLE_WINDOWS_GUI)
	target_compile_definitions(theotxserver PRIVATE IMGUI_DEFINE_MATH_OPERATORS)
endif()

target_compile_definitions(theotxserver PRIVATE
	_REENTRANT
	NDEBUG
	__ROOT_PERMISSION__
	__SSE2__
	ASIO_STANDALONE
)

if(MSVC)
	target_precompile_headers(theotxserver PRIVATE "${OTX_SOURCE_DIR}/otpch.h")
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
	# The traditional Makefile creates otpch.h.gch beside otpch.h. Remove that
	# compiler-specific artifact before CMake builds, because CMake does not use it
	# and GCC otherwise diagnoses the incompatible implicit PCH.
	file(REMOVE "${OTX_SOURCE_DIR}/otpch.h.gch")
	set_source_files_properties("${OTX_SOURCE_DIR}/otpch.cpp" PROPERTIES COMPILE_OPTIONS "-Winvalid-pch")
endif()

if(MSVC)
	set_property(TARGET theotxserver PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
	set(OTX_WINDOWS_SDK_DIR "${OTX_SOURCE_DIR}/otx-windows-sdk")
	set(OTX_WINDOWS_INCLUDE_DIRS
		"${OTX_WINDOWS_SDK_DIR}/pugixml/include"
		"${OTX_WINDOWS_SDK_DIR}/lua/include"
		"${OTX_WINDOWS_SDK_DIR}/mysql-connector-c/include"
		"${OTX_WINDOWS_SDK_DIR}/mysql-connector-c/include/mysql"
		"${OTX_WINDOWS_SDK_DIR}/mpir/include"
		"${OTX_WINDOWS_SDK_DIR}/zlib/include"
	)
	set(OTX_WINDOWS_LIBRARY_DIRS
		"${OTX_WINDOWS_SDK_DIR}/pugixml"
		"${OTX_WINDOWS_SDK_DIR}/mysql-connector-c/lib64"
		"${OTX_WINDOWS_SDK_DIR}/mpir/lib64"
		"${OTX_WINDOWS_SDK_DIR}/lua/lib64"
		"${OTX_WINDOWS_SDK_DIR}/zlib/lib64"
	)

	target_include_directories(theotxserver PRIVATE ${OTX_WINDOWS_INCLUDE_DIRS})
	target_link_directories(theotxserver PRIVATE ${OTX_WINDOWS_LIBRARY_DIRS})
	target_compile_definitions(theotxserver PRIVATE
		WIN64
	)
	set_property(TARGET theotxserver PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
	target_compile_options(theotxserver PRIVATE
		$<$<CONFIG:Debug>:/Od>
		$<$<CONFIG:Debug>:/Zi>
		$<$<CONFIG:Debug>:/RTC1>
		$<$<CONFIG:Debug>:/bigobj>
		$<$<CONFIG:Release>:/O2>
		$<$<CONFIG:Release>:/GL>
		$<$<CONFIG:Release>:/MP>
	)
	set_property(TARGET theotxserver APPEND_STRING PROPERTY LINK_FLAGS_DEBUG " /DEBUG:FULL")
	set_property(TARGET theotxserver APPEND_STRING PROPERTY LINK_FLAGS_RELEASE " /LTCG /OPT:REF /OPT:ICF")
	target_link_libraries(theotxserver PRIVATE
		ws2_32
		opengl32
		gdi32
		lua
		mpir
		libmariadbclient
		zlibstat
		crypt32
		secur32
		shlwapi
		dbghelp
	)
else()
	target_compile_options(theotxserver PRIVATE
		$<$<CONFIG:Debug>:-O0>
		$<$<CONFIG:Debug>:-g>
		$<$<CONFIG:Release>:-O3>
		$<$<CONFIG:Release>:-flto>
		-Wall
		-Wextra
		-Wshadow
		-fno-strict-aliasing
	)
	set_property(TARGET theotxserver PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
	find_package(Threads REQUIRED)
	find_package(PkgConfig REQUIRED)
	message(STATUS "Configuring Lua dependency: lua5.5")
	pkg_check_modules(LUA REQUIRED IMPORTED_TARGET lua5.5)
	pkg_check_modules(MYSQL REQUIRED IMPORTED_TARGET mysqlclient)
	pkg_check_modules(GMP REQUIRED IMPORTED_TARGET gmp)
	pkg_check_modules(PUGIXML REQUIRED IMPORTED_TARGET pugixml)

	target_link_libraries(theotxserver PRIVATE
		Threads::Threads
		PkgConfig::LUA
		PkgConfig::MYSQL
		PkgConfig::GMP
		PkgConfig::PUGIXML
	)
endif()

if(WIN32)
	set(OTX_RUNTIME_OUTPUT_NAME "theotxserver-cmake")
else()
	set(OTX_RUNTIME_OUTPUT_NAME "theotxserver")
endif()

set_target_properties(theotxserver PROPERTIES
	OUTPUT_NAME "${OTX_RUNTIME_OUTPUT_NAME}"
	OUTPUT_NAME_DEBUG "${OTX_RUNTIME_OUTPUT_NAME}-debug"
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}"
)

if(WIN32)
	target_sources(theotxserver PRIVATE
		"${CMAKE_SOURCE_DIR}/sources/msvc/TheOTXServer.rc"
	)
	set_target_properties(theotxserver PROPERTIES WIN32_EXECUTABLE TRUE)
	set_target_properties(theotxserver PROPERTIES
		RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_SOURCE_DIR}"
		RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_SOURCE_DIR}"
		PDB_OUTPUT_DIRECTORY_DEBUG "${CMAKE_SOURCE_DIR}"
	)
endif()
