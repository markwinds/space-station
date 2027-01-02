cmake_minimum_required(VERSION 3.20)
project(SpaceStation LANGUAGES CXX)

include(CTest)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Drogon CONFIG REQUIRED)
find_package(CURL CONFIG REQUIRED)
find_package(c-ares CONFIG REQUIRED)
find_package(libssh2 CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(qjs CONFIG REQUIRED)
find_package(unofficial-sqlite3 CONFIG REQUIRED)
find_package(Threads REQUIRED)
find_package(ZLIB REQUIRED)

set(SPACESTATION_FRONTEND_DIST_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../frontend/dist")
set(SPACESTATION_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${SPACESTATION_GENERATED_DIR}")

set(SPACESTATION_EMBED_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_assets.cmake")
set(SPACESTATION_EMBED_CPP "${SPACESTATION_GENERATED_DIR}/embedded_assets.cpp")
set(SPACESTATION_BUILD_INFO_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/cmake/generate_build_info.cmake")
set(SPACESTATION_BUILD_INFO_CPP "${SPACESTATION_GENERATED_DIR}/build_info.cpp")
file(GLOB_RECURSE SPACESTATION_FRONTEND_DIST_FILES
        CONFIGURE_DEPENDS
        LIST_DIRECTORIES false
        "${SPACESTATION_FRONTEND_DIST_DIR}/*")

add_custom_command(
        OUTPUT "${SPACESTATION_EMBED_CPP}"
        COMMAND "${CMAKE_COMMAND}"
        -DINPUT_DIR=${SPACESTATION_FRONTEND_DIST_DIR}
        -DOUTPUT_CPP=${SPACESTATION_EMBED_CPP}
        -P "${SPACESTATION_EMBED_SCRIPT}"
        DEPENDS
        "${SPACESTATION_EMBED_SCRIPT}"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_assets.mjs"
        ${SPACESTATION_FRONTEND_DIST_FILES}
        COMMENT "Embedding frontend assets"
        VERBATIM
)

add_custom_target(space-station-build-info
        COMMAND "${CMAKE_COMMAND}"
                "-DPROJECT_ROOT=${CMAKE_CURRENT_SOURCE_DIR}/.."
                "-DOUTPUT_CPP=${SPACESTATION_BUILD_INFO_CPP}"
                "-DTARGET_PLATFORM=${CMAKE_SYSTEM_NAME}"
                "-DTARGET_ARCH=${CMAKE_SYSTEM_PROCESSOR}"
                -P "${SPACESTATION_BUILD_INFO_SCRIPT}"
        BYPRODUCTS "${SPACESTATION_BUILD_INFO_CPP}"
        COMMENT "Generating build info"
        VERBATIM)
set_source_files_properties("${SPACESTATION_BUILD_INFO_CPP}" PROPERTIES GENERATED TRUE)

add_library(space-transfer-core STATIC
        src/transfer/transfer.cpp)

file(GLOB IRREMOTE_HOST_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/irremoteesp8266/src/*.cpp")
add_library(irremote-host STATIC ${IRREMOTE_HOST_SOURCES})
target_include_directories(irremote-host PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/third_party/irremoteesp8266/src")
target_compile_definitions(irremote-host PRIVATE UNIT_TEST _IR_LOCALE_=zh-CN)
set_source_files_properties(src/ir/ir_decoder.cpp PROPERTIES COMPILE_DEFINITIONS "UNIT_TEST;_IR_LOCALE_=zh-CN")
if(MSVC)
    target_compile_options(irremote-host PRIVATE /W0)
else()
    target_compile_options(irremote-host PRIVATE -w)
endif()

target_include_directories(space-transfer-core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(space-transfer-core
        PUBLIC
        nlohmann_json::nlohmann_json
        OpenSSL::Crypto
        OpenSSL::SSL
        Threads::Threads
        ZLIB::ZLIB)

add_executable(space-transfer-server src/transfer/server_main.cpp)
target_link_libraries(space-transfer-server PRIVATE space-transfer-core)

add_executable(space-transfer-client src/transfer/client_main.cpp)
target_link_libraries(space-transfer-client PRIVATE space-transfer-core)

add_executable(space-station
        src/main.cpp
        src/ai/ai_service.cpp
        src/authenticator/authenticator_service.cpp
        src/backup/backup_service.cpp
        src/cert/certificate_service.cpp
        src/clipboard/clipboard_service.cpp
        src/clipboard/clipboard_websocket.cpp
        src/config/config_store.cpp
        src/docs/docs_service.cpp
        src/files/file_manager_service.cpp
        src/http/http_server.cpp
        src/http/static_asset_utils.cpp
        src/ir/ir_decoder.cpp
        src/ir/ir_presets.cpp
        src/ir/ir_service.cpp
        src/ir/ir_websocket.cpp
        src/logging/logger.cpp
        src/netdebug/http_debug_service.cpp
        src/netdebug/net_debug_websocket.cpp
        src/network/network_scan_utils.cpp
        src/network/network_scan_websocket.cpp
        src/plugins/terminal_plugin_service.cpp
        src/serial/serial_baudrate_linux.cpp
        src/serial/serial_service.cpp
        src/serial/serial_websocket.cpp
        src/serial/browser_serial_share_service.cpp
        src/serial/browser_serial_share_websocket.cpp
        src/ssh/ssh_session.cpp
        src/ssh/network_utils.cpp
        src/ssh/sftp_service.cpp
        src/ssh/ssh_monitor_service.cpp
        src/ssh/ssh_websocket.cpp
        src/telnet/telnet_session.cpp
        src/telnet/telnet_websocket.cpp
        src/transfer/transfer_manager.cpp
        src/webhook/webhook_service.cpp
        src/webhook/webhook_websocket.cpp
        src/watchdog/watchdog_service.cpp
        src/watchdog/watchdog_websocket.cpp
        "${SPACESTATION_BUILD_INFO_CPP}"
        "${SPACESTATION_EMBED_CPP}")
add_dependencies(space-station space-station-build-info)

target_include_directories(space-station
        PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${SPACESTATION_GENERATED_DIR}")

target_link_libraries(space-station
        PRIVATE
        Drogon::Drogon
        CURL::libcurl
        c-ares::cares
        nlohmann_json::nlohmann_json
        unofficial::sqlite3::sqlite3
        OpenSSL::Crypto
        libssh2::libssh2
        qjs
        irremote-host
        space-transfer-core)

if(WIN32)
    target_link_libraries(space-station PRIVATE iphlpapi ws2_32)
endif()

function(strip_release_executable target)
    add_custom_command(
            TARGET "${target}"
            POST_BUILD
            COMMAND "${CMAKE_COMMAND}"
                    "-DBUILD_CONFIG=$<CONFIG>"
                    "-DSTRIP_TOOL=${CMAKE_STRIP}"
                    "-DTARGET_FILE=$<TARGET_FILE:${target}>"
                    "-DTARGET_NAME=${target}"
                    "-DTARGET_PLATFORM=${CMAKE_SYSTEM_NAME}"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/strip_release.cmake"
            COMMENT "Post-processing executable ${target}"
            VERBATIM)
endfunction()

strip_release_executable(space-station)
strip_release_executable(space-transfer-client)
strip_release_executable(space-transfer-server)

if (BUILD_TESTING)
    add_executable(config-store-vault-test
            tests/config_store_vault_test.cpp
            src/config/config_store.cpp)
    target_include_directories(config-store-vault-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(config-store-vault-test
            PRIVATE
            nlohmann_json::nlohmann_json
            unofficial::sqlite3::sqlite3
            OpenSSL::Crypto)
    add_test(NAME config-store-vault-test COMMAND config-store-vault-test)

    add_executable(ssh-network-utils-test
            tests/ssh_network_utils_test.cpp
            src/ssh/network_utils.cpp)
    target_include_directories(ssh-network-utils-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(ssh-network-utils-test PRIVATE c-ares::cares)
    add_test(NAME ssh-network-utils-test COMMAND ssh-network-utils-test)

    add_executable(authenticator-totp-test
            tests/authenticator_totp_test.cpp
            src/authenticator/authenticator_service.cpp
            src/config/config_store.cpp)
    target_include_directories(authenticator-totp-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(authenticator-totp-test
            PRIVATE
            nlohmann_json::nlohmann_json
            unofficial::sqlite3::sqlite3
            OpenSSL::Crypto)
    add_test(NAME authenticator-totp-test COMMAND authenticator-totp-test)

    add_executable(certificate-service-test
            tests/certificate_service_test.cpp
            src/cert/certificate_service.cpp)
    target_include_directories(certificate-service-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(certificate-service-test
            PRIVATE
            nlohmann_json::nlohmann_json
            OpenSSL::SSL
            OpenSSL::Crypto)
    if (WIN32)
        target_link_libraries(certificate-service-test PRIVATE ws2_32)
    endif ()
    add_test(NAME certificate-service-test COMMAND certificate-service-test)

    add_executable(terminal-plugin-test
            tests/terminal_plugin_test.cpp
            src/plugins/terminal_plugin_service.cpp
            src/logging/logger.cpp)
    target_include_directories(terminal-plugin-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(terminal-plugin-test
            PRIVATE
            CURL::libcurl
            nlohmann_json::nlohmann_json
            OpenSSL::Crypto
            qjs
            Threads::Threads)
    add_test(NAME terminal-plugin-test COMMAND terminal-plugin-test)

    add_executable(file-manager-service-test
            tests/file_manager_service_test.cpp
            src/files/file_manager_service.cpp)
    target_include_directories(file-manager-service-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(file-manager-service-test PRIVATE nlohmann_json::nlohmann_json)
    add_test(NAME file-manager-service-test COMMAND file-manager-service-test)

    add_executable(docs-service-test
            tests/docs_service_test.cpp
            src/docs/docs_service.cpp
            src/config/config_store.cpp)
    target_include_directories(docs-service-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(docs-service-test
            PRIVATE
            nlohmann_json::nlohmann_json
            unofficial::sqlite3::sqlite3
            OpenSSL::Crypto)
    add_test(NAME docs-service-test COMMAND docs-service-test)

    add_executable(ssh-monitor-service-test
            tests/ssh_monitor_service_test.cpp
            src/ssh/ssh_monitor_service.cpp
            src/logging/logger.cpp)
    target_include_directories(ssh-monitor-service-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(ssh-monitor-service-test
            PRIVATE
            nlohmann_json::nlohmann_json
            unofficial::sqlite3::sqlite3
            Threads::Threads)
    add_test(NAME ssh-monitor-service-test COMMAND ssh-monitor-service-test)

    add_executable(http-debug-service-test
            tests/http_debug_service_test.cpp
            src/netdebug/http_debug_service.cpp
            src/logging/logger.cpp)
    target_include_directories(http-debug-service-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(http-debug-service-test
            PRIVATE
            CURL::libcurl
            nlohmann_json::nlohmann_json
            unofficial::sqlite3::sqlite3
            OpenSSL::Crypto
            Threads::Threads)
    add_test(NAME http-debug-service-test COMMAND http-debug-service-test)

    add_executable(network-scan-utils-test
            tests/network_scan_utils_test.cpp
            src/network/network_scan_utils.cpp)
    target_include_directories(network-scan-utils-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    if (WIN32)
        target_link_libraries(network-scan-utils-test PRIVATE ws2_32)
    endif ()
    add_test(NAME network-scan-utils-test COMMAND network-scan-utils-test)

    add_executable(backup-service-test
            tests/backup_service_test.cpp
            src/backup/backup_service.cpp
            src/config/config_store.cpp
            src/netdebug/http_debug_service.cpp
            src/logging/logger.cpp)
    target_include_directories(backup-service-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(backup-service-test
            PRIVATE
            CURL::libcurl
            nlohmann_json::nlohmann_json
            unofficial::sqlite3::sqlite3
            OpenSSL::Crypto
            ZLIB::ZLIB
            Threads::Threads)
    add_test(NAME backup-service-test COMMAND backup-service-test)

    add_executable(clipboard-service-test
            tests/clipboard_service_test.cpp
            src/clipboard/clipboard_service.cpp)
    target_include_directories(clipboard-service-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(clipboard-service-test
            PRIVATE
            nlohmann_json::nlohmann_json
            unofficial::sqlite3::sqlite3
            OpenSSL::Crypto
            Threads::Threads)
    add_test(NAME clipboard-service-test COMMAND clipboard-service-test)

    add_executable(webhook-service-test
            tests/webhook_service_test.cpp
            src/webhook/webhook_service.cpp)
    target_include_directories(webhook-service-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(webhook-service-test
            PRIVATE
            nlohmann_json::nlohmann_json
            unofficial::sqlite3::sqlite3
            OpenSSL::Crypto
            Threads::Threads)
    add_test(NAME webhook-service-test COMMAND webhook-service-test)

    add_executable(watchdog-service-test
            tests/watchdog_service_test.cpp
            src/watchdog/watchdog_service.cpp)
    target_include_directories(watchdog-service-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(watchdog-service-test
            PRIVATE
            CURL::libcurl
            nlohmann_json::nlohmann_json
            unofficial::sqlite3::sqlite3
            OpenSSL::SSL
            OpenSSL::Crypto
            Threads::Threads)
    if (WIN32)
        target_link_libraries(watchdog-service-test PRIVATE ws2_32)
    endif ()
    add_test(NAME watchdog-service-test COMMAND watchdog-service-test)

    add_executable(static-asset-utils-test
            tests/static_asset_utils_test.cpp
            src/http/static_asset_utils.cpp)
    target_include_directories(static-asset-utils-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    add_test(NAME static-asset-utils-test COMMAND static-asset-utils-test)
endif ()

if (WIN32)
    target_compile_definitions(space-transfer-core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
    target_link_libraries(space-transfer-core PUBLIC ws2_32)
    target_compile_definitions(space-station PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif ()

if (MSVC)
    target_compile_options(space-transfer-core PRIVATE /EHsc)
    target_compile_options(space-transfer-server PRIVATE /EHsc)
    target_compile_options(space-transfer-client PRIVATE /EHsc)
    target_compile_options(space-station PRIVATE /EHsc)
endif ()
