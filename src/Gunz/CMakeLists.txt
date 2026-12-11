cmake_minimum_required(VERSION 3.5)
cmake_policy(SET CMP0015 NEW)

if (NOT GUNZ_BUILD_CLIENT)
	message(FATAL_ERROR "Gunz is only built with -DGUNZ_BUILD_CLIENT=ON (SDL2 + Vulkan/MoltenVK)")
endif()

# -------------------------------------------------------------------------------
# UNIX/macOS client: Vulkan (MoltenVK on macOS) + SDL2 + miniaudio + FreeType.
# -------------------------------------------------------------------------------
file(GLOB src
    "*.h"
    "*.cpp"
)

# Windows-only sources
set(excluded
	"${CMAKE_CURRENT_SOURCE_DIR}/upnp_win32.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/WinMain.cpp")
list(REMOVE_ITEM src ${excluded})

add_target(NAME Gunz_lib TYPE STATIC SOURCES "${src}")

target_include_directories(Gunz_lib
PUBLIC
	../sdk
	../CSCommon/Include
	../SafeUDP/Include
	../cml/Include
	../RealSpace2/Include
	../Mint2/Include
	../MCountryFilter/Include
	../sdk/rapidxml/include
	${LIBSODIUM_INCLUDE_DIRS}
	${BULLET_INCLUDE_DIRS}
INTERFACE
    .
)

target_link_libraries(Gunz_lib PUBLIC
	${ZLIB_LIBRARY}
	${LIBSODIUM_LINK_LIBRARIES}
	PkgConfig::OPUS
	PkgConfig::PORTAUDIO
	${BULLET_LIBRARIES}
	cml
	RealSpace2
	CSCommon
	Mint2
	SafeUDP
	gunz_platform
	gunz_client_base
)

target_compile_options(Gunz_lib
    PUBLIC -D_LOCATOR
    PRIVATE -DLIB_COMPILE)

add_target(NAME Gunz TYPE EXECUTABLE SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/WinMain.cpp")
target_link_libraries(Gunz PUBLIC Gunz_lib)

if (APPLE)
	# MoltenVK is loaded at runtime through the Vulkan loader (libvulkan.dylib), found by
	# find_package(Vulkan). Make the binary find a bundled loader/ICD next to it as well.
	set_target_properties(Gunz PROPERTIES BUILD_RPATH "@executable_path;/usr/local/lib;/opt/homebrew/lib")
endif()

install(
	TARGETS Gunz RUNTIME
	DESTINATION "client/"
)
