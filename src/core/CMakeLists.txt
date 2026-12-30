add_library(qmmana_core STATIC
    antenna_model.cpp
    antenna_stack.cpp
    antenna_stack_detail.h
    calculation_runner.cpp
    expression.cpp
    field_grid.cpp
    frequency_sweep.cpp
    impedance_matching.cpp
    mao_optimization.cpp
    mao_optimization_element.h
    mao_optimization_targets.cpp
    mao_optimization_targets.h
    mao_optimization_variables.cpp
    mao_optimization_variables.h
    optimization_search.cpp
    solver.cpp
    solver_detail.h
    legacy/calculation_tasks.h
    legacy/geometry.cpp
    legacy/geometry_error.h
    legacy/numerical_error.h
    legacy/far_field.h
    legacy/far_field.cpp
    legacy/far_field_tasks.h
    legacy/mininec.cpp
    legacy/mininec_kernel.h
    legacy/result.cpp
    swr.cpp
    swr_bandwidth.cpp
    wire_geometry.cpp
    include/qmmana/core/antenna_model.h
    include/qmmana/core/antenna_stack.h
    include/qmmana/core/calculation_runner.h
    include/qmmana/core/composite_profile.h
    include/qmmana/core/expression.h
    include/qmmana/core/field_grid.h
    include/qmmana/core/frequency_sweep.h
    include/qmmana/core/impedance_matching.h
    include/qmmana/core/optimization.h
    include/qmmana/core/optimization_search.h
    include/qmmana/core/solver.h
    include/qmmana/core/solver/solver_error.h
    include/qmmana/core/swr.h
    include/qmmana/core/swr_bandwidth.h
    include/qmmana/core/wire_geometry.h
)
add_library(qmmana::core ALIAS qmmana_core)

find_package(Threads REQUIRED)
target_link_libraries(qmmana_core PUBLIC Threads::Threads)

if(QMMANA_USE_AVX2 AND qmmana_x64 AND CMAKE_CXX_COMPILER_ID MATCHES "^(MSVC|GNU|Clang|AppleClang)$")
    # Keep the CPU check and all other calculations at the baseline ISA.
    target_sources(qmmana_core PRIVATE legacy/lu_row_avx2.cpp legacy/lu_row_avx2.h)
    set_source_files_properties(legacy/mininec.cpp PROPERTIES COMPILE_DEFINITIONS QMMANA_USE_AVX2)
    if(MSVC)
        set_source_files_properties(legacy/lu_row_avx2.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX2;/fp:strict")
    else()
        set_source_files_properties(legacy/lu_row_avx2.cpp PROPERTIES COMPILE_OPTIONS "-mavx2;-ffp-contract=off")
    endif()
endif()

if(QMMANA_USE_SLEEF)
    find_package(sleef 3.9 CONFIG REQUIRED
        HINTS "${PROJECT_SOURCE_DIR}/../build/deps/sleef-3.9.0-install")
    target_link_libraries(qmmana_core PRIVATE sleef::sleef)
    target_compile_definitions(qmmana_core PRIVATE QMMANA_USE_SLEEF)
    get_target_property(sleef_library_type sleef::sleef TYPE)
    if(sleef_library_type STREQUAL "STATIC_LIBRARY")
        target_compile_definitions(qmmana_core PRIVATE SLEEF_STATIC_LIBS)
    endif()
endif()

target_compile_features(qmmana_core PUBLIC cxx_std_20)
target_include_directories(qmmana_core PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<BUILD_INTERFACE:${PROJECT_BINARY_DIR}/generated>"
)
qmmana_enable_warnings(qmmana_core)
