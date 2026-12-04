#pragma once
#include "raylib.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

// Presentation preferences are deliberately separate from the deterministic game state.
namespace SLTPrefs {
#if defined(PLATFORM_ANDROID)
inline constexpr bool Mobile = true;
#else
inline constexpr bool Mobile = false;
#endif
inline constexpr int QualityCount = 5; // 0=Ultra Low, 1=Low, 2=Medium, 3=High, 4=Ultra High

struct Values {
    int quality = Mobile ? 2 : 3;
    int windowMode = 0, resolution = 0, fps = 60;
    bool vsync = true, integerScale = false, particles = true, shake = true, showFps = false, autoPause = true;
    bool lighting = true, trails = !Mobile, postFx = !Mobile, smoothFilter = false;
    float master = .85f, music = .65f, effects = .85f, voice = .9f, brightness = 1.f, deadzone = .22f;
    bool touch = Mobile, leftHanded = false, vibration = true;
    float touchSize = 1.f, touchOpacity = .65f, touchInset = 0.f;
    std::array<int, 20> keys{};
    std::array<int, 10> buttons{};
};

class Preferences {
public:
    Values value;
    bool open = false, changed = false, windowChanged = false;
    int smokeScaleOverride = 0;
    std::string status;
    bool musicAvailable = true, voicesAvailable = true;

    Preferences(std::filesystem::path file, bool fighter)
        : path(std::move(file)), fighting(fighter) {
        musicAvailable = voicesAvailable = fighter;
        Defaults();
        Load();
        TraceLog(LOG_INFO, "SLT_PREFS_LOADED: mobile=%d master=%.2f left=%d size=%.2f deadzone=%.3f quality=%d",
                 Mobile, value.master, value.leftHanded, value.touchSize, value.deadzone, value.quality);
    }

    static const char* QualityName(int q) {
        static constexpr const char* kNames[QualityCount] = {"Ultra Low", "Low", "Medium", "High", "Ultra High"};
        return kNames[std::clamp(q, 0, QualityCount - 1)];
    }

    void ApplyQualityPreset(int q) {
        value.quality = std::clamp(q, 0, QualityCount - 1);
        switch (value.quality) {
        case 0: // Ultra Low
            value.particles = false;
            value.lighting = false;
            value.trails = false;
            value.postFx = false;
            value.smoothFilter = false;
            break;
        case 1: // Low
            value.particles = true;
            value.lighting = false;
            value.trails = false;
            value.postFx = false;
            break;
        case 2: // Medium
            value.particles = true;
            value.lighting = true;
            value.trails = false;
            value.postFx = false;
            break;
        case 3: // High
            value.particles = true;
            value.lighting = true;
            value.trails = true;
            value.postFx = true;
            break;
        case 4: // Ultra High
        default:
            value.particles = true;
            value.lighting = true;
            value.trails = true;
            value.postFx = true;
            break;
        }
    }

    int RenderScale() const {
        if (smokeScaleOverride > 0) return smokeScaleOverride;
        if (Mobile) {
            if (value.quality >= 4) return 3; // 1920x1080 Full HD
            if (value.quality >= 3) return 2; // 1280x720 HD
            return 1;                         // 640x360 native pixel scale
        }
        switch (std::clamp(value.quality, 0, QualityCount - 1)) {
        case 0: return 1;                    // 640x360
        case 1: return 2;                    // 1280x720
        case 2: return 3;                    // 1920x1080
        case 3: return 4;                    // 2560x1440
        case 4: return fighting ? 6 : 4;     // 3840x2160 4K UHD
        default: return 3;
        }
    }

    int Key(int player, int action) const { return value.keys[player * 10 + action]; }
    bool Down(int player, int action) const { return IsKeyDown(Key(player, action)); }
    bool Pressed(int player, int action) const { return IsKeyPressed(Key(player, action)); }
    float EffectVolume() const { return value.effects; }

    Vector2 ControlPoint(Vector2 point, float width, float height) const {
        const float inset = value.touchInset * width;
        point.x += point.x < width / 2 ? inset : -inset;
        point.y -= value.touchInset * height * .35f;
        if (value.leftHanded) point.x = width - point.x;
        return point;
    }

    Vector2 ControlInput(Vector2 point, float width, float height) const {
        if (value.leftHanded) point.x = width - point.x;
        point.x += point.x < width / 2 ? -value.touchInset * width : value.touchInset * width;
        point.y += value.touchInset * height * .35f;
        return point;
    }

    void Show(int category = 0) {
        open = true;
        tab = std::clamp(category, 0, 4);
        selected = 0;
        scroll = 0;
        capture = -1;
        page = 0;
        previousDown = GetTouchPointCount() > 0 || IsMouseButtonDown(MOUSE_LEFT_BUTTON);
        lastMouse = GetMousePosition();
        repeatDirX = repeatDirY = 0;
        repeatTimerX = repeatTimerY = 0.f;
        changed = false;
        TraceLog(LOG_INFO, "SLT_SETTINGS: opened mobile=%d", Mobile);
    }

