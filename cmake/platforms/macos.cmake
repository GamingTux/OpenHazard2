# macOS specific settings (Vulkan / MoltenVK, no OpenGL dependency)

if(NOT APPLE)
    return()
endif()

set(CMAKE_INSTALL_RPATH "@executable_path")
set(CMAKE_BUILD_WITH_INSTALL_RPATH ON)

list(APPEND CLIENT_DEFINITIONS USE_ICON)
list(APPEND RENDERER_DEFINITIONS USE_ICON)

list(APPEND COMMON_LIBRARIES "-framework CoreFoundation")
list(APPEND CLIENT_LIBRARIES "-framework IOKit")

# Portable flat-directory layout (openhazard2 + renderer_vulkan.dylib + game.dylib + cgame.dylib)
set(CMAKE_DEFAULT_INSTALL_RUNTIME_DIR bin)
set(BIN_INSTALL_SUBDIR ".")
set(LIB_INSTALL_SUBDIR ".")
