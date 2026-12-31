cmake_minimum_required(VERSION 3.21)

project(catholic-formation
    VERSION 2.0.0
    DESCRIPTION "Catholic Formation (Qt 6 + QML)"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(GNUInstallDirs)

find_package(Qt6 6.5 REQUIRED COMPONENTS
    Core
    Gui
    Widgets
    Qml
    Quick
    QuickControls2
    QuickDialogs2
    Sql
    PrintSupport
)

find_package(ZLIB REQUIRED)

qt_standard_project_setup()

# Contenido importado de Figma (opcional).
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/importedcontent/CMakeLists.txt")
    add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/importedcontent)
endif()

# ---------------------------------------------------------------------------
# Núcleo de la aplicación: configuración, idiomas, acceso a datos y modelos
# ---------------------------------------------------------------------------

add_library(catholic-formation-core STATIC
    src/core/config.h
    src/core/config.cpp
    src/core/tablesconfig.h
    src/core/tablesconfig.cpp
    src/core/i18n.h
    src/core/i18n.cpp
    src/core/importmapper.h
    src/core/importmapper.cpp
    src/core/optionsstore.h
    src/core/optionsstore.cpp
    src/core/xlsx.h
    src/core/xlsx.cpp
    src/core/database.h
    src/core/database.cpp
    src/core/peopletablemodel.h
    src/core/peopletablemodel.cpp
)

target_link_libraries(catholic-formation-core PUBLIC
    Qt6::Core
    Qt6::Sql
    ZLIB::ZLIB
)
target_include_directories(catholic-formation-core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core
)
target_compile_definitions(catholic-formation-core PUBLIC
    CATHOLIC_FORMATION_VERSION="${PROJECT_VERSION}"
)

if(MSVC)
    target_compile_options(catholic-formation-core PRIVATE /W4)