    void Close() {
        open = false;
        capture = -1;
        Save();
        TraceLog(LOG_INFO, "SLT_SETTINGS: saved quality=%d fps=%d", value.quality, value.fps);
    }

    void Defaults() {
        value = Values{};
        ApplyQualityPreset(Mobile ? 2 : 3);
        const int fightKeys[20] = {KEY_A, KEY_D, KEY_W, KEY_S, KEY_F, KEY_G, KEY_H, KEY_R, KEY_T, KEY_Y,
                                   KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN, KEY_J, KEY_K, KEY_L, KEY_U, KEY_I, KEY_O};
        const int nightKeys[20] = {KEY_A, KEY_D, KEY_S, KEY_SPACE, KEY_J, KEY_F, KEY_G, KEY_R, KEY_T, KEY_Y,
                                   KEY_LEFT, KEY_RIGHT, KEY_DOWN, KEY_KP_1, KEY_KP_2, KEY_K, KEY_L, KEY_U, KEY_I, KEY_O};
        std::copy_n(fighting ? fightKeys : nightKeys, 20, value.keys.begin());
        value.buttons = {GAMEPAD_BUTTON_RIGHT_FACE_LEFT,  GAMEPAD_BUTTON_RIGHT_FACE_UP,
                         GAMEPAD_BUTTON_RIGHT_FACE_RIGHT, GAMEPAD_BUTTON_RIGHT_FACE_DOWN,
                         GAMEPAD_BUTTON_RIGHT_TRIGGER_1,  GAMEPAD_BUTTON_RIGHT_TRIGGER_2,
                         GAMEPAD_BUTTON_RIGHT_TRIGGER_2,  GAMEPAD_BUTTON_LEFT_TRIGGER_2,
                         GAMEPAD_BUTTON_RIGHT_FACE_DOWN,  GAMEPAD_BUTTON_RIGHT_FACE_LEFT};
    }

    bool Save() {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        std::ofstream out(path);
        if (!out) {
            status = "Nao foi possivel salvar as preferencias";
            return false;
        }
        out << "schema 2\n";
#define SLT_SAVE(field) out << #field << ' ' << value.field << '\n';
        SLT_SAVE(quality) SLT_SAVE(windowMode) SLT_SAVE(resolution) SLT_SAVE(fps) SLT_SAVE(vsync) SLT_SAVE(integerScale)
        SLT_SAVE(particles) SLT_SAVE(lighting) SLT_SAVE(trails) SLT_SAVE(postFx) SLT_SAVE(smoothFilter)
        SLT_SAVE(shake) SLT_SAVE(showFps) SLT_SAVE(autoPause) SLT_SAVE(master) SLT_SAVE(music)
        SLT_SAVE(effects) SLT_SAVE(voice) SLT_SAVE(brightness) SLT_SAVE(deadzone) SLT_SAVE(touch) SLT_SAVE(leftHanded)
        SLT_SAVE(vibration) SLT_SAVE(touchSize) SLT_SAVE(touchOpacity) SLT_SAVE(touchInset)
#undef SLT_SAVE
        for (int i = 0; i < 20; i++) out << "key" << i << ' ' << value.keys[i] << '\n';
        for (int i = 0; i < 10; i++) out << "button" << i << ' ' << value.buttons[i] << '\n';
        out.flush();
        TraceLog(LOG_INFO, "SLT_PREFS_SAVED: master=%.2f left=%d size=%.2f deadzone=%.3f quality=%d",
                 value.master, value.leftHanded, value.touchSize, value.deadzone, value.quality);
        return static_cast<bool>(out);
    }

