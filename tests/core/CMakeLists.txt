mu_add_test(
    NAME test_mu_timer
    SOURCES
        test_mu_timer.cpp
    LINK_LIBS
        MuClient
)

mu_add_test(
    NAME test_ground_truth
    SOURCES
        test_ground_truth.cpp
    LINK_LIBS
        MuClient
)

mu_add_test(
    NAME test_windows_console
    SOURCES
        test_windows_console.cpp
    LINK_LIBS
        MuClient
)

mu_add_test(
    NAME test_server_port
    SOURCES
        test_server_port.cpp
    LINK_LIBS
        MuClient
)

mu_add_test(
    NAME test_narrow_path
    SOURCES
        test_narrow_path.cpp
    LINK_LIBS
        MuClient
)

mu_add_test(
    NAME test_scene_state
    SOURCES
        test_scene_state.cpp
    LINK_LIBS
        MuClient
)

mu_add_test(
    NAME test_scene_names
    SOURCES
        test_scene_names.cpp
    LINK_LIBS
        MuClient
)

mu_add_test(
    NAME test_character_slot_step
    SOURCES
        test_character_slot_step.cpp
)

mu_add_test(
    NAME test_audio_playback
    SOURCES
        test_audio_playback.cpp
        ${CMAKE_SOURCE_DIR}/src/source/App/Platform/Windows/Winmain.cpp
    LINK_LIBS
        MuClient
)

mu_add_test(
    NAME test_decoded_sound_store
    SOURCES
        test_decoded_sound_store.cpp
    LINK_LIBS
        MuClient
)

mu_add_test(
    NAME test_waiting_sound_loads
    SOURCES
        test_waiting_sound_loads.cpp
)

mu_add_test(
    NAME test_map_sound_slots
    SOURCES
        test_map_sound_slots.cpp
    LINK_LIBS
        MuClient
)

mu_add_test(
    NAME test_platform_crypto
    SOURCES
        test_platform_crypto.cpp
    LINK_LIBS
        MuClient
)

mu_add_test(
    NAME test_mu_logger
    SOURCES
        test_mu_logger_static_init.cpp
        test_mu_logger_doctest.cpp
    LINK_LIBS
        MuClient
)

# The local-socket transport exists only in builds with the control socket.
if(ENABLE_CONTROL_SOCKET)
    mu_add_test(
        NAME test_local_socket
        SOURCES
            test_local_socket.cpp
            ${CMAKE_SOURCE_DIR}/src/source/Core/Platform/LocalSocket.cpp
        # The transport and the test's own client side are Winsock calls on
        # Windows; on POSIX they come from libc.
        LINK_LIBS
            $<$<BOOL:${WIN32}>:ws2_32>
    )
endif()

mu_add_test(
    NAME test_automation_ranges
    SOURCES
        test_automation_ranges.cpp
)

# The injected input paths in Winmain exist only in builds with the control
# socket, like the transport above.
if(ENABLE_CONTROL_SOCKET)
    mu_add_test(
        NAME test_synthetic_input
        SOURCES
            test_synthetic_input.cpp
            ${CMAKE_SOURCE_DIR}/src/source/App/Platform/Windows/Winmain.cpp
        LINK_LIBS
            MuClient
    )
endif()

mu_add_test(
    NAME test_frame_profiler
    SOURCES
        test_frame_profiler.cpp
)

mu_add_test(
    NAME test_cpu_usage_math
    SOURCES
        test_cpu_usage_math.cpp
)

mu_add_test(
    NAME test_frame_pacing
    SOURCES
        test_frame_pacing.cpp
)

add_test(
    NAME msvc_runtime_dll_staging_contract
    COMMAND "${CMAKE_COMMAND}"
        "-DMU_CMAKE_SOURCE=${CMAKE_SOURCE_DIR}/src/CMakeLists.txt"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/test_msvc_runtime_dll_staging.cmake"
)

mu_add_test(
    NAME array_slot_tests
    SOURCES
        test_array_slot.cpp
)

