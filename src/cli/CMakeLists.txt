add_library(qmmana_cli_commands STATIC
    command_line.cpp
    command_line.h
)
add_library(qmmana::cli_commands ALIAS qmmana_cli_commands)

target_include_directories(qmmana_cli_commands PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
)
target_link_libraries(qmmana_cli_commands PUBLIC qmmana::io)
qmmana_enable_warnings(qmmana_cli_commands)

if(QMMANA_BUILD_CLI)
    add_executable(qmmana_cli main.cpp)
    if(WIN32)
        target_sources(qmmana_cli PRIVATE "${qmmana_version_resource}")
    endif()
    target_link_libraries(qmmana_cli PRIVATE qmmana::cli_commands)
    qmmana_enable_warnings(qmmana_cli)
endif()
