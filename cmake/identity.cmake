set(PROJECT_NAME openhazard2)

# THE PRODUCT VERSION, FROM THE TREE'S ONE SOURCE OF TRUTH.
#
# This was `set(PROJECT_VERSION "")` -- an EMPTY version -- and `project(${PROJECT_NAME}
# VERSION ${PROJECT_VERSION} ...)` at CMakeLists.txt:12 therefore expanded the VERSION
# keyword to nothing.  CMake warned about it ("VERSION keyword not followed by a value
# or was followed by a value that expanded to nothing"), and the damage was not only the
# warning: version.cmake passes PROJECT_VERSION_MAJOR/MINOR/PATCH into
# q_version.generated.h, and common.c:1940 prints PRODUCT_VERSION_FULL in the startup
# banner -- which is why the banner read "ProvenanceEF2  linux-arm64-debug ..." with a
# gap where the version belongs.
#
# VERSION at the repo root is the single source of truth for the engine version.
file(READ "${CMAKE_CURRENT_LIST_DIR}/../VERSION" PROJECT_VERSION)
string(STRIP "${PROJECT_VERSION}" PROJECT_VERSION)

# a VERSION bump must reconfigure: the cached configure otherwise keeps the old base version
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_LIST_DIR}/../VERSION")

if(NOT PROJECT_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
	message(FATAL_ERROR "VERSION must hold a MAJOR.MINOR.PATCH version, got '${PROJECT_VERSION}'")
endif()

set(SERVER_NAME openhazard2ded)
set(CLIENT_NAME openhazard2)

set(BASEGAME)

set(CGAME_MODULE cgame)
set(GAME_MODULE game)
set(UI_MODULE ui)

set(WINDOWS_ICON_PATH ${CMAKE_SOURCE_DIR}/misc/windows/openhazard2.ico)

set(MACOS_ICON_PATH ${CMAKE_SOURCE_DIR}/misc/macos/openhazard2.icns)
set(MACOS_BUNDLE_ID org.openhazard2.${CLIENT_NAME})

set(COPYRIGHT "Unofficial Star Trek: Elite Force II port. Based on ProvenanceEF2 / OpenMoHAA (© OpenMoHAA Team).")

set(CONTACT_EMAIL "")
set(PROTOCOL_HANDLER_SCHEME openhazard2)