    void Load() {
        std::ifstream input(path);
        std::string name;
        float number;
        int fileSchema = 1;
        bool hasQuality = false, hasLighting = false, hasTrails = false, hasPostFx = false;
        while (input >> name >> number) {
            if (!std::isfinite(number)) continue;
            if (name == "schema") { fileSchema = static_cast<int>(number); continue; }
            if (name == "quality") {
                value.quality = static_cast<int>(std::clamp(number, 0.f, float(QualityCount - 1)));
                hasQuality = true;
                continue;
            }
#define SLT_LOAD(field, low, high) if (name == #field) { value.field = static_cast<decltype(value.field)>(std::clamp(number, float(low), float(high))); continue; }
            SLT_LOAD(windowMode, 0, 2) SLT_LOAD(resolution, 0, 3) SLT_LOAD(fps, 30, Mobile ? 120 : 240)
            SLT_LOAD(vsync, 0, 1) SLT_LOAD(integerScale, 0, 1) SLT_LOAD(particles, 0, 1)
            if (name == "lighting") { value.lighting = number >= 0.5f; hasLighting = true; continue; }
            if (name == "trails") { value.trails = number >= 0.5f; hasTrails = true; continue; }
            if (name == "postFx") { value.postFx = number >= 0.5f; hasPostFx = true; continue; }
            SLT_LOAD(smoothFilter, 0, 1)
            SLT_LOAD(shake, 0, 1) SLT_LOAD(showFps, 0, 1) SLT_LOAD(autoPause, 0, 1)
            SLT_LOAD(master, 0, 1) SLT_LOAD(music, 0, 1) SLT_LOAD(effects, 0, 1) SLT_LOAD(voice, 0, 1)
            SLT_LOAD(brightness, .65, 1.3) SLT_LOAD(deadzone, .05, .6)
            SLT_LOAD(touch, 0, 1) SLT_LOAD(leftHanded, 0, 1) SLT_LOAD(vibration, 0, 1)
            SLT_LOAD(touchSize, .75, 1.35) SLT_LOAD(touchOpacity, .15, .95) SLT_LOAD(touchInset, 0, .065)
#undef SLT_LOAD
            for (int i = 0; i < 20; i++)
                if (name == "key" + std::to_string(i) && number >= 32 && number <= 348)
                    value.keys[i] = static_cast<int>(number);
            for (int i = 0; i < 10; i++)
                if (name == "button" + std::to_string(i) && number >= 1 && number <= 17)
                    value.buttons[i] = static_cast<int>(number);
        }
        if (fileSchema < 2 && hasQuality && !hasLighting && !hasTrails && !hasPostFx) {
            // Migrate legacy 0..3 quality levels cleanly into 0..4 (Low..Ultra High)
            ApplyQualityPreset(std::clamp(value.quality + 1, 0, QualityCount - 1));
        }
        if (Mobile) value.touch = true;
    }

    void ApplyWindow(bool hidden = false) const {
        if (hidden) return;
        if (!Mobile) {
            if (IsWindowFullscreen()) ToggleFullscreen();
            if (IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE)) ToggleBorderlessWindowed();
            int monitor = GetCurrentMonitor();
            const int widths[] = {1280, 1600, 1920, 2560};
            int width = std::min(widths[value.resolution], std::max(640, GetMonitorWidth(monitor) - 80));
            width = std::min(width, std::max(640, (GetMonitorHeight(monitor) - 80) * 16 / 9));
            SetWindowSize(width, width * 9 / 16);
            Vector2 origin = GetMonitorPosition(monitor);
            SetWindowPosition(static_cast<int>(origin.x + (GetMonitorWidth(monitor) - width) / 2),
                              static_cast<int>(origin.y + (GetMonitorHeight(monitor) - width * 9 / 16) / 2));
            if (value.windowMode == 1) ToggleBorderlessWindowed();
            else if (value.windowMode == 2) {
                SetWindowSize(GetMonitorWidth(monitor), GetMonitorHeight(monitor));
                ToggleFullscreen();
            }
            if (value.vsync) SetWindowState(FLAG_VSYNC_HINT);
            else ClearWindowState(FLAG_VSYNC_HINT);
        }
        SetTargetFPS(value.fps);
    }

