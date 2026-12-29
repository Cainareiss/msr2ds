// SPDX-License-Identifier: GPL-3.0-or-later
// Source-level subset for the software runtime. This is NOT an SDL binary ABI.
// UWP window/gamepad ownership stays in the host; audio uses XAudio2.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdlib.h>
#define SDLCALL __cdecl
#ifdef __cplusplus
extern "C" {
#endif
typedef uint8_t Uint8; typedef uint16_t Uint16; typedef uint32_t Uint32; typedef uint64_t Uint64;
typedef int16_t Sint16; typedef int32_t Sint32; typedef int64_t Sint64;
typedef uint32_t SDL_Keycode; typedef uint16_t SDL_Keymod; typedef uint32_t SDL_JoystickID;
typedef int64_t SDL_FingerID; typedef uint32_t SDL_MouseButtonFlags;
typedef struct SDL_Window SDL_Window;
typedef enum { SDL_GAMEPAD_TYPE_UNKNOWN, SDL_GAMEPAD_TYPE_STANDARD, SDL_GAMEPAD_TYPE_XBOX360,
    SDL_GAMEPAD_TYPE_XBOXONE, SDL_GAMEPAD_TYPE_PS3, SDL_GAMEPAD_TYPE_PS4, SDL_GAMEPAD_TYPE_PS5,
    SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO, SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT,
    SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT, SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR } SDL_GamepadType;
typedef enum { SDL_GAMEPAD_BUTTON_INVALID=-1, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST,
    SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_GUIDE,
    SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK,
    SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_DPAD_UP,
    SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
    SDL_GAMEPAD_BUTTON_MISC1, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, SDL_GAMEPAD_BUTTON_LEFT_PADDLE1,
    SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2, SDL_GAMEPAD_BUTTON_LEFT_PADDLE2, SDL_GAMEPAD_BUTTON_TOUCHPAD,
    SDL_GAMEPAD_BUTTON_MISC2, SDL_GAMEPAD_BUTTON_MISC3, SDL_GAMEPAD_BUTTON_MISC4, SDL_GAMEPAD_BUTTON_MISC5,
    SDL_GAMEPAD_BUTTON_MISC6, SDL_GAMEPAD_BUTTON_COUNT } SDL_GamepadButton;
enum { SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, SDL_GAMEPAD_AXIS_RIGHTX,
    SDL_GAMEPAD_AXIS_RIGHTY, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, SDL_GAMEPAD_AXIS_COUNT };
#define SDLK_0 48u
#define SDLK_1 49u
#define SDLK_2 50u
#define SDLK_3 51u
#define SDLK_4 52u
#define SDLK_9 57u
#define SDLK_A 97u
#define SDLK_C 99u
#define SDLK_D 100u
#define SDLK_E 101u
#define SDLK_F 102u
#define SDLK_Q 113u
#define SDLK_R 114u
#define SDLK_S 115u
#define SDLK_V 118u
#define SDLK_W 119u
#define SDLK_Z 122u
#define SDLK_SPACE 32u
#define SDLK_RETURN 13u
#define SDLK_ESCAPE 27u
#define SDLK_BACKSPACE 8u
#define SDLK_TAB 9u
#define SDLK_DELETE 127u
#define MSR_SDL_SCAN(n) (0x40000000u | (n))
#define SDLK_F1 MSR_SDL_SCAN(58)
#define SDLK_F11 MSR_SDL_SCAN(68)
#define SDLK_F12 MSR_SDL_SCAN(69)
#define SDLK_INSERT MSR_SDL_SCAN(73)
#define SDLK_HOME MSR_SDL_SCAN(74)
#define SDLK_PAGEUP MSR_SDL_SCAN(75)
#define SDLK_END MSR_SDL_SCAN(77)
#define SDLK_PAGEDOWN MSR_SDL_SCAN(78)
#define SDLK_RIGHT MSR_SDL_SCAN(79)
#define SDLK_LEFT MSR_SDL_SCAN(80)
#define SDLK_DOWN MSR_SDL_SCAN(81)
#define SDLK_UP MSR_SDL_SCAN(82)
#define SDLK_KP_ENTER MSR_SDL_SCAN(88)
#define SDLK_LCTRL MSR_SDL_SCAN(224)
#define SDLK_LSHIFT MSR_SDL_SCAN(225)
#define SDLK_LALT MSR_SDL_SCAN(226)
#define SDLK_RCTRL MSR_SDL_SCAN(228)
#define SDLK_RSHIFT MSR_SDL_SCAN(229)
#define SDLK_RALT MSR_SDL_SCAN(230)
#define SDL_KMOD_SHIFT 0x0003u
#define SDL_KMOD_CTRL 0x00c0u
#define SDL_KMOD_ALT 0x0300u
#define SDL_BUTTON_LEFT 1
#define SDL_BUTTON_MIDDLE 2
#define SDL_BUTTON_RIGHT 3
#define SDL_BUTTON_LMASK 1u
#define SDL_TOUCH_MOUSEID ((Uint32)-1)
enum { SDL_EVENT_WILL_ENTER_BACKGROUND=0x103, SDL_EVENT_KEY_DOWN=0x300, SDL_EVENT_KEY_UP,
    SDL_EVENT_TEXT_INPUT=0x303, SDL_EVENT_MOUSE_MOTION=0x400, SDL_EVENT_MOUSE_BUTTON_DOWN,
    SDL_EVENT_MOUSE_BUTTON_UP, SDL_EVENT_MOUSE_WHEEL, SDL_EVENT_GAMEPAD_AXIS_MOTION=0x650,
    SDL_EVENT_GAMEPAD_BUTTON_DOWN, SDL_EVENT_GAMEPAD_BUTTON_UP, SDL_EVENT_GAMEPAD_REMOVED=0x655,
    SDL_EVENT_FINGER_DOWN=0x700, SDL_EVENT_FINGER_UP, SDL_EVENT_FINGER_MOTION };
typedef struct { Uint32 type; Uint64 timestamp; SDL_Keycode key; SDL_Keymod mod; bool repeat, down; } SDL_KeyboardEvent;
typedef union SDL_Event {
    Uint32 type;
    SDL_KeyboardEvent key;
    struct { Uint32 type; Uint64 timestamp; Uint32 which; float x,y,xrel,yrel; Uint32 state; } motion;
    struct { Uint32 type; Uint64 timestamp; Uint32 which; float x,y; Uint8 button; bool down; } button;
    struct { Uint32 type; Uint64 timestamp; float x,y; } wheel;
    struct { Uint32 type; Uint64 timestamp; const char *text; } text;
    struct { Uint32 type; Uint64 timestamp; Uint32 which; Uint8 button; bool down; } gbutton;
    struct { Uint32 type; Uint64 timestamp; Uint32 which; Uint8 axis; Sint16 value; } gaxis;
    struct { Uint32 type; Uint64 timestamp; Sint64 touchID, fingerID; float x,y,pressure; } tfinger;
} SDL_Event;
typedef bool (SDLCALL *SDL_EventFilter)(void *, SDL_Event *);
bool SDL_AddEventWatch(SDL_EventFilter, void *);
bool SDL_PushEvent(SDL_Event *);
bool SDL_PollEvent(SDL_Event *);
bool SDL_StartTextInput(SDL_Window *);
bool SDL_StopTextInput(SDL_Window *);
bool SDL_TextInputActive(SDL_Window *);
const char *SDL_GetGamepadPathForID(SDL_JoystickID);
const char *SDL_GetKeyName(SDL_Keycode);
Uint64 SDL_GetPerformanceCounter(void);
Uint64 SDL_GetPerformanceFrequency(void);
Uint64 SDL_GetTicks(void);
Uint64 SDL_GetTicksNS(void);
void SDL_Delay(Uint32);
const char *SDL_GetBasePath(void);
const char *SDL_GetError(void);
bool SDL_SetHint(const char *, const char *);
int SDL_setenv_unsafe(const char *, const char *, int);
#define SDL_free free
#define SDL_HINT_AUDIO_DRIVER "SDL_AUDIO_DRIVER"
#define SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES "SDL_AUDIO_DEVICE_SAMPLE_FRAMES"
#define SDL_INIT_AUDIO 0x00000010u
#define SDL_MESSAGEBOX_ERROR 0x10u
bool SDL_ShowSimpleMessageBox(Uint32, const char *, const char *, SDL_Window *);
typedef Uint32 SDL_AudioDeviceID;
typedef struct SDL_AudioStream SDL_AudioStream;
typedef struct { int format, channels, freq; } SDL_AudioSpec;
typedef void (SDLCALL *SDL_AudioStreamCallback)(void *, SDL_AudioStream *, int, int);
#define SDL_AUDIO_S16 0x8010
#define SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK ((SDL_AudioDeviceID)-1)
bool SDL_InitSubSystem(Uint32);
void SDL_QuitSubSystem(Uint32);
void SDL_Quit(void);
SDL_AudioStream *SDL_OpenAudioDeviceStream(SDL_AudioDeviceID, const SDL_AudioSpec *, SDL_AudioStreamCallback, void *);
bool SDL_ResumeAudioStreamDevice(SDL_AudioStream *);
bool SDL_AudioStreamDevicePaused(SDL_AudioStream *);
bool SDL_PutAudioStreamData(SDL_AudioStream *, const void *, int);
void SDL_DestroyAudioStream(SDL_AudioStream *);
SDL_AudioDeviceID SDL_GetAudioStreamDevice(SDL_AudioStream *);
bool SDL_GetAudioDeviceFormat(SDL_AudioDeviceID, SDL_AudioSpec *, int *);
const char *SDL_GetAudioDeviceName(SDL_AudioDeviceID);
const char *SDL_GetCurrentAudioDriver(void);
#ifdef __cplusplus
}
#endif
