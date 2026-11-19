add_library(qmmana_io STATIC
    field_csv.cpp
    frequency_sweep_csv.cpp
    legacy_binary_antenna.cpp
    legacy_binary_codec.cpp
    legacy_binary_codec_detail.h
    mab_codec.cpp
    mao_codec.cpp
    maa_codec/maa_codec.cpp
    maa_codec/maa_codec_detail.h
    maa_codec/maa_composite_profiles.cpp
    maa_codec/maa_error.cpp
    maa_codec/maa_parser.cpp
    maa_codec/maa_stack.cpp
    maa_codec/maa_writer.cpp
    include/qmmana/io/field_csv.h
    include/qmmana/io/frequency_sweep_csv.h
    include/qmmana/io/legacy_binary_codec.h
    include/qmmana/io/mab_codec.h
    include/qmmana/io/mao_codec.h
    include/qmmana/io/mao_optimization.h
    include/qmmana/io/maa_codec.h
    include/qmmana/io/maa_composite_profiles.h
    include/qmmana/io/maa_codec/maa_error.h
    include/qmmana/io/maa_stack.h
)
add_library(qmmana::io ALIAS qmmana_io)

target_compile_features(qmmana_io PUBLIC cxx_std_20)
target_include_directories(qmmana_io PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
)
target_link_libraries(qmmana_io PUBLIC qmmana::core)
qmmana_enable_warnings(qmmana_io)
