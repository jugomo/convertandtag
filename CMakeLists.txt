cmake_minimum_required(VERSION 3.21)

project(ConvertAndTag
    VERSION 1.0.0
    DESCRIPTION "Conversión por lotes de MP3 conservando etiquetas y portada"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

include(GNUInstallDirs)

option(CAT_BUILD_CLI "Compilar también la herramienta de línea de comandos" ON)
option(CAT_DEMO "Modo demo (--screenshot) para generar la captura del README" OFF)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Widgets)
find_package(PkgConfig QUIET)

# --- TagLib (config de CMake si existe; si no, pkg-config) -----------------
find_package(TagLib 1.12 CONFIG QUIET)
if(TARGET TagLib::tag)
    set(CAT_TAGLIB TagLib::tag)
else()
    pkg_check_modules(TAGLIB REQUIRED IMPORTED_TARGET taglib>=1.12)
    set(CAT_TAGLIB PkgConfig::TAGLIB)
endif()

# --- Librerías C: mpg123, soxr, lame --------------------------------------
function(cat_find_c_lib name header)
    set(names ${ARGN})
    find_path(${name}_INCLUDE_DIR ${header} REQUIRED)
    find_library(${name}_LIBRARY NAMES ${names} REQUIRED)
    add_library(cat::${name} UNKNOWN IMPORTED)
    set_target_properties(cat::${name} PROPERTIES
        IMPORTED_LOCATION "${${name}_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${${name}_INCLUDE_DIR}")
    message(STATUS "${name}: ${${name}_LIBRARY}")
endfunction()

cat_find_c_lib(mpg123 mpg123.h   mpg123 libmpg123 libmpg123-0)
cat_find_c_lib(soxr   soxr.h     soxr libsoxr)
cat_find_c_lib(lame   lame/lame.h mp3lame libmp3lame libmp3lame-static)

# --- Núcleo ----------------------------------------------------------------
add_library(cat_core STATIC
    src/core/Mp3Converter.cpp
    src/core/Mp3Converter.h
    src/core/OutputPlanner.cpp
    src/core/OutputPlanner.h
    src/core/TagCopier.cpp
    src/core/TagCopier.h
    src/core/TagLibCompat.h)
target_include_directories(cat_core PUBLIC src/core)
target_compile_definitions(cat_core PUBLIC CAT_VERSION="${PROJECT_VERSION}")
target_link_libraries(cat_core PUBLIC Qt6::Core PRIVATE ${CAT_TAGLIB} cat::mpg123 cat::soxr cat::lame)
if(MSVC)
    target_compile_options(cat_core PRIVATE /utf-8)
endif()

# --- Aplicación con interfaz ----------------------------------------------
set(CAT_PLATFORM_SOURCES)
if(APPLE)
    set(CAT_PLATFORM_SOURCES resources/icon.icns)
    set_source_files_properties(resources/icon.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
elseif(WIN32)
    set(CAT_PLATFORM_SOURCES resources/app.rc)
endif()

qt_add_executable(ConvertAndTag WIN32 MACOSX_BUNDLE
    src/gui/main.cpp
    src/gui/MainWindow.cpp
    src/gui/MainWindow.h
    src/gui/ProgressDelegate.cpp
    src/gui/ProgressDelegate.h
    ${CAT_PLATFORM_SOURCES})
target_link_libraries(ConvertAndTag PRIVATE cat_core Qt6::Widgets)
if(CAT_DEMO)
    target_compile_definitions(ConvertAndTag PRIVATE CAT_DEMO)
endif()
qt_add_resources(ConvertAndTag "icons" PREFIX "/" BASE resources FILES resources/icon-256.png)

if(MSVC)
    target_compile_options(ConvertAndTag PRIVATE /utf-8)
endif()

set_target_properties(ConvertAndTag PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "ConvertAndTag"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.jugomo.convertandtag"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_ICON_FILE icon.icns
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/resources/Info.plist.in)

# --- CLI -------------------------------------------------------------------
if(CAT_BUILD_CLI)
    qt_add_executable(convertandtag-cli src/cli/main.cpp)
    target_link_libraries(convertandtag-cli PRIVATE cat_core)
    if(MSVC)
        target_compile_options(convertandtag-cli PRIVATE /utf-8)
    endif()
endif()

# --- Instalación / empaquetado ---------------------------------------------
install(TARGETS ConvertAndTag
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(CAT_BUILD_CLI)
    install(TARGETS convertandtag-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
if(UNIX AND NOT APPLE)
    install(FILES resources/convertandtag.desktop
            DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES resources/icon-256.png
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps
            RENAME convertandtag.png)
endif()