    void Update() {
        if (!open) return;
        changed = false;
        windowChanged = false;
        const float dt = std::clamp(GetFrameTime(), 0.0f, 0.1f);
        const float scale = std::min(GetScreenWidth() / 960.f, GetScreenHeight() / 540.f);
        const Vector2 rawMouse = GetMousePosition();
        const bool mouseMoved = !Mobile && (std::fabs(rawMouse.x - lastMouse.x) > 1.5f || std::fabs(rawMouse.y - lastMouse.y) > 1.5f);
        if (mouseMoved) lastMouse = rawMouse;
        Vector2 pointer = GetTouchPointCount() ? GetTouchPosition(0) : rawMouse;
        pointer = {(pointer.x - (GetScreenWidth() - 960 * scale) / 2) / scale,
                   (pointer.y - (GetScreenHeight() - 540 * scale) / 2) / scale};
        bool down = GetTouchPointCount() > 0 || IsMouseButtonDown(MOUSE_LEFT_BUTTON);
        bool tapped = down && !previousDown;
        previousDown = down;
        auto hit = [&](Rectangle rect) { return tapped && CheckCollisionPointRec(pointer, rect); };

        if (capture >= 0) {
            int key = GetKeyPressed();
            if (key == KEY_ESCAPE || IsKeyPressed(KEY_BACK) || (!Mobile && IsMouseButtonPressed(MOUSE_RIGHT_BUTTON))) {
                capture = -1;
                status = "Alteracao cancelada";
                return;
            }
            if (capturePad) {
                int button = GetGamepadButtonPressed();
                if (button > 0) {
                    value.buttons[capture] = button;
                    capture = -1;
                    status = "Botao atualizado";
                    Save();
                }
            } else if (key >= 32 && key <= 348) {
                int index = player * 10 + capture;
                for (int i = player * 10; i < player * 10 + 10; i++)
                    if (i != index && value.keys[i] == key) value.keys[i] = value.keys[index];
                value.keys[index] = key;
                capture = -1;
                status = "Tecla atualizada";
                Save();
            }
            return;
        }

        if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACK) ||
            (!Mobile && IsMouseButtonPressed(MOUSE_RIGHT_BUTTON)) ||
            hit({772, 24, 160, 42}) ||
            IsGamepadButtonPressed(0, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT)) {
            Close();
            return;
        }

        for (int i = 0; i < 5; i++) {
            if (hit({26.f + i * 184, 88, 176, 43})) {
                tab = i;
                selected = 0;
                page = 0;
                scroll = 0;
                status.clear();
                TraceLog(LOG_INFO, "SLT_SETTINGS_TAB: %d", tab);
            }
        }
        if (IsKeyPressed(KEY_TAB) || IsGamepadButtonPressed(0, GAMEPAD_BUTTON_RIGHT_TRIGGER_1)) {
            tab = (tab + 1) % 5;
            selected = 0;
            page = 0;
            scroll = 0;
            status.clear();
            TraceLog(LOG_INFO, "SLT_SETTINGS_TAB: %d", tab);
        }
        if (IsGamepadButtonPressed(0, GAMEPAD_BUTTON_LEFT_TRIGGER_1)) {
            tab = (tab + 4) % 5;
            selected = 0;
            page = 0;
            scroll = 0;
            status.clear();
            TraceLog(LOG_INFO, "SLT_SETTINGS_TAB: %d", tab);
        }

        auto rows = Rows();
        const int rowCount = static_cast<int>(rows.size());
        if (selected >= rowCount) selected = std::max(0, rowCount - 1);

        // Hold-to-repeat navigation for keyboard and gamepad
        const bool upHeld = IsKeyDown(KEY_UP) || IsKeyDown(KEY_W) ||
                            IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_FACE_UP) ||
                            (IsGamepadAvailable(0) && GetGamepadAxisMovement(0, GAMEPAD_AXIS_LEFT_Y) < -0.55f);
        const bool downHeld = IsKeyDown(KEY_DOWN) || IsKeyDown(KEY_S) ||
                              IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_FACE_DOWN) ||
                              (IsGamepadAvailable(0) && GetGamepadAxisMovement(0, GAMEPAD_AXIS_LEFT_Y) > 0.55f);
        const bool leftHeld = IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_A) ||
                              IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_FACE_LEFT) ||
                              (IsGamepadAvailable(0) && GetGamepadAxisMovement(0, GAMEPAD_AXIS_LEFT_X) < -0.55f);
        const bool rightHeld = IsKeyDown(KEY_RIGHT) || IsKeyDown(KEY_D) ||
                               IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_FACE_RIGHT) ||
                               (IsGamepadAvailable(0) && GetGamepadAxisMovement(0, GAMEPAD_AXIS_LEFT_X) > 0.55f);

        int moveY = StepRepeat(downHeld ? 1 : (upHeld ? -1 : 0), repeatDirY, repeatTimerY, dt);
        if (moveY != 0 && rowCount > 0) {
            selected = (selected + moveY + rowCount) % rowCount;
            if (Mobile) scroll = (selected / 4) * 4;
        }

        if (Mobile && rowCount > 4 && hit({720, 475, 212, 54})) {
            scroll = (scroll + 4 >= rowCount) ? 0 : scroll + 4;
            selected = scroll;
        }

        int dir = StepRepeat(rightHeld ? 1 : (leftHeld ? -1 : 0), repeatDirX, repeatTimerX, dt);
        if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE) ||
            IsGamepadButtonPressed(0, GAMEPAD_BUTTON_RIGHT_FACE_DOWN)) {
            dir = 1;
        }

        const float startY = DesktopStartY(rowCount);
        const float pitch = DesktopPitch(rowCount);
        const float rowH = DesktopRowHeight(rowCount);

        for (int i = Mobile ? scroll : 0; i < rowCount && (!Mobile || i < scroll + 4); i++) {
            const float y = Mobile ? (151.f + (i - scroll) * 78.f) : (startY + i * pitch);
            const float h = Mobile ? 68.f : rowH;
            const Rectangle fullRow{26.f, y, 906.f, h};
            const Rectangle minusRect = Mobile ? Rectangle{646.f, y, 76.f, 68.f} : Rectangle{666.f, y, 48.f, h};
            const Rectangle plusRect = Mobile ? Rectangle{844.f, y, 76.f, 68.f} : Rectangle{868.f, y, 48.f, h};
            const Rectangle labelRect = Mobile ? Rectangle{36.f, y, 600.f, 68.f} : Rectangle{36.f, y, 622.f, h};
            if (mouseMoved && CheckCollisionPointRec(pointer, fullRow)) {
                selected = i;
            }
            if (hit(minusRect)) {
                selected = i;
                dir = -1;
            }
            if (hit(plusRect) || hit(labelRect)) {
                selected = i;
                dir = 1;
            }
        }

        // Mouse wheel adjusts selected/hovered row cleanly on Desktop
        if (!Mobile && rowCount > 0) {
            const float wheel = GetMouseWheelMove();
            if (std::fabs(wheel) > 0.1f) {
                if (CheckCollisionPointRec(pointer, {660.f, 138.f, 265.f, 345.f})) {
                    dir = wheel > 0 ? 1 : -1;
                } else {
                    selected = (selected + (wheel > 0 ? -1 : 1) + rowCount) % rowCount;
                }
            }
        }

        if (dir && !ReadOnly(selected)) {
            Edit(selected, dir);
            changed = true;
            windowChanged = tab == 0 && (Mobile ? selected == 1 : selected <= 3);
            Save();
        }
        if (hit({26, Mobile ? 475.f : 489.f, 200, Mobile ? 54.f : 34.f})) {
            Defaults();
            status = "Padroes restaurados";
            changed = true;
            windowChanged = true;
            Save();
        }
    }

    void Draw() const {
        if (!open) return;
        const float scale = std::min(GetScreenWidth() / 960.f, GetScreenHeight() / 540.f);
        Camera2D camera{};
        camera.zoom = scale;
        camera.offset = {(GetScreenWidth() - 960 * scale) / 2, (GetScreenHeight() - 540 * scale) / 2};
        DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), Color{2, 4, 12, 245});
        BeginMode2D(camera);

        DrawText("CONFIGURACOES", 28, 30, 31, Color{224, 204, 255, 255});
        Box({772, 24, 160, 42}, "Salvar e voltar");
        const char* tabs[] = {"Tela", "Graficos", "Audio", "Controles", "Celular"};
        for (int i = 0; i < 5; i++) Box({26.f + i * 184, 88, 176, 43}, tabs[i], i == tab);

        auto rows = Rows();
        const int rowCount = static_cast<int>(rows.size());
        const float startY = DesktopStartY(rowCount);
        const float pitch = DesktopPitch(rowCount);
        const float rowH = DesktopRowHeight(rowCount);

        for (int i = Mobile ? scroll : 0; i < rowCount && (!Mobile || i < scroll + 4); i++) {
            const float y = Mobile ? (151.f + (i - scroll) * 78.f) : (startY + i * pitch);
            const float h = Mobile ? 68.f : rowH;
            const bool isSel = (i == selected);
            DrawRectangleRounded(Rectangle{26.f, y, 906.f, h}, 0.08f, 4,
                                 isSel ? Color{42, 44, 74, 255} : Color{18, 22, 36, 255});
            DrawRectangleLinesEx(Rectangle{26.f, y, 906.f, h}, isSel ? 1.5f : 1.0f,
                                 isSel ? Color{255, 213, 92, 220} : Color{45, 58, 84, 190});
            const int labelFont = Mobile ? 19 : (rowCount > 8 ? 16 : 18);
            DrawText(rows[i].first.c_str(), 40, static_cast<int>(y + (h - labelFont) * 0.5f), labelFont,
                     ReadOnly(i) ? Color{150, 162, 184, 255} : RAYWHITE);

            const Rectangle minusRect = Mobile ? Rectangle{646.f, y, 76.f, 68.f} : Rectangle{666.f, y, 48.f, h};
            const Rectangle plusRect = Mobile ? Rectangle{844.f, y, 76.f, 68.f} : Rectangle{868.f, y, 48.f, h};
            if (!ReadOnly(i)) Box(minusRect, "-");

            const float valLeft = minusRect.x + minusRect.width + 4.f;
            const float valWidth = plusRect.x - 4.f - valLeft;
            const std::string& valStr = rows[i].second;
            int valFont = Mobile ? 16 : (rowCount > 8 ? 15 : 16);
            while (valFont > 10 && MeasureText(valStr.c_str(), valFont) > static_cast<int>(valWidth)) {
                valFont--;
            }
            const int tw = MeasureText(valStr.c_str(), valFont);
            DrawText(valStr.c_str(), static_cast<int>(valLeft + (valWidth - tw) * 0.5f),
                     static_cast<int>(y + (h - valFont) * 0.5f), valFont,
                     ReadOnly(i) ? Color{135, 160, 190, 255} : Color{155, 222, 255, 255});
            if (!ReadOnly(i)) Box(plusRect, "+");
        }

        Box({26, Mobile ? 475.f : 489.f, 200, Mobile ? 54.f : 34.f}, "Restaurar padroes");
        if (Mobile && rowCount > 4) {
            const int curPage = (scroll / 4) + 1;
            const int totalPages = (rowCount + 3) / 4;
            const std::string moreLabel = "Mais (" + std::to_string(curPage) + "/" + std::to_string(totalPages) + ") >";
            Box({720, 475, 212, 54}, moreLabel.c_str());
        }
        const char* hint = Mobile
                               ? "Toque em uma opcao ou nos botoes - / +. As preferencias ficam salvas."
                               : "Setas/Mouse: ajustar | Tab/LB/RB: aba | Esc/Dir/B: salvar e voltar";
        if (!Mobile || !status.empty())
            DrawText(status.empty() ? hint : status.c_str(), 240, Mobile ? 495 : 500, Mobile ? 11 : 13, LIGHTGRAY);

        if (capture >= 0) {
            DrawRectangle(110, 211, 740, 125, Color{8, 12, 22, 250});
            DrawRectangleLines(110, 211, 740, 125, GOLD);
            DrawText(capturePad ? "Pressione o botao do controle" : "Pressione a nova tecla", 170, 238, 28, GOLD);
            DrawText("Esc, Botao Direito ou Voltar cancela. Teclas repetidas sao trocadas.", 150, 290, 16, WHITE);
        }
        EndMode2D();
    }