mu_add_test(
    NAME durability_band_tests
    SOURCES
        test_durability_band.cpp
        ${CMAKE_SOURCE_DIR}/src/source/GameLogic/Items/DurabilityBand.cpp
)

mu_add_test(
    NAME gold_amount_tier_tests
    SOURCES
        test_gold_amount_tier.cpp
        ${CMAKE_SOURCE_DIR}/src/source/GameLogic/Items/GoldAmountTier.cpp
)

# The gamepad sticks: the dead zone, a push, a stick click on purpose; which maker's glyphs a pad wears.
mu_add_test(
    NAME gamepad_stick_tests
    SOURCES
        test_gamepad_stick.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Input/GamepadKind.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Input/GamepadStick.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Input/GamepadStickClick.cpp
)

# The stick and the d-pad stepping through a grid: the lean in and out, the axis kept, the pace.
mu_add_test(
    NAME gamepad_stepper_tests
    SOURCES
        test_gamepad_stepper.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Input/GamepadStepper.cpp
)

# The page a pad button acts on: taken as it goes down, kept until it is let go.
mu_add_test(
    NAME gamepad_page_latch_tests
    SOURCES
        test_gamepad_page_latch.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Input/GamepadPageLatch.cpp
)

# The pad's button layouts: each its own inverse, the face buttons, View, Menu and the d-pad fixed.
mu_add_test(
    NAME gamepad_layout_tests
    SOURCES
        test_gamepad_layout.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Input/GamepadLayout.cpp
)

# The right stick turning the wheel over a window's long text: by the push and by the clock.
mu_add_test(
    NAME gamepad_stick_wheel_tests
    SOURCES
        test_gamepad_stick_wheel.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Input/GamepadStickWheel.cpp
)

# Which shake of the pad plays: a weaker one during a stronger one is dropped.
mu_add_test(
    NAME gamepad_rumble_tests
    SOURCES
        test_gamepad_rumble.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Input/GamepadRumble.cpp
)

# The pad's low life warning: two pulses as life falls to a quarter, again only after 40 % and 10 s.
mu_add_test(
    NAME low_life_pulse_tests
    SOURCES
        test_low_life_pulse.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Input/LowLifePulse.cpp
)

# The pad's battery line: once at 20 % or less, once more at 10 %, again only after 25 % or a cable.
mu_add_test(
    NAME gamepad_battery_tests
    SOURCES
        test_gamepad_battery.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Input/GamepadBattery.cpp
)

# The arrow keys' walk: opposite keys cancel, a diagonal is as long as a straight line.
mu_add_test(
    NAME arrow_steer_tests
    SOURCES
        test_arrow_steer.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Input/ArrowSteer.cpp
)

# The finger that plays the mouse: what a finger landing or lifting does, when a long press comes.
mu_add_test(
    NAME touch_gesture_tests
    SOURCES
        test_touch_gesture.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Input/TouchGesture.cpp
)

# The player's key bindings: the defaults, the swap when a taken key is picked, saving and repairing what was saved.
mu_add_test(
    NAME test_key_bindings
    SOURCES
        test_key_bindings.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Input/KeyBindings.cpp
)

# The low frame rate hint: the detector's windows, bar, warm-up and stalls, and which preset the hint offers.
mu_add_test(
    NAME test_low_fps_detector
    SOURCES
        test_low_fps_detector.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Performance/LowFpsDetector.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Render/Look/LowFpsHintPolicy.cpp
)

# The learned texture warm list's order and cap (Render/Sprites/TextureWarmUp keeps its names this way).
mu_add_test(
    NAME recent_names_tests
    SOURCES
        test_recent_names.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Utilities/RecentNames.cpp
)

# A log line's wide format: %hs as %s outside Windows (the web build's musl knows no %hs), a refused format kept.
mu_add_test(
    NAME log_wide_format_tests
    SOURCES
        test_wide_format.cpp
        ${CMAKE_SOURCE_DIR}/src/source/Core/Utilities/Log/WideFormat.cpp
)

# Reading a whole stream in one read (texture files): same bytes as a byte-by-byte read.
mu_add_test(
    NAME stream_bytes_tests
    SOURCES
        test_stream_bytes.cpp
)
