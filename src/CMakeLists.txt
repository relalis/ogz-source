project("Open GunZ")

cmake_minimum_required(VERSION 3.5)

enable_testing()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake")

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

set(CMAKE_INSTALL_PREFIX "${CMAKE_CURRENT_LIST_DIR}/../install")

include(macros)

# ---------------------------------------------------------------------------------
# Client (Gunz) port: Vulkan / MoltenVK + SDL2 + miniaudio + FreeType.
# Default ON on macOS. The client and the dedicated-server libraries share target
# names (RealSpace2, cml, ...) with different source lists, so build one or the other.
# ---------------------------------------------------------------------------------
if (APPLE)
	set(_gunz_client_default ON)
else()
	set(_gunz_client_default OFF)
endif()
option(GUNZ_BUILD_CLIENT "Build the Gunz game client (SDL2 + Vulkan/MoltenVK)" ${_gunz_client_default})
if (GUNZ_BUILD_CLIENT)
	set(GUNZ_BUILD_SERVER_DEFAULT OFF)
else()
	set(GUNZ_BUILD_SERVER_DEFAULT ON)
endif()
option(GUNZ_BUILD_SERVER "Build MatchServer, Locator, PatchCreator, launcher" ${GUNZ_BUILD_SERVER_DEFAULT})
if (GUNZ_BUILD_CLIENT AND GUNZ_BUILD_SERVER AND NOT WIN32)
	message(FATAL_ERROR "GUNZ_BUILD_CLIENT and GUNZ_BUILD_SERVER cannot both be ON (they build RealSpace2 differently). Build the server on Linux with -DGUNZ_BUILD_CLIENT=OFF.")
endif()

if(MSVC)
	ucm_set_runtime(STATIC)
	ucm_add_flags(/Zi)
	ucm_add_linker_flags(EXE CONFIG Release /DEBUG /OPT:REF /OPT:ICF)

	ucm_add_linker_flags(/ignore:4099 /ignore:4221)
	ucm_add_flags(-D_WINSOCK_DEPRECATED_NO_WARNINGS -D_CRT_SECURE_NO_WARNINGS)
else()
 	ucm_add_flags(-g -fno-strict-aliasing -fno-strict-overflow -fwrapv -DNDEBUG)
 	if (GUNZ_BUILD_CLIENT)
 		ucm_add_flags(CXX --std=c++17)
 	else()
 		ucm_add_flags(CXX --std=c++14)
 	endif()
endif()

if (WIN32)
	add_project_subdir(sdk/zlib)
	add_project_subdir(sdk/curl)
	
	set(LIBSODIUM_INCLUDE_DIRS "${CMAKE_CURRENT_LIST_DIR}/sdk/libsodium/include")
	add_project_subdir(sdk/libsodium)

	set(LIBSQLITE3_INCLUDE_DIR "${CMAKE_CURRENT_LIST_DIR}/sdk/sqlite/include")
	add_project_subdir(sdk/sqlite)
else()
	add_project_subdir(sdk/pevents)
	find_package(ZLIB REQUIRED)
	find_package(libcurl)
	find_package(libsqlite)
	find_package(libsodium)
	Include(FindOpenSSL)
endif()

if (GUNZ_BUILD_CLIENT)
	find_package(PkgConfig REQUIRED)
	find_package(SDL2 CONFIG QUIET)
	if (NOT SDL2_FOUND)
		pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
	endif()
	find_package(Freetype REQUIRED)
	find_package(Vulkan REQUIRED)
	# Prefer pkg-config / BulletConfig.cmake (Homebrew), fall back to the FindBullet module.
	pkg_check_modules(BULLET_PC QUIET bullet)
	if (BULLET_PC_FOUND)
		set(BULLET_INCLUDE_DIRS ${BULLET_PC_INCLUDE_DIRS})
		set(BULLET_LIBRARIES ${BULLET_PC_LINK_LIBRARIES})
	else()
		find_package(Bullet CONFIG QUIET)
		if (NOT Bullet_FOUND AND NOT BULLET_FOUND)
			find_package(Bullet REQUIRED)
		endif()
	endif()
	message(STATUS "Bullet include: ${BULLET_INCLUDE_DIRS}  libs: ${BULLET_LIBRARIES}")
	pkg_check_modules(OPUS REQUIRED IMPORTED_TARGET opus)
	pkg_check_modules(PORTAUDIO REQUIRED IMPORTED_TARGET portaudio-2.0)
endif()

add_project_subdir(sdk/rapidxml)
add_project_subdir(sdk/rapidjson)
add_project_subdir(sdk/ini)

if (WIN32)
	add_project_subdir(sdk/bullet)
	add_project_subdir(sdk/portaudio)
	add_project_subdir(sdk/opus)
	add_project_subdir(sdk/imgui)
endif()


set(UCM_UNITY_BUILD ON)
if (GUNZ_BUILD_CLIENT)
	add_subdirectory(platform)
endif()
add_project_subdir(cml)
if (GUNZ_BUILD_SERVER)
	add_project_subdir(launcher)
	add_project_subdir(PatchCreator)
endif()
add_project_subdir(CSCommon)
add_project_subdir(SafeUDP)
if (GUNZ_BUILD_CLIENT)
	# The shared libraries above keep their unity builds (some sources rely on includes
	# pulled in by earlier files); the client-specific targets are built per-file.
	set(UCM_UNITY_BUILD OFF)
endif()
add_project_subdir(RealSpace2)
if (GUNZ_BUILD_SERVER)
	add_project_subdir(Locator)
	add_project_subdir(MatchServer)
endif()
if (GUNZ_BUILD_CLIENT)
	add_project_subdir(Mint2)
	add_project_subdir(Gunz)
elseif (WIN32)
	# The Windows build of the game client was removed (it depended on Direct3D 9, DirectInput,
	# FMOD and DirectSound). The client is the SDL2 + Vulkan/MoltenVK port: -DGUNZ_BUILD_CLIENT=ON.
	add_project_subdir(PartsIndexer)
endif()
