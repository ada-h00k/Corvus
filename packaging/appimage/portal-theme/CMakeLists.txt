cmake_minimum_required(VERSION 3.21)
project(CorvusXdgDesktopPortalTheme LANGUAGES CXX)

# Qt's private C++ headers and CMake targets are opt-in components. Request
# them explicitly; linking Core or Gui alone does not create *Private targets.
find_package(Qt6 6.12.0 EXACT REQUIRED COMPONENTS
    Core
    CorePrivate
    DBus
    Gui
    GuiPrivate
)

if(NOT DEFINED QTBASE_SOURCE_DIR OR NOT EXISTS "${QTBASE_SOURCE_DIR}/src/plugins/platformthemes/xdgdesktopportal/main.cpp")
    message(FATAL_ERROR "QTBASE_SOURCE_DIR must point to the matching QtBase source tree")
endif()

if(NOT DEFINED APPDIR)
    message(FATAL_ERROR "APPDIR must point to the AppDir being assembled")
endif()

set(PLUGIN_SOURCE_DIR "${QTBASE_SOURCE_DIR}/src/plugins/platformthemes/xdgdesktopportal")

add_library(qxdgdesktopportal MODULE
    "${PLUGIN_SOURCE_DIR}/main.cpp"
    "${PLUGIN_SOURCE_DIR}/qxdgdesktopportaltheme.cpp"
    "${PLUGIN_SOURCE_DIR}/qxdgdesktopportaltheme.h"
    "${PLUGIN_SOURCE_DIR}/qxdgdesktopportalfiledialog.cpp"
    "${PLUGIN_SOURCE_DIR}/qxdgdesktopportalfiledialog_p.h"
)

set_target_properties(qxdgdesktopportal PROPERTIES
    AUTOMOC ON
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    PREFIX "lib"
    LIBRARY_OUTPUT_DIRECTORY "${APPDIR}/usr/plugins/platformthemes"
)

target_link_libraries(qxdgdesktopportal PRIVATE
    Qt6::Core
    Qt6::CorePrivate
    Qt6::DBus
    Qt6::Gui
    Qt6::GuiPrivate
)
