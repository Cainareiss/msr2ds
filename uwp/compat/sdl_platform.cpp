// SPDX-License-Identifier: GPL-3.0-or-later
#include "SDL3/SDL.h"
#include "posix.h"
#include <windows.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Storage.h>
#include <chrono>
#include <thread>
#include <mutex>
#include <vector>
#include <deque>
#include <string>
#include <cstring>
#include <cstdio>
namespace {
thread_local std::string error;
std::mutex event_lock;
std::vector<std::pair<SDL_EventFilter, void *>> watchers;
std::deque<SDL_Event> events;
}
// Shared with the XAudio2 implementation. Never report unsupported UI as success.
extern "C" void msr_sdl_error(const char *text) { error = text ? text : ""; }
extern "C" void msr_sdl_audio_shutdown(void);
extern "C" {
const char *SDL_GetError(void) { return error.c_str(); }
Uint64 SDL_GetPerformanceCounter(void) { LARGE_INTEGER v; QueryPerformanceCounter(&v); return Uint64(v.QuadPart); }
Uint64 SDL_GetPerformanceFrequency(void) { LARGE_INTEGER v; QueryPerformanceFrequency(&v); return Uint64(v.QuadPart); }
Uint64 SDL_GetTicksNS(void) { return Uint64(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()); }
Uint64 SDL_GetTicks(void) { return SDL_GetTicksNS() / 1000000; }
void SDL_Delay(Uint32 ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
const char *SDL_GetBasePath(void) {
    static const std::string path = [] {
        try {
            // RuntimeSession uses a worker thread, so initialize its WinRT apartment.
            try { winrt::init_apartment(winrt::apartment_type::multi_threaded); }
            catch (const winrt::hresult_error &e) { if (e.code() != RPC_E_CHANGED_MODE) throw; }
            auto p = winrt::to_string(winrt::Windows::ApplicationModel::Package::Current().InstalledLocation().Path());
            p += '\\'; return p;
        } catch (...) { return std::string{}; }
    }();
    return path.empty() ? nullptr : path.c_str();
}
const char *SDL_GetKeyName(SDL_Keycode key) {
    static thread_local char name[24];
    if (key >= 32 && key < 127) { name[0] = char(key >= 'a' && key <= 'z' ? key - 32 : key); name[1] = 0; return name; }
    switch (key) {
    case SDLK_RETURN: case SDLK_KP_ENTER: return "Enter"; case SDLK_ESCAPE: return "Escape";
    case SDLK_TAB: return "Tab"; case SDLK_BACKSPACE: return "Backspace"; case SDLK_DELETE: return "Delete";
    case SDLK_LEFT: return "Left"; case SDLK_RIGHT: return "Right"; case SDLK_UP: return "Up"; case SDLK_DOWN: return "Down";
    case SDLK_LSHIFT: return "Left Shift"; case SDLK_RSHIFT: return "Right Shift";
    case SDLK_LCTRL: return "Left Ctrl"; case SDLK_RCTRL: return "Right Ctrl";
    case SDLK_LALT: return "Left Alt"; case SDLK_RALT: return "Right Alt";
    }
    if (key >= SDLK_F1 && key <= SDLK_F12) { std::snprintf(name, sizeof name, "F%u", key - SDLK_F1 + 1); return name; }
    std::snprintf(name, sizeof name, "Key %u", key); return name;
}
bool SDL_SetHint(const char *name, const char *value) {
    if (!name) return false;
    if (!std::strcmp(name, SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES)) return true;
    if (!std::strcmp(name, SDL_HINT_AUDIO_DRIVER)) return !value || !*value || !std::strcmp(value, "xaudio2");
    error = "Hint is not supported by the UWP runtime platform"; return false;
}
int SDL_setenv_unsafe(const char *key, const char *value, int overwrite) { return setenv(key, value, overwrite); }
bool SDL_AddEventWatch(SDL_EventFilter filter, void *data) {
    if (!filter) return false;
    std::lock_guard<std::mutex> guard(event_lock); watchers.emplace_back(filter, data); return true;
}
bool SDL_PushEvent(SDL_Event *event) {
    if (!event) return false;
    if (event->type == SDL_EVENT_TEXT_INPUT) { error = "Text input belongs to the UWP host"; return false; }
    std::vector<std::pair<SDL_EventFilter, void *>> copy;
    { std::lock_guard<std::mutex> guard(event_lock); if (events.size() >= 256) return false; events.push_back(*event); copy = watchers; }
    for (const auto &watch : copy) watch.first(watch.second, event);
    return true;
}
bool SDL_PollEvent(SDL_Event *event) {
    std::lock_guard<std::mutex> guard(event_lock);
    if (events.empty()) return false;
    if (event) { *event = events.front(); events.pop_front(); } return true;
}
bool SDL_StartTextInput(SDL_Window *) { error = "Text input belongs to the UWP host"; return false; }
bool SDL_StopTextInput(SDL_Window *) { return true; }
bool SDL_TextInputActive(SDL_Window *) { return false; }
const char *SDL_GetGamepadPathForID(SDL_JoystickID) { return nullptr; }
bool SDL_ShowSimpleMessageBox(Uint32, const char *title, const char *message, SDL_Window *) {
    std::fprintf(stderr, "%s: %s\n", title ? title : "UWP runtime", message ? message : "");
    if (message) OutputDebugStringA(message);
    error = "Messages are reported through the UWP host and runtime log"; return false;
}
bool SDL_InitSubSystem(Uint32 flags) { if ((flags & ~SDL_INIT_AUDIO) != 0) { error = "Unsupported SDL subsystem"; return false; } return true; }
void SDL_QuitSubSystem(Uint32 flags) { if (flags & SDL_INIT_AUDIO) msr_sdl_audio_shutdown(); }
void SDL_Quit(void) { msr_sdl_audio_shutdown(); }
}