private:
    std::filesystem::path path;
    bool fighting;
    int tab = 0, selected = 0, player = 0, page = 0, scroll = 0, capture = -1;
    bool capturePad = false, previousDown = false;
    Vector2 lastMouse{0.f, 0.f};
    int repeatDirX = 0, repeatDirY = 0;
    float repeatTimerX = 0.f, repeatTimerY = 0.f;

    static float DesktopStartY(int rowCount) { return rowCount > 8 ? 142.f : 150.f; }
    static float DesktopPitch(int rowCount) { return rowCount > 8 ? 37.f : 40.f; }
    static float DesktopRowHeight(int rowCount) { return rowCount > 8 ? 32.f : 34.f; }

    static int StepRepeat(int heldDir, int& lastDir, float& timer, float dt) {
        if (heldDir == 0) {
            lastDir = 0;
            timer = 0.f;
            return 0;
        }
        if (heldDir != lastDir) {
            lastDir = heldDir;
            timer = 0.28f;
            return heldDir;
        }
        timer -= dt;
        if (timer <= 0.f) {
            timer = 0.085f;
            return heldDir;
        }
        return 0;
    }

    bool ReadOnly(int row) const {
        return (Mobile && tab == 0 && (row == 0 || row == 3)) ||
               (Mobile && tab == 4 && row == 0) ||
               (!Mobile && tab == 4 && row == 5) ||
               (Mobile && tab == 3 && row == 2 && !fighting);
    }

    static const char* On(bool value) { return value ? "Ligado" : "Desligado"; }
    static std::string Percent(float n) { return std::to_string(static_cast<int>(std::round(n * 100))) + "%"; }

    static std::string KeyName(int key) {
        if (key >= 33 && key < 127) return std::string(1, static_cast<char>(key));
        switch (key) {
        case KEY_SPACE: return "Espaco";
        case KEY_LEFT: return "Esquerda";
        case KEY_RIGHT: return "Direita";
        case KEY_UP: return "Cima";
        case KEY_DOWN: return "Baixo";
        case KEY_ENTER: return "Enter";
        case KEY_TAB: return "Tab";
        case KEY_BACKSPACE: return "Backspace";
        case KEY_LEFT_SHIFT: return "Shift Esq";
        case KEY_RIGHT_SHIFT: return "Shift Dir";
        case KEY_LEFT_CONTROL: return "Ctrl Esq";
        case KEY_RIGHT_CONTROL: return "Ctrl Dir";
        case KEY_LEFT_ALT: return "Alt Esq";
        case KEY_RIGHT_ALT: return "Alt Dir";
        case KEY_KP_0: return "Num 0";
        case KEY_KP_1: return "Num 1";
        case KEY_KP_2: return "Num 2";
        case KEY_KP_3: return "Num 3";
        case KEY_KP_4: return "Num 4";
        case KEY_KP_5: return "Num 5";
        case KEY_KP_6: return "Num 6";
        case KEY_KP_7: return "Num 7";
        case KEY_KP_8: return "Num 8";
        case KEY_KP_9: return "Num 9";
        default: return "Tecla " + std::to_string(key);
        }
    }

    static std::string PadButtonName(int button) {
        switch (button) {
        case GAMEPAD_BUTTON_RIGHT_FACE_DOWN: return "A / Cruz";
        case GAMEPAD_BUTTON_RIGHT_FACE_RIGHT: return "B / Bolinha";
        case GAMEPAD_BUTTON_RIGHT_FACE_LEFT: return "X / Quadrado";
        case GAMEPAD_BUTTON_RIGHT_FACE_UP: return "Y / Triangulo";
        case GAMEPAD_BUTTON_LEFT_TRIGGER_1: return "LB / L1";
        case GAMEPAD_BUTTON_LEFT_TRIGGER_2: return "LT / L2";
        case GAMEPAD_BUTTON_RIGHT_TRIGGER_1: return "RB / R1";
        case GAMEPAD_BUTTON_RIGHT_TRIGGER_2: return "RT / R2";
        case GAMEPAD_BUTTON_LEFT_THUMB: return "L3";
        case GAMEPAD_BUTTON_RIGHT_THUMB: return "R3";
        case GAMEPAD_BUTTON_MIDDLE_RIGHT: return "Start";
        case GAMEPAD_BUTTON_MIDDLE_LEFT: return "Select";
        default: return "Botao " + std::to_string(button);
        }
    }

    static void Box(Rectangle r, const char* text, bool active = false) {
        DrawRectangleRounded(r, .14f, 4, active ? Color{68, 48, 108, 255} : Color{32, 38, 58, 255});
        DrawRectangleLinesEx(r, active ? 1.5f : 1.0f, active ? GOLD : Color{97, 128, 165, 255});
        int font = std::min(17, static_cast<int>((r.width - 10) / std::max(1, static_cast<int>(std::string(text).size())) * 1.7f));
        font = std::max(10, font);
        while (font > 10 && MeasureText(text, font) > static_cast<int>(r.width - 8)) font--;
        DrawText(text, static_cast<int>(r.x + (r.width - MeasureText(text, font)) / 2),
                 static_cast<int>(r.y + (r.height - font) / 2), font, active ? GOLD : RAYWHITE);
    }

    std::vector<std::pair<std::string, std::string>> Rows() const {
        if (tab == 0) {
            if (Mobile)
                return {{"Orientacao", "Paisagem"},
                        {"Limite de quadros", std::to_string(value.fps) + " FPS"},
                        {"Escala inteira de pixels", On(value.integerScale)},
                        {"Pausar ao sair do app", "Sempre"},
                        {"Mostrar FPS", On(value.showFps)}};
            const char* modes[] = {"Janela", "Sem bordas", "Tela cheia"};
            const char* sizes[] = {"1280 x 720", "1600 x 900", "1920 x 1080", "2560 x 1440"};
            return {{"Modo de tela", modes[value.windowMode]},
                    {"Resolucao de janela", sizes[value.resolution]},
                    {"Sincronizacao vertical", On(value.vsync)},
                    {"Limite de quadros", std::to_string(value.fps) + " FPS"},
                    {"Escala inteira de pixels", On(value.integerScale)},
                    {"Pausa ao perder foco", On(value.autoPause)},
                    {"Mostrar FPS", On(value.showFps)}};
        }
        if (tab == 1) {
            const int sc = RenderScale();
            const std::string resLabel = std::to_string(sc) + "x (" + std::to_string(640 * sc) + "x" + std::to_string(360 * sc) + ")";
            return {{"Qualidade grafica", QualityName(value.quality)},
                    {"Resolucao interna", resLabel},
                    {"Iluminacao e sombras", On(value.lighting)},
                    {"Rastros e impactos", On(value.trails)},
                    {"Pos-processamento", On(value.postFx)},
                    {"Efeitos de ambiente", On(value.particles)},
                    {"Filtro de imagem", value.smoothFilter ? "Suave HD" : "Pixel Nitido"},
                    {"Tremor de camera", On(value.shake)},
                    {"Brilho", Percent(value.brightness)}};
        }
        if (tab == 2) {
            std::vector<std::pair<std::string, std::string>> rows = {{"Volume geral", Percent(value.master)}};
            if (musicAvailable) rows.push_back({"Musica e ambiente", Percent(value.music)});
            rows.push_back({"Efeitos de combate", Percent(value.effects)});
            if (voicesAvailable) rows.push_back({"Vozes", Percent(value.voice)});
            return rows;
        }
        if (tab == 4) {
            return {{"Controles na tela", Mobile ? "Sempre visiveis" : On(value.touch)},
                    {"Modo canhoto", On(value.leftHanded)},
                    {"Tamanho dos botoes", Percent(value.touchSize)},
                    {"Opacidade", Percent(value.touchOpacity)},
                    {"Margem lateral", Percent(value.touchInset)},
                    {"Vibracao", Mobile ? On(value.vibration) : "So no Android"}};
        }
        std::vector<std::pair<std::string, std::string>> rows = {
            {"Jogador", player ? "P2" : "P1"},
            {"Zona morta do analogico", Percent(value.deadzone)},
            {Mobile ? "Pagina do controle" : "Pagina",
             fighting ? (Mobile ? (page ? "2 / 2" : "1 / 2")
                                : (page < 2 ? "Teclado " + std::to_string(page + 1) : "Controle " + std::to_string(page - 1)))
                      : (Mobile ? "Controle externo" : (page ? "Controle" : "Teclado"))}};
        const char* fight[] = {"Esquerda", "Direita", "Cima / pulo", "Baixo", "Golpe leve",
                               "Golpe forte", "Especial", "Defesa", "Agarrar", "Super"};
        const char* pad[] = {"Golpe leve", "Golpe forte", "Especial", "Defesa", "Agarrar", "Super"};
        const char* night[] = {"Esquerda", "Direita", "Descer", "Pular", "Atacar"};
        if (Mobile || (!fighting && page) || (fighting && page >= 2)) {
            int first = fighting ? (Mobile ? page : page - 2) * 3 : 8;
            int count = fighting ? 3 : 2;
            for (int i = 0; i < count; i++)
                rows.push_back({std::string("Controle: ") + (fighting ? pad[first + i] : (i ? "Atacar" : "Pular")),
                                PadButtonName(value.buttons[first + i])});
        } else {
            int first = fighting ? page * 5 : 0;
            for (int i = first; i < first + 5; i++)
                rows.push_back({std::string("Tecla: ") + (fighting ? fight[i] : night[i]), KeyName(Key(player, i))});
        }
        return rows;
    }

    void Edit(int row, int dir) {
        auto bump = [&](float& v, float step, float lo = 0, float hi = 1) { v = std::clamp(v + step * dir, lo, hi); };
        auto cycle = [&](int& v, int count) { v = (v + dir + count) % count; };
        auto cap = [&]() {
            const int pc[] = {30, 60, 90, 120, 144, 165, 240};
            const int phone[] = {30, 60, 90, 120};
            const int* p = Mobile ? phone : pc;
            int n = Mobile ? 4 : 7, index = 0;
            while (index < n - 1 && p[index] != value.fps) index++;
            index = (index + dir + n) % n;
            value.fps = p[index];
        };
        if (tab == 0) {
            if (Mobile) {
                if (row == 1) cap();
                if (row == 2) value.integerScale = !value.integerScale;
                if (row == 4) value.showFps = !value.showFps;
            } else {
                switch (row) {
                case 0: cycle(value.windowMode, 3); break;
                case 1: cycle(value.resolution, 4); break;
                case 2: value.vsync = !value.vsync; break;
                case 3: cap(); break;
                case 4: value.integerScale = !value.integerScale; break;
                case 5: value.autoPause = !value.autoPause; break;
                case 6: value.showFps = !value.showFps; break;
                }
            }
        }
        if (tab == 1) {
            switch (row) {
            case 0:
            case 1: ApplyQualityPreset((value.quality + dir + QualityCount) % QualityCount); break;
            case 2: value.lighting = !value.lighting; break;
            case 3: value.trails = !value.trails; break;
            case 4: value.postFx = !value.postFx; break;
            case 5: value.particles = !value.particles; break;
            case 6: value.smoothFilter = !value.smoothFilter; break;
            case 7: value.shake = !value.shake; break;
            case 8: bump(value.brightness, .05f, .65f, 1.3f); break;
            }
        }
        if (tab == 2) {
            std::vector<float*> vols = {&value.master};
            if (musicAvailable) vols.push_back(&value.music);
            vols.push_back(&value.effects);
            if (voicesAvailable) vols.push_back(&value.voice);
            bump(*vols[row], .05f);
        }
        if (tab == 3) {
            if (row == 0) player = 1 - player;
            else if (row == 1) bump(value.deadzone, .025f, .05f, .6f);
            else if (row == 2) page = (page + 1) % (fighting ? (Mobile ? 2 : 4) : (Mobile ? 1 : 2));
            else {
                capturePad = Mobile || (!fighting && page) || (fighting && page >= 2);
                capture = (capturePad ? (fighting ? (Mobile ? page : page - 2) * 3 : 8) : (fighting ? page * 5 : 0)) + row - 3;
                status = "Aguardando comando";
            }
        }
        if (tab == 4) {
            switch (row) {
            case 0: if (!Mobile) value.touch = !value.touch; break;
            case 1: value.leftHanded = !value.leftHanded; break;
            case 2: bump(value.touchSize, .05f, .75f, 1.35f); break;
            case 3: bump(value.touchOpacity, .05f, .15f, .95f); break;
            case 4: bump(value.touchInset, .005f, 0, .065f); break;
            case 5: value.vibration = !value.vibration; break;
            }
        }
    }
};
} // namespace SLTPrefs
