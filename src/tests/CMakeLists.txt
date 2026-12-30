find_package(GTest CONFIG REQUIRED)
include(GoogleTest)

add_executable(qmmana_core_tests
    core/swr/swr_test.cpp
    core/antenna_model/antenna_model_test.cpp
    core/antenna_stack/antenna_stack_test.cpp
    core/expression/expression_test.cpp
    core/field_grid/field_grid_test.cpp
    core/frequency_sweep/frequency_sweep_test.cpp
    core/impedance_matching/impedance_matching_test.cpp
    core/mao_optimization/mao_optimization_variables_test.cpp
    core/optimization_search/optimization_search_test.cpp
    core/solver/solver_test.cpp
    core/calculation_runner/calculation_runner_test.cpp
    core/swr_bandwidth/swr_bandwidth_test.cpp
    core/wire_geometry/wire_geometry_test.cpp
)
target_link_libraries(qmmana_core_tests PRIVATE qmmana::core GTest::gtest_main)
target_include_directories(qmmana_core_tests PRIVATE "${PROJECT_SOURCE_DIR}/core")
qmmana_enable_warnings(qmmana_core_tests)
gtest_discover_tests(qmmana_core_tests
    DISCOVERY_MODE PRE_TEST
    DISCOVERY_TIMEOUT 10
    TEST_PREFIX "core."
    PROPERTIES TIMEOUT 10 LABELS "core"
)

add_executable(qmmana_io_tests
    io/field_csv/field_csv_test.cpp
    io/legacy_binary_codec/legacy_binary_codec_test.cpp
    io/maa_codec/maa_codec_test.cpp
    io/maa_composite_profiles/maa_composite_profiles_test.cpp
    io/maa_stack/maa_stack_test.cpp
    io/mao_optimization/mao_optimization_test.cpp
    io/solver_fixture/solver_fixture_test.cpp
)
target_link_libraries(qmmana_io_tests PRIVATE qmmana::io GTest::gtest_main)
target_compile_definitions(qmmana_io_tests PRIVATE
    "QMMANA_FIXTURE_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/fixtures\""
)
qmmana_enable_warnings(qmmana_io_tests)

gtest_discover_tests(qmmana_io_tests
    DISCOVERY_MODE PRE_TEST
    DISCOVERY_TIMEOUT 10
    TEST_PREFIX "io."
    PROPERTIES TIMEOUT 10 LABELS "io"
)

add_executable(qmmana_cli_tests cli/command_line/command_line_test.cpp)
target_compile_definitions(qmmana_cli_tests PRIVATE
    "QMMANA_FIXTURE_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/fixtures\""
)
target_link_libraries(qmmana_cli_tests PRIVATE
    qmmana::cli_commands GTest::gtest_main
)
qmmana_enable_warnings(qmmana_cli_tests)
gtest_discover_tests(qmmana_cli_tests
    DISCOVERY_MODE PRE_TEST
    DISCOVERY_TIMEOUT 10
    TEST_PREFIX "cli."
    PROPERTIES TIMEOUT 10 LABELS "cli"
)

find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)
set(qmmana_baseline_cli qmmana_cli)
if(NOT TARGET qmmana_cli)
    set(qmmana_baseline_cli qmmana_basic_catalog_cli)
    add_executable(qmmana_basic_catalog_cli ../cli/main.cpp)
    target_link_libraries(qmmana_basic_catalog_cli PRIVATE qmmana::cli_commands)
    qmmana_enable_warnings(qmmana_basic_catalog_cli)
endif()
add_dependencies(qmmana_cli_tests ${qmmana_baseline_cli})

add_test(
    NAME baseline.BasicCatalog
    COMMAND Python3::Interpreter -B "${CMAKE_CURRENT_SOURCE_DIR}/baseline/verify_basic_catalog.py"
        --cli "$<TARGET_FILE:${qmmana_baseline_cli}>"
        --antenna-root "${PROJECT_SOURCE_DIR}/../ANT" --skip-missing-root
)
set_tests_properties(baseline.BasicCatalog PROPERTIES
    LABELS "baseline"
    SKIP_RETURN_CODE 77
    PROCESSORS 4
    TIMEOUT 900
)

if(QMMANA_BUILD_GUI)
    add_executable(qmmana_ui_tests
        ui/test_main.cpp
        ui/antenna_table_model/antenna_table_model_test.cpp
        ui/main_window/main_window_test.cpp
    )
    target_link_libraries(qmmana_ui_tests PRIVATE qmmana::ui GTest::gtest)
    qmmana_enable_warnings(qmmana_ui_tests)
    gtest_discover_tests(qmmana_ui_tests
        DISCOVERY_MODE PRE_TEST
        DISCOVERY_TIMEOUT 10
        TEST_PREFIX "ui."
        PROPERTIES TIMEOUT 15 LABELS "ui" ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
endif()
