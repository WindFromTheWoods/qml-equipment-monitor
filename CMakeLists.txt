cmake_minimum_required(VERSION 3.21)

project(EquipmentMonitor
    VERSION 1.4.0
    DESCRIPTION "Desktop equipment telemetry monitor"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.8 REQUIRED COMPONENTS
    Core
    Gui
    Quick
    QuickControls2
    Sql
    Test
)
option(EQUIPMENT_WITH_MQTT "Enable MQTT device sessions with Eclipse Paho C" OFF)
if(EQUIPMENT_WITH_MQTT)
    find_package(eclipse-paho-mqtt-c 1.3 CONFIG REQUIRED)
endif()
message(STATUS "MQTT device sessions: ${EQUIPMENT_WITH_MQTT}")
find_package(Doxygen QUIET)

qt_standard_project_setup(REQUIRES 6.8)
enable_testing()

add_library(equipment_domain INTERFACE)
target_include_directories(equipment_domain INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(equipment_domain INTERFACE Qt6::Core)

qt_add_library(equipment_application STATIC
    src/application/HistoryService.cpp
    src/application/HistoryService.h
    src/application/AlarmEngine.cpp
    src/application/AlarmEngine.h
    src/application/AlarmWrite.cpp
    src/application/AlarmWrite.h
    src/application/IAlarmRepository.h
    src/application/IAlarmRuleRepository.h
    src/application/IDeviceRepository.h
    src/application/IDeviceTransport.h
    src/application/ITelemetryRepository.h
    src/application/ITelemetryWriter.h
    src/application/MonitoringService.cpp
    src/application/MonitoringService.h
)
target_include_directories(equipment_application PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(equipment_application PUBLIC
    equipment_domain
    Qt6::Core
)

qt_add_library(equipment_infrastructure STATIC
    src/infrastructure/CsvExporter.cpp src/infrastructure/CsvExporter.h
    src/infrastructure/AsyncTelemetryWriter.cpp
    src/infrastructure/AsyncTelemetryWriter.h
    src/infrastructure/SimulatedTransport.cpp
    src/infrastructure/SimulatedTransport.h
    src/infrastructure/TransportFactory.cpp
    src/infrastructure/TransportFactory.h
    src/infrastructure/MqttMessages.h
    src/infrastructure/MqttMessages.cpp
    src/infrastructure/SqliteAlarmRepository.cpp
    src/infrastructure/SqliteAlarmRepository.h
    src/infrastructure/SqliteAlarmRuleRepository.cpp
    src/infrastructure/SqliteAlarmRuleRepository.h
    src/infrastructure/SqliteDeviceRepository.cpp
    src/infrastructure/SqliteDeviceRepository.h
    src/infrastructure/SqliteDatabase.cpp
    src/infrastructure/SqliteDatabase.h
    src/infrastructure/SqliteTelemetryRepository.cpp
    src/infrastructure/SqliteTelemetryRepository.h
)
target_include_directories(equipment_infrastructure PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(equipment_infrastructure PUBLIC
    equipment_application
    Qt6::Core
    Qt6::Sql
)

if(EQUIPMENT_WITH_MQTT)
    target_sources(equipment_infrastructure PRIVATE
        src/infrastructure/MqttTransport.cpp
        src/infrastructure/MqttTransport.h
    )
    if(TARGET eclipse-paho-mqtt-c::paho-mqtt3a-static)
        target_link_libraries(equipment_infrastructure PRIVATE eclipse-paho-mqtt-c::paho-mqtt3a-static)
        target_compile_definitions(equipment_infrastructure PRIVATE PAHO_MQTT_STATIC)
    else()
        target_link_libraries(equipment_infrastructure PRIVATE eclipse-paho-mqtt-c::paho-mqtt3a)
    endif()
    configure_file(THIRD_PARTY_NOTICES.txt THIRD_PARTY_NOTICES.txt COPYONLY)
    target_compile_definitions(equipment_infrastructure PRIVATE EQUIPMENT_WITH_MQTT)
endif()

qt_add_library(equipment_presentation STATIC
    src/presentation/AlarmHistoryViewModel.cpp
    src/presentation/AlarmHistoryViewModel.h
    src/presentation/HistoryViewModel.cpp
    src/presentation/HistoryViewModel.h
    src/presentation/DeviceListModel.cpp
    src/presentation/DeviceListModel.h
    src/presentation/TelemetryViewModel.cpp
    src/presentation/TelemetryViewModel.h
)
target_include_directories(equipment_presentation PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(equipment_presentation PUBLIC
    equipment_application
    Qt6::Core
)

add_library(equipment_fleet STATIC
    src/app/ExportController.cpp src/app/ExportController.h
    src/app/DeviceFleet.cpp src/app/DeviceFleet.h
    src/app/DeviceManager.cpp src/app/DeviceManager.h
)
target_link_libraries(equipment_fleet PUBLIC equipment_infrastructure equipment_presentation)

qt_add_executable(equipment-monitor
    src/app/main.cpp
    src/presentation/platform/WindowStyle.cpp
    src/presentation/platform/WindowStyle.h
)

if(WIN32)
    target_sources(equipment-monitor PRIVATE resources/application.rc)
    target_include_directories(equipment-monitor PRIVATE resources)
    target_link_libraries(equipment-monitor PRIVATE dwmapi)
endif()

set(dashboard_icons
    resources/icons/application.svg
    resources/icons/application.png
    resources/icons/check.svg
    resources/icons/close.svg
    resources/icons/minus.svg
    resources/icons/play.svg
    resources/icons/plus.svg
    resources/icons/stop.svg
)
foreach(icon_file IN LISTS dashboard_icons)
    get_filename_component(icon_name "${icon_file}" NAME)
    set_source_files_properties("${icon_file}" PROPERTIES QT_RESOURCE_ALIAS "icons/${icon_name}")
endforeach()

set(dashboard_qml_files
    src/presentation/qml/Main.qml
    src/presentation/qml/components/DeviceSidebar.qml
    src/presentation/qml/components/HistoryDashboard.qml
    src/presentation/qml/components/HistoryChart.qml
    src/presentation/qml/components/DeviceManagement.qml
    src/presentation/qml/components/StatusCard.qml
    src/presentation/qml/components/TemperatureChart.qml
    src/presentation/qml/components/AlarmHistory.qml
    src/presentation/qml/components/CsvExportButton.qml
    src/presentation/qml/components/AlarmSettings.qml
    src/presentation/qml/components/AlarmPanel.qml
    src/presentation/qml/components/MonitoringControls.qml
    src/presentation/qml/controls/AppButton.qml
    src/presentation/qml/controls/AppSpinBox.qml
    src/presentation/qml/theme/Theme.qml
)
foreach(qml_file IN LISTS dashboard_qml_files)
    get_filename_component(qml_name "${qml_file}" NAME)
    set_source_files_properties("${qml_file}" PROPERTIES QT_RESOURCE_ALIAS "${qml_name}")
endforeach()
set_source_files_properties(src/presentation/qml/theme/Theme.qml
    PROPERTIES QT_QML_SINGLETON_TYPE TRUE
)

qt_add_qml_module(equipment-monitor
    URI EquipmentMonitor
    VERSION 1.0
    QML_FILES ${dashboard_qml_files}
    RESOURCES ${dashboard_icons}
)

target_link_libraries(equipment-monitor PRIVATE
    equipment_fleet
    Qt6::Gui
    Qt6::Quick
    Qt6::QuickControls2
)

set_target_properties(equipment-monitor PROPERTIES
    WIN32_EXECUTABLE TRUE
)

qt_add_executable(test_csv_export tests/test_csv_export.cpp)
target_link_libraries(test_csv_export PRIVATE equipment_fleet Qt6::Test)
add_test(NAME CsvExport COMMAND test_csv_export)

qt_add_executable(test_history tests/test_history.cpp)
target_link_libraries(test_history PRIVATE equipment_presentation equipment_infrastructure Qt6::Test)
add_test(NAME History COMMAND test_history)

qt_add_executable(test_device_fleet tests/test_device_fleet.cpp)
target_link_libraries(test_device_fleet PRIVATE equipment_fleet Qt6::Test)
add_test(NAME DeviceFleet COMMAND test_device_fleet)

qt_add_executable(test_transport_factory tests/test_transport_factory.cpp)
target_link_libraries(test_transport_factory PRIVATE equipment_infrastructure Qt6::Test)
add_test(NAME TransportFactory COMMAND test_transport_factory)

qt_add_executable(test_mqtt_parser tests/test_mqtt_parser.cpp)
target_link_libraries(test_mqtt_parser PRIVATE equipment_infrastructure Qt6::Test)
add_test(NAME MqttParser COMMAND test_mqtt_parser)

qt_add_executable(test_device_management tests/test_device_management.cpp)
target_link_libraries(test_device_management PRIVATE equipment_fleet Qt6::Test)
add_test(NAME DeviceManagement COMMAND test_device_management)

if(EQUIPMENT_WITH_MQTT)
    target_compile_definitions(test_transport_factory PRIVATE EQUIPMENT_WITH_MQTT)
    qt_add_executable(test_mqtt_transport tests/test_mqtt_transport.cpp)
    target_link_libraries(test_mqtt_transport PRIVATE equipment_infrastructure Qt6::Test Qt6::Network)
    add_test(NAME MqttTransport COMMAND test_mqtt_transport)
endif()

# Exercise the same dashboard sources and generated module descriptor as the app.
qt_add_executable(test_dashboard tests/test_dashboard.cpp)
qt_query_qml_module(equipment-monitor QMLDIR dashboard_qmldir)
set_source_files_properties("${dashboard_qmldir}" PROPERTIES QT_RESOURCE_ALIAS qmldir)
qt_add_resources(test_dashboard dashboard
    PREFIX "/qt/qml/EquipmentMonitor"
    FILES "${dashboard_qmldir}" ${dashboard_qml_files} ${dashboard_icons}
)
target_link_libraries(test_dashboard PRIVATE
    equipment_fleet Qt6::Quick Qt6::QuickControls2 Qt6::Test
)
add_test(NAME Dashboard COMMAND test_dashboard)
set_tests_properties(Dashboard PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic"
)

qt_add_executable(test_alarm_engine
    tests/test_alarm_engine.cpp
)
target_link_libraries(test_alarm_engine PRIVATE
    equipment_application
    Qt6::Test
)
add_test(NAME AlarmEngine COMMAND test_alarm_engine)

qt_add_executable(test_sqlite_persistence
    tests/test_sqlite_persistence.cpp
)
target_link_libraries(test_sqlite_persistence PRIVATE
    equipment_infrastructure
    equipment_presentation
    Qt6::Test
)
add_test(NAME SqlitePersistence COMMAND test_sqlite_persistence)

qt_add_executable(test_async_telemetry_writer
    tests/test_async_telemetry_writer.cpp
)
target_link_libraries(test_async_telemetry_writer PRIVATE
    equipment_infrastructure
    Qt6::Test
)
add_test(NAME AsyncTelemetryWriter COMMAND test_async_telemetry_writer)

if(Doxygen_FOUND)
    set(DOXYGEN_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/docs)
    set(DOXYGEN_EXTRACT_PRIVATE YES)
    set(DOXYGEN_GENERATE_TREEVIEW YES)
    set(DOXYGEN_USE_MDFILE_AS_MAINPAGE ${CMAKE_CURRENT_SOURCE_DIR}/README.md)
    set(DOXYGEN_WARN_AS_ERROR YES)

    doxygen_add_docs(docs
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
        ${CMAKE_CURRENT_SOURCE_DIR}/README.md
        COMMENT "Generate Equipment Monitor API documentation"
    )
endif()

if(MSVC)
    target_compile_options(equipment_application PRIVATE /W4 /permissive-)
    target_compile_options(equipment_infrastructure PRIVATE /W4 /permissive-)
    target_compile_options(equipment_presentation PRIVATE /W4 /permissive-)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(equipment_application PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(equipment_infrastructure PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(equipment_presentation PRIVATE -Wall -Wextra -Wpedantic)
endif()
