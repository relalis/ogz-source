file(GLOB src
    "Include/*.h"
    "Source/*.cpp"
)

add_target(NAME Mint2 TYPE STATIC SOURCES "${src}")

target_include_directories(Mint2 PUBLIC
	.
	Include)

target_link_libraries(Mint2 PUBLIC cml)

if (GUNZ_BUILD_CLIENT)
	target_link_libraries(Mint2 PUBLIC gunz_platform gunz_client_base)
endif()
