find_package(Qt6 6.2 REQUIRED COMPONENTS Widgets PrintSupport)

add_library(qmmana_ui STATIC
    ../ui/localization/localization.cpp
    ../ui/localization/localization.h
    ../ui/localization/localization_controls.cpp
    ../ui/main_window/main_window.cpp
    ../ui/main_window/main_window.h
    ../ui/main_window/main_window_composite_profiles.cpp
    ../ui/main_window/main_window_field_export.cpp
    ../ui/main_window/main_window_model_snapshot.cpp
    ../ui/main_window/main_window_optimization.cpp
    ../ui/main_window/main_window_print.cpp
    ../ui/main_window/main_window_settings.cpp
    ../ui/main_window/main_window_wire_editor.cpp
    ../ui/main_window/input_wheel_filter.h
    ../ui/composite_profiles/composite_profiles_dialog.cpp
    ../ui/composite_profiles/composite_profiles_dialog.h
    ../ui/field_export_tab/field_export_tab.cpp
    ../ui/field_export_tab/field_export_tab.h
    ../ui/frequency_sweep_tab/frequency_sweep_tab.cpp
    ../ui/frequency_sweep_tab/frequency_sweep_tab.h
    ../ui/frequency_sweep_tab/swr_curve.cpp
    ../ui/frequency_sweep_tab/swr_curve.h
    ../ui/optimization_tab/optimization_tab.cpp
    ../ui/optimization_tab/optimization_tab.h
    ../ui/optimization_tab/optimization_settings_dialog.cpp
    ../ui/optimization_tab/optimization_settings_dialog.h
    ../ui/antenna_table/antenna_table_view.h
    ../ui/antenna_table/table_editor.h
    ../ui/antenna_table/antenna_table_model.cpp
    ../ui/antenna_table/antenna_table_model.h
    ../ui/antenna_view/antenna_view.cpp
    ../ui/antenna_view/antenna_view.h
    ../ui/antenna_view/view_rotation.h
    ../ui/pattern_view/pattern_3d_view.cpp
    ../ui/pattern_view/pattern_3d_view.h
    ../ui/pattern_view/pattern_view.cpp
    ../ui/pattern_view/pattern_view.h
    ../ui/print_report/print_report.cpp
    ../ui/print_report/print_report.h
    ../ui/result_comparison_tab/result_comparison_tab.cpp
    ../ui/result_comparison_tab/result_comparison_tab.h
    ../ui/wire_editor/wire_canvas.cpp
    ../ui/wire_editor/wire_canvas.h
    ../ui/wire_editor/wire_editor.cpp
    ../ui/wire_editor/wire_editor.h
)
add_library(qmmana::ui ALIAS qmmana_ui)
target_include_directories(qmmana_ui PUBLIC "${PROJECT_SOURCE_DIR}/ui")
target_link_libraries(qmmana_ui PUBLIC qmmana::io Qt6::Widgets PRIVATE Qt6::PrintSupport)
qt_add_resources(qmmana_ui ui_translations
    PREFIX "/localization"
    BASE "${PROJECT_SOURCE_DIR}/ui/localization"
    FILES
        ../ui/localization/ru_main_window.json
        ../ui/localization/ru_main_window_parts.json
        ../ui/localization/ru_tabs.json
        ../ui/localization/ru_views_reports.json
        ../ui/localization/ru_diagnostics.json
        ../ui/localization/ru_diagnostics_geometry.json
        ../ui/localization/ru_diagnostics_io.json
        ../ui/localization/ru_qt.json
)
qmmana_enable_warnings(qmmana_ui)

qt_add_executable(qmmana_gui main.cpp)
target_link_libraries(qmmana_gui PRIVATE qmmana::ui)
qt_add_resources(qmmana_gui app_icon
    PREFIX "/app"
    FILES qmmana.png
)
set_target_properties(qmmana_gui PROPERTIES
    WIN32_EXECUTABLE TRUE
    MACOSX_BUNDLE TRUE
)
if(WIN32)
    set_property(TARGET qmmana_gui PROPERTY OUTPUT_NAME qmmana)
    target_sources(qmmana_gui PRIVATE qmmana.rc "${qmmana_version_resource}")
    set_property(SOURCE qmmana.rc PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/qmmana.ico")
endif()
qmmana_enable_warnings(qmmana_gui)
