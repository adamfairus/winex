cmake_minimum_required(VERSION 3.22)
project(winex VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

if(WINEX_SANITIZE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=address,undefined)
endif()

option(BUILD_TESTING "Build unit tests" ON)
option(WINEX_SANITIZE "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

find_package(Qt6 6.5 REQUIRED COMPONENTS
    Core
    Gui
    Qml
    Quick
    QuickControls2
    Sql
    Concurrent
)

qt_standard_project_setup(REQUIRES 6.5)
if(COMMAND qt_policy)
    qt_policy(SET QTP0001 NEW)
    qt_policy(SET QTP0004 NEW)
endif()

add_library(winex_core STATIC
    src/core/NaturalSort.h
    src/core/NaturalSort.cpp
    src/core/FileEntry.h
    src/core/SettingsStore.h
    src/core/SettingsStore.cpp
    src/core/UndoStack.h
    src/core/UndoStack.cpp
    src/fs/TrashManager.h
    src/fs/TrashManager.cpp
    src/fs/DriveMonitor.h
    src/fs/DriveMonitor.cpp
    src/fs/AsyncDirLoader.h
    src/fs/AsyncDirLoader.cpp
    src/fs/ArchiveManager.h
    src/fs/ArchiveManager.cpp
    src/fs/FileOperations.h
    src/fs/FileOperations.cpp
    src/fs/SearchEngine.h
    src/fs/SearchEngine.cpp
    src/media/ThumbnailProvider.h
    src/media/ThumbnailProvider.cpp
    src/media/MetadataLoader.h
    src/media/MetadataLoader.cpp
    src/models/FileListModel.h
    src/models/FileListModel.cpp
    src/models/TabManager.h
    src/models/TabManager.cpp
    src/platform/PlatformBridge.h
    src/platform/PlatformBridgeInternal.h
    src/platform/PlatformBridge.cpp
    src/platform/PlatformBridgeDetails.cpp
    src/platform/PlatformBridgeApps.cpp
)

target_include_directories(winex_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(winex_core PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Sql
    Qt6::Concurrent
)

qt_add_executable(winex
    src/main.cpp
)

target_link_libraries(winex PRIVATE winex_core)
target_compile_definitions(winex PRIVATE WINEX_VERSION="${PROJECT_VERSION}")

set(WINEX_QML_FILES
    src/qml/Main.qml
    src/qml/fluent/Theme.qml
    src/qml/fluent/FluentIcons.qml
    src/qml/fluent/FluentButton.qml
    src/qml/fluent/FluentMenu.qml
    src/qml/fluent/FluentMenuItem.qml
    src/qml/fluent/FluentTextField.qml
    src/qml/fluent/FluentScrollBar.qml
    src/qml/fluent/FileIcon.qml
    src/qml/chrome/TabBar.qml
    src/qml/chrome/NavigationBar.qml
    src/qml/chrome/CommandBar.qml
    src/qml/chrome/NavigationPane.qml
    src/qml/chrome/DetailsPane.qml
    src/qml/chrome/StatusBar.qml
    src/qml/views/ThisPcView.qml
    src/qml/views/HomeView.qml
    src/qml/views/DetailsView.qml
    src/qml/views/IconGridView.qml
    src/qml/dialogs/TransferProgressDialog.qml
    src/qml/dialogs/ConflictDialog.qml
    src/qml/dialogs/PropertiesDialog.qml
    src/qml/dialogs/ConfirmDeleteDialog.qml
    src/qml/dialogs/ContextMenuOverlay.qml
    src/qml/dialogs/CustomizeFolderDialog.qml
    src/qml/dialogs/ChooseDetailsDialog.qml
    src/qml/dialogs/OpenWithDialog.qml
    src/qml/dialogs/ExtractDialog.qml
    src/qml/dialogs/QuickLookDialog.qml
)

foreach(qml_file IN LISTS WINEX_QML_FILES)
    get_filename_component(qml_basename "${qml_file}" NAME)
    if("${qml_basename}" STREQUAL "TabBar.qml")
        set(qml_basename "ExplorerTabBar.qml")
    endif()
    set_source_files_properties("${qml_file}" PROPERTIES QT_RESOURCE_ALIAS "${qml_basename}")
endforeach()
set_source_files_properties(src/qml/fluent/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(winex
    URI WinEx
    VERSION 1.0
    QML_FILES ${WINEX_QML_FILES}
)

set_target_properties(winex PROPERTIES
    OUTPUT_NAME "winex"
)

install(TARGETS winex RUNTIME DESTINATION bin)

if(BUILD_TESTING)
    enable_testing()
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test)

    add_executable(test_natural_sort tests/test_natural_sort.cpp)
    target_link_libraries(test_natural_sort PRIVATE winex_core Qt6::Test)
    add_test(NAME NaturalSortTest COMMAND test_natural_sort)

    add_executable(test_file_ops tests/test_file_ops.cpp)
    target_link_libraries(test_file_ops PRIVATE winex_core Qt6::Test)
    add_test(NAME FileOpsTest COMMAND test_file_ops)

    add_executable(test_settings_search tests/test_settings_search.cpp)
    target_link_libraries(test_settings_search PRIVATE winex_core Qt6::Test)
    add_test(NAME SettingsSearchTest COMMAND test_settings_search)

    add_executable(test_drive_monitor tests/test_drive_monitor.cpp)
    target_link_libraries(test_drive_monitor PRIVATE winex_core Qt6::Test)
    add_test(NAME DriveMonitorTest COMMAND test_drive_monitor)

    add_executable(test_smoke tests/test_smoke.cpp)
    target_link_libraries(test_smoke PRIVATE Qt6::Gui Qt6::Test)
    add_dependencies(test_smoke winex)
    add_test(NAME SmokeTest COMMAND test_smoke)

    # Tests must run headless (CI containers have no display server).
    set_tests_properties(NaturalSortTest FileOpsTest SettingsSearchTest DriveMonitorTest PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    set_tests_properties(SmokeTest PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;WINEX_BIN=$<TARGET_FILE:winex>")
endif()
