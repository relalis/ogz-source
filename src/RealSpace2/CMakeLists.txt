cmake_policy(SET CMP0015 NEW)

link_directories()

if (GUNZ_BUILD_CLIENT)
file(GLOB src
    "Include/*.h"
    "Source/*.cpp"
    "Gfx/*.h"
    "Gfx/*.cpp"
)
elseif (UNIX)
set(src Source/RBspObject.cpp Source/RAnimation.cpp Source/RAnimationMgr.cpp Source/RAnimationFile.cpp
	Source/RMath.cpp Source/RAnimationNode.cpp Source/RMeshNodeStringTable.cpp Source/RealSpace2.cpp
	Source/RMeshUtil.cpp Source/RNavigationMesh.cpp Source/RMaterialList.cpp Source/RLenzFlare.cpp
	Source/RSolidBsp.cpp Source/RLightList.cpp Source/RDummyList.cpp Source/ROcclusionList.cpp
	Source/RAStar.cpp Source/LightmapGenerator.cpp Source/RNavigationNode.cpp Source/RToken.cpp)
else()
file(GLOB src
    "Include/*.h"
    "Source/*.cpp"
)
endif()

if (NOT GUNZ_BUILD_CLIENT)
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -D_USE_GDIPLUS")
endif()

add_target(NAME RealSpace2 TYPE STATIC SOURCES "${src}")

target_include_directories(RealSpace2 PUBLIC
	.
	Include
	../cml/Include
	../RealSpace/Include
	../sdk)

target_link_libraries(RealSpace2 PUBLIC cml rapidxml)



if (GUNZ_BUILD_CLIENT)
	# Vulkan/MoltenVK device layer lives in Gfx/. Prebuilt SPIR-V is embedded (Gfx/Shaders/*.inc).
	target_include_directories(RealSpace2 PUBLIC Gfx Gfx/Shaders ${BULLET_INCLUDE_DIRS})
	target_link_libraries(RealSpace2 PUBLIC gunz_platform gunz_client_base ${BULLET_LIBRARIES})
endif()
