# Keep upstream raylib 5.5 immutable; compile a narrowly patched rcore copy.
# Android may publish an initial 1x1 NativeWindow. Its buffer geometry must be
# set before raylib caches display dimensions and computes screenScale.
function(slt_android_buffer_geometry raylib_source)
    if(NOT ANDROID)
        return()
    endif()
    set(_slt_dir "${CMAKE_CURRENT_BINARY_DIR}/slt-raylib-platform")
    file(READ "${raylib_source}/src/platforms/rcore_android.c" _slt_backend)
    string(REPLACE "\r\n" "\n" _slt_backend "${_slt_backend}")
    string(SHA256 _slt_hash "${_slt_backend}")
    if(NOT _slt_hash STREQUAL "a17a8c75ffa9710dec042769191f07d0352af7de0c197adbcfa883d78d2234d8")
        message(FATAL_ERROR "Unexpected raylib Android backend; review the pinned 5.5 geometry patch")
    endif()
    set(_slt_needle "                    CORE.Window.display.width = ANativeWindow_getWidth(platform.app->window);
                    CORE.Window.display.height = ANativeWindow_getHeight(platform.app->window);")
    string(FIND "${_slt_backend}" "${_slt_needle}" _slt_position)
    if(_slt_position LESS 0)
        message(FATAL_ERROR "Pinned Android initialization site missing")
    endif()
    set(_slt_patch "                    // SLT alteration: a rotation can still report portrait dimensions after a successful buffer resize.
                    int reportedWidth = ANativeWindow_getWidth(platform.app->window);
                    int reportedHeight = ANativeWindow_getHeight(platform.app->window);
                    if ((CORE.Window.screen.width > 1) && (CORE.Window.screen.height > 1))
                    {
                        int geometry = ANativeWindow_setBuffersGeometry(app->window, CORE.Window.screen.width, CORE.Window.screen.height, 0);
                        TRACELOG(LOG_INFO, \"ANDROID: SLT_BUFFER_GEOMETRY: %i x %i result=%i\", CORE.Window.screen.width, CORE.Window.screen.height, geometry);
                        CORE.Window.display.width = CORE.Window.screen.width;
                        CORE.Window.display.height = CORE.Window.screen.height;
                    }
                    else
                    {
                        CORE.Window.display.width = reportedWidth;
                        CORE.Window.display.height = reportedHeight;
                    }
                    TRACELOG(LOG_INFO, \"ANDROID: SLT_PHYSICAL_RENDER_SIZE: %i x %i reported=%i x %i\", CORE.Window.display.width, CORE.Window.display.height, reportedWidth, reportedHeight);")
    string(REPLACE "${_slt_needle}" "${_slt_patch}" _slt_backend "${_slt_backend}")

    # SLT alteration 2: latch intra-frame quick touch taps (ACTION_DOWN + ACTION_UP in the same PollInputEvents pass)
    # so fast human taps on Android menus and combat buttons are never dropped before the frame reads input.
    set(_slt_poll_decl "// Register all input events
void PollInputEvents(void)")
    string(FIND "${_slt_backend}" "${_slt_poll_decl}" _slt_poll_pos)
    if(_slt_poll_pos LESS 0)
        message(FATAL_ERROR "Pinned Android PollInputEvents site missing")
    endif()
    set(_slt_poll_decl_patch "// SLT alteration: preserve intra-frame touch down+up for one game frame
static bool sltTouchDownThisPoll = false;
static bool sltTouchLatched = false;
static Vector2 sltLatchedTouchPos = { 0.0f, 0.0f };

// Register all input events
void PollInputEvents(void)")
    string(REPLACE "${_slt_poll_decl}" "${_slt_poll_decl_patch}" _slt_backend "${_slt_backend}")

    set(_slt_prev_touch "    // Register previous touch states
    for (int i = 0; i < MAX_TOUCH_POINTS; i++) CORE.Input.Touch.previousTouchState[i] = CORE.Input.Touch.currentTouchState[i];")
    string(FIND "${_slt_backend}" "${_slt_prev_touch}" _slt_prev_pos)
    if(_slt_prev_pos LESS 0)
        message(FATAL_ERROR "Pinned Android previousTouchState site missing")
    endif()
    set(_slt_prev_touch_patch "    // Register previous touch states
    for (int i = 0; i < MAX_TOUCH_POINTS; i++) CORE.Input.Touch.previousTouchState[i] = CORE.Input.Touch.currentTouchState[i];
    if (sltTouchLatched)
    {
        CORE.Input.Touch.pointCount = 0;
        CORE.Input.Touch.currentTouchState[MOUSE_BUTTON_LEFT] = 0;
        sltTouchLatched = false;
    }
    sltTouchDownThisPoll = false;")
    string(REPLACE "${_slt_prev_touch}" "${_slt_prev_touch_patch}" _slt_backend "${_slt_backend}")

    set(_slt_flags_anchor "    int32_t action = AMotionEvent_getAction(event);
    unsigned int flags = action & AMOTION_EVENT_ACTION_MASK;")
    string(FIND "${_slt_backend}" "${_slt_flags_anchor}" _slt_flags_pos)
    if(_slt_flags_pos LESS 0)
        message(FATAL_ERROR "Pinned Android touch action flags site missing")
    endif()
    set(_slt_flags_patch "    int32_t action = AMotionEvent_getAction(event);
    unsigned int flags = action & AMOTION_EVENT_ACTION_MASK;
    if (flags == AMOTION_EVENT_ACTION_DOWN)
    {
        sltTouchDownThisPoll = true;
        sltLatchedTouchPos = CORE.Input.Touch.position[0];
        sltTouchLatched = false;
    }")
    string(REPLACE "${_slt_flags_anchor}" "${_slt_flags_patch}" _slt_backend "${_slt_backend}")

    set(_slt_mouse_anchor "    // Map touch[0] as mouse input for convenience
    CORE.Input.Mouse.currentPosition = CORE.Input.Touch.position[0];
    CORE.Input.Mouse.currentWheelMove = (Vector2){ 0.0f, 0.0f };")
    string(FIND "${_slt_backend}" "${_slt_mouse_anchor}" _slt_mouse_pos)
    if(_slt_mouse_pos LESS 0)
        message(FATAL_ERROR "Pinned Android mouse mapping site missing")
    endif()
    set(_slt_mouse_patch "    // Map touch[0] as mouse input for convenience
    CORE.Input.Mouse.currentPosition = CORE.Input.Touch.position[0];
    CORE.Input.Mouse.currentWheelMove = (Vector2){ 0.0f, 0.0f };
    if ((flags == AMOTION_EVENT_ACTION_UP) && sltTouchDownThisPoll && (CORE.Input.Touch.pointCount == 0))
    {
        CORE.Input.Touch.pointCount = 1;
        CORE.Input.Touch.pointId[0] = 0;
        CORE.Input.Touch.position[0] = sltLatchedTouchPos;
        CORE.Input.Touch.currentTouchState[MOUSE_BUTTON_LEFT] = 1;
        CORE.Input.Mouse.previousPosition = sltLatchedTouchPos;
        CORE.Input.Mouse.currentPosition = sltLatchedTouchPos;
        sltTouchLatched = true;
    }")
    string(REPLACE "${_slt_mouse_anchor}" "${_slt_mouse_patch}" _slt_backend "${_slt_backend}")

    # SLT alteration 3: record lastButtonPressed on Android gamepads so GetGamepadButtonPressed() works for remapping.
    set(_slt_pad_anchor "            if (AKeyEvent_getAction(event) == AKEY_EVENT_ACTION_DOWN)
            {
                CORE.Input.Gamepad.currentButtonState[0][button] = 1;
            }")
    string(FIND "${_slt_backend}" "${_slt_pad_anchor}" _slt_pad_pos)
    if(_slt_pad_pos LESS 0)
        message(FATAL_ERROR "Pinned Android gamepad button press site missing")
    endif()
    set(_slt_pad_patch "            if (AKeyEvent_getAction(event) == AKEY_EVENT_ACTION_DOWN)
            {
                CORE.Input.Gamepad.currentButtonState[0][button] = 1;
                CORE.Input.Gamepad.lastButtonPressed = button;
            }")
    string(REPLACE "${_slt_pad_anchor}" "${_slt_pad_patch}" _slt_backend "${_slt_backend}")

    file(MAKE_DIRECTORY "${_slt_dir}/platforms")
    configure_file("${raylib_source}/src/rcore.c" "${_slt_dir}/rcore.c" COPYONLY)
    file(CONFIGURE OUTPUT "${_slt_dir}/platforms/rcore_android.c" CONTENT "${_slt_backend}" @ONLY NEWLINE_STYLE UNIX)
    get_target_property(_slt_sources raylib SOURCES)
    list(FILTER _slt_sources EXCLUDE REGEX "(^|[/\\\\])rcore[.]c$")
    set_property(TARGET raylib PROPERTY SOURCES "${_slt_sources}")
    target_sources(raylib PRIVATE "${_slt_dir}/rcore.c")
    target_include_directories(raylib PRIVATE "${raylib_source}/src")
    message(STATUS "SLT physical Android buffer geometry fix enabled (pinned raylib 5.5)")
endfunction()
