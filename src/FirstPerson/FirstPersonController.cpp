// GPL-3.0-or-later. Native SDL3 gamepad input for menus, movies and the battlescape.
#include "FirstPersonController.h"
#include "FirstPersonMode.h"
#include "ControllerKeyboardState.h"
#include "FirstPersonApi.h"
#include "../Engine/Action.h"
#include "../Engine/Game.h"
#include "../Engine/Logger.h"
#include "../Engine/Options.h"
#include "../Engine/Screen.h"
#include "../Interface/TextEdit.h"
#include "../Battlescape/BattlescapeState.h"
#include "../Menu/StartState.h"
#include "../Engine/Input.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace OpenXcom
{
namespace FirstPerson
{
bool deckProfile()
{
    static const bool onDeck = [] {
        const char *launcher = std::getenv("OXC3D_DECK_PROFILE");
        const char *steam = std::getenv("SteamDeck");
        return (launcher && *launcher == '1') || (steam && *steam == '1');
    }();
    return Options::fpsController && (Options::fpsControllerProfile == 2 ||
        (Options::fpsControllerProfile == 0 && onDeck));
}

namespace
{
// SDL3 instance IDs stay valid when another device is disconnected. Open only
// the selected pad and enumerate devices only when no pad is in use.
struct Controller
{
    SDL_Gamepad *pad = nullptr;
    bool attempted = false, initialized = false;
    bool gyroRequested = false, gyroReady = false;
    bool background = false, videoInterrupted = false;
    Uint64 nextScan = 0;
    SDL_Time lastSample = 0;

    void connect()
    {
        int count = 0;
        SDL_JoystickID *devices = SDL_GetGamepads(&count);
        if (!devices) return;
        // Prefer Steam Input when the Deck also exposes the underlying hardware.
        const bool preferSteam = deckProfile() && count > 1;
        for (int pass = preferSteam ? 0 : 1; pass < 2 && !pad; ++pass)
        for (int i = 0; i < count && !pad; ++i)
        {
            if (pass == 0)
            {
                const char *name = SDL_GetGamepadNameForID(devices[i]);
                if (!name || (!std::strstr(name, "Steam Virtual") && !std::strstr(name, "Xbox 360"))) continue;
            }
            pad = SDL_OpenGamepad(devices[i]);
        }
        SDL_free(devices);
        if (pad)
        {
            const char *name = SDL_GetGamepadName(pad);
            Log(LOG_INFO) << "Controller connected: " << (name ? name : "Gamepad")
                          << (deckProfile() ? " (Steam Deck layout)" : " (Gamepad layout)");
        }
    }

    /// Convert SDL's pitch and yaw rates from radians to degrees per second.
    void motion(double *degrees)
    {
        if (gyroRequested != Options::fpsControllerGyro)
        {
            gyroRequested = Options::fpsControllerGyro;
            gyroReady = SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_GYRO, gyroRequested) && gyroRequested;
            if (gyroRequested && !gyroReady)
            {
                Log(LOG_INFO) << "Controller gyro unavailable. Use Steam Input gyro as mouse on a virtual gamepad.";
            }
        }
        float rate[3] = {};
        if (!gyroReady || !SDL_GetGamepadSensorData(pad, SDL_SENSOR_GYRO, rate, 3)) return;
        const double sensitivity = 57.29578 * std::clamp(Options::fpsControllerGyroSpeed, 1, 20) / 5.0;
        for (int i = 0; i < 2; ++i)
        {
            const float value = rate[1-i];
            if (std::isfinite(value) && std::abs(value) > 0.015f) degrees[i] = -value * sensitivity;
        }
    }

    /// SDL updates the gamepad during the normal event pump.
    bool read(PadSample &sample, Uint64 ticks)
    {
        if (!attempted)
        {
            attempted = true;
            initialized = SDL_InitSubSystem(SDL_INIT_GAMEPAD);
            if (!initialized) { Log(LOG_WARNING) << "Could not initialize gamepads: " << SDL_GetError(); }
        }
        if (!initialized) return false;
        if (pad && !SDL_GamepadConnected(pad))
        {
            // Report one neutral transition even if a replacement is already present.
            SDL_CloseGamepad(pad);
            pad = nullptr;
            nextScan = 0;
            gyroReady = gyroRequested = false;
            return false;
        }
        if (!pad && ticks >= nextScan)
        {
            nextScan = ticks + 1000;
            connect();
        }
        if (!pad) return false;

        // SteamOS can freeze a focused game without sending SDL lifecycle
        // events. Wall time includes sleep even when the frame clock stops.
        // Treat the gap like a disconnect so a held trigger cannot fire on wake.
        SDL_Time now;
        if (SDL_GetCurrentTime(&now))
        {
            const bool interrupted = lastSample && now - lastSample > 2 * SDL_NS_PER_SECOND;
            lastSample = now;
            if (interrupted) return false;
        }

        // The first fifteen standard buttons are in PadButton order. Triggers
        // are axes, even on gamepads that expose additional digital buttons.
        static_assert(PadRight == int(SDL_GAMEPAD_BUTTON_DPAD_RIGHT));
        for (int i = PadA; i <= PadRight; ++i)
            sample.buttons[i] = SDL_GetGamepadButton(pad, static_cast<SDL_GamepadButton>(i));
        sample.buttons[PadLT] = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 12000;
        sample.buttons[PadRT] = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 12000;
        for (int i = 0; i < 4; ++i)
            sample.axes[i] = std::clamp(SDL_GetGamepadAxis(pad, static_cast<SDL_GamepadAxis>(i)) / 32767.0, -1.0, 1.0);
        const double deadzone = std::clamp(Options::fpsControllerDeadzone, 5, 40) / 100.0;
        for (int i = 0; i < 4; i += 2)
            controllerDeadzone(sample.axes[i], sample.axes[i + 1], deadzone);
        return true;
    }
} controller;

PadSample previous;
std::array<double, 4> analog{};
std::array<double, 2> rotation{};
std::array<bool, PadButtonCount> heldButtons{};
State *owner = nullptr;
bool armed = false, captured = false, usingPad = false;
Uint64 lastTick = 0;
double pointerRemainderX = 0, pointerRemainderY = 0, wheelRemainder = 0;

bool focusedWindow(Game *game)
{
    SDL_Window *window = game->getScreen()->getWindow();
    return !controller.background && window && SDL_GetKeyboardFocus() == window &&
        !(SDL_GetWindowFlags(window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN));
}

void resetInput()
{
    rotation.fill(0); analog.fill(0); heldButtons.fill(false);
    previous = PadSample{};
    owner = nullptr;
    armed = usingPad = false;
    lastTick = 0;
    pointerRemainderX = pointerRemainderY = wheelRemainder = 0;
}

/// Tap events are delivered synchronously to one screen. A popup opening on the down event
/// cannot inherit the up event, nor can a held trigger fire again behind a menu.
void tap(Game *game, State *state, SDL_Keycode key, int button = 0)
{
    if (!game->isState(state) || (!button && key == SDLK_UNKNOWN)) return;
    SDL_Event event = {};
    if (button)
    {
        event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        event.button.button = (Uint8)button;
        event.button.down = true;
        SDL_GetMouseState(&event.button.x, &event.button.y);
    }
    else
    {
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.down = true;
        event.key.key = key;
        event.key.scancode = SDL_GetScancodeFromKey(key, nullptr);
    }
    game->dispatchControllerEvent(event);
    if (!game->isState(state)) return;
    event.type = button ? SDL_EVENT_MOUSE_BUTTON_UP : SDL_EVENT_KEY_UP;
    if (button) event.button.down = false;
    else event.key.down = false;
    game->dispatchControllerEvent(event);
}
}

bool PadSample::neutral() const
{
    return std::none_of(buttons.begin(), buttons.end(), [](bool down) { return down; }) &&
        std::none_of(axes.begin(), axes.end(), [](double axis) { return axis != 0; });
}

// Movie playback runs outside Game::run. Ignore stick drift and require a
// fresh press so that a held trigger cannot skip two screens.
bool controllerVideoSkip(Game *game, bool &ready)
{
    PadSample pad;
    if (!Options::fpsController || !game || !game->getMod() || !hasOptionsTab(game->getMod()) ||
        !focusedWindow(game) || !controller.read(pad, SDL_GetTicks()))
    {
        ready = false;
        return false;
    }
    const bool down = pad.buttons[PadStart] || pad.buttons[PadA] || pad.buttons[PadB] ||
        pad.buttons[PadLT] || pad.buttons[PadRT];
    const bool skip = ready && !controller.videoInterrupted && down;
    controller.videoInterrupted = false;
    ready = !down;
    armed = false;
    owner = nullptr;
    return skip;
}

double controllerGyro(int axis)
{
    return axis >= 0 && axis < 2 ? rotation[axis] : 0;
}

void controllerDeadzone(double &x, double &y, double deadzone)
{
    const double length = std::sqrt(x * x + y * y);
    if (length <= deadzone) { x = y = 0; return; }
    const double scale = (std::min(length, 1.0) - deadzone) / ((1.0 - deadzone) * length);
    x *= scale; y *= scale;
}

double controllerAxis(int axis)
{
    return axis >= 0 && axis < 4 ? analog[axis] : 0;
}

bool controllerButton(int button)
{
    return button >= 0 && button < PadButtonCount && heldButtons[button];
}

void closeControllers()
{
    resetInput();
    if (controller.pad) SDL_CloseGamepad(controller.pad);
    if (controller.initialized) SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    controller = Controller{};
}

void controllerPhysicalEvent(const SDL_Event &event, State *state)
{
    bool deviceChanged = false;
    switch (event.type)
    {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        usingPad = false;
        return;
    case SDL_EVENT_GAMEPAD_ADDED:
        controller.nextScan = 0;
        return;
    case SDL_EVENT_GAMEPAD_REMOVED:
    case SDL_EVENT_GAMEPAD_REMAPPED:
        if (!controller.pad || event.gdevice.which != SDL_GetGamepadID(controller.pad)) return;
        deviceChanged = true;
        break;
    case SDL_EVENT_WILL_ENTER_BACKGROUND:
    case SDL_EVENT_DID_ENTER_BACKGROUND:
    case SDL_EVENT_WILL_ENTER_FOREGROUND:
    case SDL_EVENT_DID_ENTER_FOREGROUND:
        // A suspended app may retain SDL keyboard focus until after it resumes.
        controller.background = event.type != SDL_EVENT_DID_ENTER_FOREGROUND;
        controller.nextScan = 0;
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WINDOW_MINIMIZED:
    case SDL_EVENT_WINDOW_HIDDEN:
        break;
    default:
        return;
    }
    // Pausing may stop frames entirely. Even a loss and recovery in one
    // event batch must cancel held controls before any release is dispatched.
    resetInput();
    controller.videoInterrupted = true;
    auto *mode = FirstPersonMode::controllerMode(dynamic_cast<BattlescapeState*>(state));
    if (mode && (!deviceChanged || !mode->desktopWheel())) mode->resetDeck();
}

void controllerFrame(Game *game, State *state)
{
    rotation.fill(0); analog.fill(0); heldButtons.fill(false);
    auto *battle = dynamic_cast<BattlescapeState*>(state);
    auto *mode = FirstPersonMode::controllerMode(battle);
    const bool deck = deckProfile();
    const Uint64 now = SDL_GetTicks();
    const double elapsed = lastTick ? std::min((now - lastTick) / 1000.0, 0.05) : 0;
    lastTick = now;
    PadSample sample;
    const bool focused = focusedWindow(game);
    // (not on the loading screen: its thread is making the game's mod while this frame runs)
    if (!Options::fpsController || dynamic_cast<StartState*>(state) || !game->getMod() || !hasOptionsTab(game->getMod()) || !focused || !controller.read(sample, now))
    {
        // A desktop wheel also works with no controller connected. Losing
        // focus still clears every held button and pending command.
        if (mode && (!focused || !mode->desktopWheel())) mode->resetDeck();
        resetInput();
        return;
    }
    if (mode && mode->desktopWheel()) { armed = false; previous = sample; return; }
    const bool capture = state->wantsMouseCapture();
    static bool deckWasActive = false;
    if (owner != state || captured != capture || deckWasActive != deck)
    {
        if (mode) mode->resetDeck();
        deckWasActive = deck;
        owner = state; captured = capture; armed = false;
        pointerRemainderX = pointerRemainderY = wheelRemainder = 0;
    }
    // Require a neutral pad after focus changes, hotplug and menus: no stuck walking, clicks
    // on a newly opened dialog, or shots on reconnecting with the trigger still squeezed.
    if (!armed)
    {
        armed = sample.neutral(); previous = sample; return;
    }
    if (!sample.neutral()) usingPad = true;
    if (auto keyboard = dynamic_cast<ControllerKeyboardState*>(state))
    {
        keyboard->controller(sample, previous, now);
        previous = sample; return;
    }
    // The Deck and touch desktops can provide their own keyboard through SDL text input.
    if (usingPad)
    {
        if (auto text = state->getFocusedTextEdit(); text && !SDL_HasScreenKeyboardSupport())
        {
            text->setFocus(false);
            game->pushState(new ControllerKeyboardState(state, text));
            previous = sample; return;
        }
    }
    auto pressed = [&](int b) { return sample.buttons[b] && !previous.buttons[b]; };
    if (deck && mode && mode->deckInput(sample, previous, now, usingPad))
    {
        // Never leak the confirm gesture into a shot or the next popup.
        previous = sample;
        return;
    }
    if (battle) heldButtons = sample.buttons;
    if (capture && sample.buttons[PadLT]) controller.motion(rotation.data());
    const bool deckMap = deck && mode && !mode->isActive();
    if (capture || (deckMap && mode->deckFreeCamera())) analog = sample.axes;
    else
    {
        // Logical-screen speed is independent of Display resolution and Retina scaling.
        const double speed = 45.0 * std::clamp(Options::fpsControllerPointerSpeed, 1, 20);
        // On the Deck map the left stick already steps floors and headings.
        // Send the right stick through the same pointer path as menu input.
        const int pointerAxis = deckMap ? 2 : 0;
        double x = sample.axes[pointerAxis], y = sample.axes[pointerAxis + 1];
        if (!battle)
        {
            x += 0.3 * (int(sample.buttons[PadRight]) - int(sample.buttons[PadLeft]));
            y += 0.3 * (int(sample.buttons[PadDown]) - int(sample.buttons[PadUp]));
        }
        pointerRemainderX += x * speed * elapsed * game->getScreen()->getXScale();
        pointerRemainderY += y * speed * elapsed * game->getScreen()->getYScale();
        const int dx = (int)pointerRemainderX, dy = (int)pointerRemainderY;
        pointerRemainderX -= dx; pointerRemainderY -= dy;
        if (dx || dy)
        {
            SDL_Window *window = game->getScreen()->getWindow();
            int width, height;
            if (SDL_GetWindowSize(window, &width, &height) && width > 0 && height > 0)
            {
                float px, py;
                SDL_GetMouseState(&px, &py);
                SDL_WarpMouseInWindow(window, std::clamp(px + dx, 0.f, float(width - 1)),
                    std::clamp(py + dy, 0.f, float(height - 1)));
            }
        }
        if (!deckMap) wheelRemainder += sample.axes[3] * 9 * elapsed;
        if (std::abs(wheelRemainder) >= 1)
        {
            tap(game, state, 0, wheelRemainder > 0 ? SDL_BUTTON_WHEELDOWN : SDL_BUTTON_WHEELUP);
            wheelRemainder -= wheelRemainder > 0 ? 1 : -1;
        }
    }
    if (deck && mode && pressed(PadStart)) mode->toggleView();
    else if (pressed(PadStart) || (deck && pressed(PadBack))) tap(game, state, SDLK_ESCAPE);
    else if (pressed(PadBack) && battle) tap(game, state, Options::keyBattleFirstPerson);
    else if (pressed(PadR3) && battle) tap(game, state, Options::keyFpsMouseMode);
    else if (pressed(PadY) && battle) tap(game, state, Options::keyBattleInventory);
    else if (pressed(PadX) && capture) tap(game, state, Options::keyBattleReload);
    else if (deck && mode && !mode->isActive() && pressed(PadX)) tap(game, state, Options::keyBattleKneel);
    else if (pressed(PadB)) tap(game, state, capture ? Options::keyBattleKneel : SDLK_ESCAPE);
    else if (pressed(PadL3) && capture) tap(game, state, Options::keyFpsJump);
    else if (pressed(PadLB) && battle) battle->btnPrevSoldierClick(nullptr); // OXCE leaves its keyboard binding empty by default.
    else if (pressed(PadRB) && battle) tap(game, state, Options::keyBattleNextUnit);
    else if (pressed(PadUp) && battle) tap(game, state, capture ? Options::keyFpsUp : Options::keyBattleLevelUp);
    else if (pressed(PadDown) && battle) tap(game, state, capture ? Options::keyFpsDown : Options::keyBattleLevelDown);
    else if (pressed(PadLeft) && capture) tap(game, state, Options::keyBattleUseLeftHand);
    else if (pressed(PadRight) && capture) tap(game, state, Options::keyBattleUseRightHand);
    else if (deck && pressed(PadA) && capture) tap(game, state, Options::keyFpsJump);
    else if (pressed(PadA) || pressed(PadRT)) tap(game, state, 0, SDL_BUTTON_LEFT);
    else if (pressed(PadLT) || (!capture && pressed(PadX))) tap(game, state, 0, SDL_BUTTON_RIGHT);
    // A button can open a popup or release the cursor during this frame.
    if (!game->isState(state) || state->wantsMouseCapture() != capture) { rotation.fill(0); analog.fill(0); heldButtons.fill(false); }
    previous = sample;
}
}
}
