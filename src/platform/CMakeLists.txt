# Platform layer for the UNIX/macOS client: SDL2 window/event/input glue, Win32 API shims,
# and the file-backed MRegistry replacement.
add_library(gunz_client_base INTERFACE)

target_include_directories(gunz_client_base INTERFACE
	${CMAKE_CURRENT_SOURCE_DIR}
	${CMAKE_CURRENT_SOURCE_DIR}/../sdk/vma
	${CMAKE_CURRENT_SOURCE_DIR}/../sdk/stb
	${CMAKE_CURRENT_SOURCE_DIR}/../sdk/miniaudio
	${FREETYPE_INCLUDE_DIRS}
	${BULLET_INCLUDE_DIRS}
	${CMAKE_CURRENT_SOURCE_DIR}/../sdk/gli
	${CMAKE_CURRENT_SOURCE_DIR}/../sdk/glm)

# The engine sources are written against the Win32 API; this header supplies the types,
# constants and shims they expect and is force-included into every client translation unit.
target_compile_options(gunz_client_base INTERFACE
	-include ${CMAKE_CURRENT_SOURCE_DIR}/win32_compat.h)

target_compile_definitions(gunz_client_base INTERFACE GUNZ_CLIENT)

if (TARGET SDL2::SDL2)
	target_link_libraries(gunz_client_base INTERFACE SDL2::SDL2)
elseif (TARGET PkgConfig::SDL2)
	target_link_libraries(gunz_client_base INTERFACE PkgConfig::SDL2)
endif()
target_link_libraries(gunz_client_base INTERFACE
	Vulkan::Vulkan
	${FREETYPE_LIBRARIES})
target_compile_options(gunz_client_base INTERFACE -Wno-deprecated-declarations)

add_library(gunz_platform STATIC
	SdlWindow.cpp
	win32_system.cpp
	MRegistryPosix.cpp
	CmlPosix.cpp)
target_include_directories(gunz_platform PUBLIC
	../cml/Include)
target_link_libraries(gunz_platform PUBLIC gunz_client_base)