else()
    target_compile_options(catholic-formation-core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ---------------------------------------------------------------------------
# Interfaz C++: fachada para QML y generación del formulario (PDF / impresión)
# ---------------------------------------------------------------------------

add_library(catholic-formation-ui STATIC
    src/ui/appbackend.h
    src/ui/appbackend.cpp
    src/ui/formdocument.h
    src/ui/formdocument.cpp
)

target_link_libraries(catholic-formation-ui PUBLIC
    catholic-formation-core
    Qt6::Gui
    Qt6::Widgets
    Qt6::PrintSupport
)
target_include_directories(catholic-formation-ui PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui
)

if(MSVC)
    target_compile_options(catholic-formation-ui PRIVATE /W4)
else()
    target_compile_options(catholic-formation-ui PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ---------------------------------------------------------------------------
# Ejecutable y recursos QML incrustados
# ---------------------------------------------------------------------------

set(APP_QML_FILES
    src/qml/Main.qml
    src/qml/HomePage.qml
    src/qml/SettingsDialog.qml
    src/qml/SelectOptionsDialog.qml
    src/qml/AboutDialog.qml
    src/qml/NewRecordPage.qml
    src/qml/DataTablePage.qml
    src/qml/EditRecordPage.qml
    src/qml/RecordForm.qml
    src/qml/FormField.qml
    src/qml/AppButton.qml
    src/qml/AppTextField.qml
    src/qml/AppComboBox.qml
    src/qml/StatusMessage.qml
    src/qml/Theme.js
)

set(APP_ASSETS
    assets/espiritu_santo.png
    assets/cabeza_jesus.png
    assets/programa_icon.jpeg
)

qt_add_executable(catholic-formation
    src/main.cpp
)

# Icono y versión del ejecutable en Windows (recursos .rc embebidos).
if(WIN32)
    configure_file(
        packaging/version.rc.in
        "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
        @ONLY
    )
    set_source_files_properties(assets/app_icon.rc PROPERTIES
        OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/programa_icon.ico")
    target_sources(catholic-formation PRIVATE
        assets/app_icon.rc
        "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
    )
    set_target_properties(catholic-formation PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

target_link_libraries(catholic-formation PRIVATE
    catholic-formation-ui
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
)

if(MSVC)
    target_compile_options(catholic-formation PRIVATE /W4)
else()
    target_compile_options(catholic-formation PRIVATE -Wall -Wextra -Wpedantic)
endif()

qt_add_resources(catholic-formation "app_qml"
    PREFIX "/"
    FILES ${APP_QML_FILES}
)

qt_add_resources(catholic-formation "app_assets"
    PREFIX "/"
    FILES ${APP_ASSETS}
)

set_target_properties(catholic-formation PROPERTIES
    OUTPUT_NAME "catholic-formation"
)
if(APPLE)
    set_target_properties(catholic-formation PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_GUI_IDENTIFIER "catholic-formation"
        MACOSX_BUNDLE_BUNDLE_NAME "Catholic Formation"
        MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
        MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
    )
endif()

install(TARGETS catholic-formation
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

if(UNIX AND NOT APPLE)
    install(FILES packaging/catholic-formation.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES packaging/catholic-formation.metainfo.xml
        DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
    install(FILES packaging/catholic-formation.png
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps)
endif()

# ---------------------------------------------------------------------------
# Despliegue de dependencias Qt en install() (MSVC/macOS nativo)
#
# En cross-compilación MinGW desde Linux (sin windeployqt ejecutable) se usa
# packaging/deploy-windows.py + packaging/build-windows-installer.sh, que
# generan la misma distribución en bin/ (exe, DLLs, plugins y qml/).
# ---------------------------------------------------------------------------
option(CATHOLIC_FORMATION_QT_DEPLOY
    "Deploy Qt runtime (windeployqt/macdeployqt) during cmake --install" ON)
if(CATHOLIC_FORMATION_QT_DEPLOY AND COMMAND qt_generate_deploy_qml_app_script)
    set(_cf_can_deploy FALSE)
    if(WIN32)
        find_program(WINDEPLOYQT_EXECUTABLE windeployqt
            HINTS "${Qt6Core_DIR}/../../../bin" "${Qt6_DIR}/../../../bin")
        if(WINDEPLOYQT_EXECUTABLE OR TARGET Qt6::windeployqt)
            set(_cf_can_deploy TRUE)
        endif()
    elseif(APPLE)
        find_program(MACDEPLOYQT_EXECUTABLE macdeployqt
            HINTS "${Qt6Core_DIR}/../../../bin" "${Qt6_DIR}/../../../bin")
        if(MACDEPLOYQT_EXECUTABLE OR TARGET Qt6::macdeployqt)
            set(_cf_can_deploy TRUE)
        endif()
    endif()

    if(_cf_can_deploy)
        qt_generate_deploy_qml_app_script(
            TARGET catholic-formation
            OUTPUT_SCRIPT deploy_script
            NO_UNSUPPORTED_PLATFORM_ERROR
        )
        install(SCRIPT ${deploy_script})
    endif()
endif()

# ---------------------------------------------------------------------------
# CPack (multiplataforma)
#
# release.yml genera los paquetes oficiales de Windows (NSIS propio + ZIP) y Linux
# (AppImage) con los scripts de packaging/. CPack queda para builds locales.
# El instalador NSIS de marca «Catholic Formation» con menú Inicio -> Utilidades
# se genera con build-windows-installer.sh / .ps1 (packaging/catholic-formation.nsi).
# ---------------------------------------------------------------------------
set(CPACK_PACKAGE_NAME "catholic-formation")
set(CPACK_PACKAGE_VENDOR "Juan Miguel Martin")
set(CPACK_PACKAGE_CONTACT "diocesis.hispaniarum7@gmail.com")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Catholic Formation - Parish catechesis management")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/diocesishispaniarum7/catholic-formation")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "CatholicFormation")
set(CPACK_PACKAGE_EXECUTABLES "catholic-formation;Catholic Formation")
set(CPACK_CREATE_DESKTOP_LINKS "catholic-formation")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY OFF)
set(CPACK_VERBATIM_VARIABLES ON)
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")

if(WIN32)
    set(CPACK_GENERATOR "NSIS;ZIP")
    set(CPACK_PACKAGE_FILE_NAME "catholic-formation-${PROJECT_VERSION}-win64")
    set(CPACK_NSIS_DISPLAY_NAME "Catholic Formation")
    set(CPACK_NSIS_PACKAGE_NAME "Catholic Formation")
    set(CPACK_NSIS_INSTALL_ROOT "$PROGRAMFILES64")
    set(CPACK_NSIS_MUI_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/programa_icon.ico")
    set(CPACK_NSIS_MUI_UNIICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/programa_icon.ico")
    set(CPACK_NSIS_MODIFY_PATH OFF)
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
elseif(APPLE)
    set(CPACK_GENERATOR "DragNDrop")
    set(CPACK_PACKAGE_FILE_NAME "catholic-formation-${PROJECT_VERSION}-macos")
elseif(UNIX)
    set(CPACK_GENERATOR "TGZ")
    set(CPACK_PACKAGE_FILE_NAME
        "catholic-formation-${PROJECT_VERSION}-linux-${CMAKE_SYSTEM_PROCESSOR}")
endif()

include(CPack)

# ---------------------------------------------------------------------------
# Pruebas de integración (backend + arranque de la interfaz QML)
# ---------------------------------------------------------------------------

include(CTest)

if(BUILD_TESTING)
    add_executable(catholic-formation-smoke-test tests/smoke_test.cpp)
    target_link_libraries(catholic-formation-smoke-test PRIVATE
        catholic-formation-ui
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickControls2
    )
    target_compile_definitions(catholic-formation-smoke-test PRIVATE
        FORMACION_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/src/qml"
    )

    if(MSVC)
        target_compile_options(catholic-formation-smoke-test PRIVATE /W4)
    else()
        target_compile_options(catholic-formation-smoke-test PRIVATE -Wall -Wextra -Wpedantic)
    endif()

    qt_add_resources(catholic-formation-smoke-test "test_assets"
        PREFIX "/"
        FILES ${APP_ASSETS}
    )

    add_test(NAME smoke_test COMMAND catholic-formation-smoke-test)
    set_tests_properties(smoke_test PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software"
    )

    add_executable(catholic-formation-core-test tests/core_test.cpp)
    target_link_libraries(catholic-formation-core-test PRIVATE
        catholic-formation-ui
        Qt6::Gui
        Qt6::Widgets
        Qt6::Sql
    )

    if(MSVC)
        target_compile_options(catholic-formation-core-test PRIVATE /W4)
    else()
        target_compile_options(catholic-formation-core-test PRIVATE -Wall -Wextra -Wpedantic)
    endif()

    add_test(NAME core_test COMMAND catholic-formation-core-test)
    set_tests_properties(core_test PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
endif()
