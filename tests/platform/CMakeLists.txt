add_test(
    NAME no_raw_getasynckeystate
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${CMAKE_SOURCE_DIR}/src/source
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test_ac_std3_no_raw_getasynckeystate.cmake
)

add_test(
    NAME no_raw_win32_mouse
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${CMAKE_SOURCE_DIR}/src/source
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test_ac_std3_no_raw_win32_mouse.cmake
)

add_test(
    NAME no_raw_imm_apis
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${CMAKE_SOURCE_DIR}/src/source
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test_ac_std3_no_raw_imm.cmake
)

mu_add_test(
    NAME sdl_window_flags_tests
    SOURCES
        test_sdl_window_flags.cpp
    LINK_LIBS
        SDL3::SDL3
)

mu_add_test(
    NAME process_locale_tests
    SOURCES
        test_process_locale.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Platform/ProcessLocale.cpp
)

mu_add_test(
    NAME first_visit_locale_tests
    SOURCES
        test_first_visit_locale.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Platform/FirstVisitLocale.cpp
)

mu_add_test(
    NAME secure_crt_tests
    SOURCES
        test_secure_crt.cpp
)

# Font sizing uses the real UI scaling layer. Supply its application-owned globals and
# preferences through the same entry-point glue as ui_scaling_tests, including editor builds.
mu_add_test(
    NAME bundled_font_role_tests
    SOURCES
        test_bundled_font_roles.cpp
        test_translation_glyph_coverage.cpp
        ${CMAKE_SOURCE_DIR}/src/source/App/Platform/Windows/Winmain.cpp
    LINK_LIBS MuClient SDL3_ttf::SDL3_ttf SDL3::SDL3
)
target_compile_definitions(bundled_font_role_tests PRIVATE
    MU_TEST_ASSET_SOURCE="${CMAKE_SOURCE_DIR}/src/bin"
    MU_TEST_LOCALIZATION_DIR="${CMAKE_SOURCE_DIR}/src/Localization"
)

add_test(
    NAME bundled_font_assets
    COMMAND "${CMAKE_COMMAND}"
        "-DMU_ASSET_SOURCE=${CMAKE_SOURCE_DIR}/src/bin"
        "-DMU_COPY_SCRIPT=${CMAKE_SOURCE_DIR}/cmake/CopyRuntimeAssets.cmake"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/test_bundled_font_assets.cmake"
)

add_test(
    NAME copy_runtime_assets
    COMMAND "${CMAKE_COMMAND}"
        -P "${CMAKE_SOURCE_DIR}/tests/test_copy_runtime_assets.cmake"
)

# The web build's packs hold version 12 models decrypted (tools/web/make_startup_pack.py).
add_test(
    NAME startup_pack_models
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/test_startup_pack_models.py"
            "${CMAKE_SOURCE_DIR}"
)

# The web build's packs hold sounds in IMA ADPCM when it keeps them clean (tools/web/ima_adpcm.py).
add_test(
    NAME startup_pack_sounds
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/test_ima_adpcm.py"
            "${CMAKE_SOURCE_DIR}"
)

# Crash reports (Core/Platform/CrashReport.h): a probe crashes each supported way, the script
# checks the .txt and .dmp it leaves, then the crash dialog's upload against a server on 127.0.0.1.
if(WIN32)
    find_package(CURL REQUIRED)
    add_executable(crash_report_probe crash_report_probe.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Platform/win32/CrashNotice.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Platform/win32/CrashNoticeButtons.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Platform/win32/CrashNoticeLanguage.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Platform/win32/CrashNoticeText.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Platform/FirstVisitLocale.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Platform/win32/CrashReport.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Platform/win32/CrashReportFiles.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Platform/win32/CrashReportUpload.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Platform/win32/CrashReportWriter.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Platform/win32/CrashSendingWindow.cpp)
    target_include_directories(crash_report_probe PRIVATE ${CMAKE_SOURCE_DIR}/src/source)
    target_link_libraries(crash_report_probe PRIVATE user32 shell32 gdi32 imm32 CURL::libcurl)
    if(MSVC)
        target_compile_options(crash_report_probe PRIVATE /utf-8)
    endif()
    add_test(NAME crash_report COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/test_crash_report.py" $<TARGET_FILE:crash_report_probe>)
endif()
