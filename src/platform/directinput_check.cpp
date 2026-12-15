#include "platform/directinput_check.h"

#include <SDL3/SDL.h>

#include "runtime/log.h"

#ifdef SDL_PLATFORM_WINDOWS
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif
#include <dinput.h>
#endif

namespace chaotix {

#ifdef SDL_PLATFORM_WINDOWS
namespace {

// IID_IDirectInput8W, spelled out so that no dxguid library is needed.
const GUID kIidDirectInput8W = {0xBF798031, 0x483A, 0x4DA2, {0xAA, 0x99, 0x5D, 0x64, 0xED, 0x36, 0x97, 0x00}};

BOOL CALLBACK keep_going(LPCDIDEVICEINSTANCEW, LPVOID) { return DIENUM_CONTINUE; }

// What SDL does when its DirectInput driver starts (SDL_dinputjoystick.c):
// create DirectInput and list the attached game controllers. May never return.
DWORD WINAPI enumerate(LPVOID done) {
    if (HMODULE dll = LoadLibraryExW(L"dinput8.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        using Create = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
        if (auto create = reinterpret_cast<Create>(reinterpret_cast<void*>(GetProcAddress(dll, "DirectInput8Create")))) {
            IDirectInput8W* di = nullptr;
            if (SUCCEEDED(create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, kIidDirectInput8W,
                                 reinterpret_cast<LPVOID*>(&di), nullptr)) && di) {
                di->EnumDevices(DI8DEVCLASS_GAMECTRL, keep_going, nullptr, DIEDFL_ATTACHEDONLY);
                di->Release();
            }
        }
        FreeLibrary(dll);
    }
    SetEvent(static_cast<HANDLE>(done));
    return 0;
}

}  // namespace
#endif

DirectInputCheck::DirectInputCheck() {
#ifdef SDL_PLATFORM_WINDOWS
    // Already off (SDL_JOYSTICK_DIRECTINPUT=0): nothing to wait for.
    if (!SDL_GetHintBoolean(SDL_HINT_JOYSTICK_DIRECTINPUT, true)) return;
    started_ms_ = GetTickCount64();
    done_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!done_) return;
    thread_ = CreateThread(nullptr, 0, enumerate, done_, 0, nullptr);
    if (!thread_) {
        CloseHandle(done_);
        done_ = nullptr;
    }
#endif
}

bool DirectInputCheck::finish_or_turn_off(unsigned deadline_ms) {
#ifdef SDL_PLATFORM_WINDOWS
    if (!done_) return true;
    const unsigned long long elapsed = GetTickCount64() - started_ms_;
    const DWORD wait = elapsed >= deadline_ms ? 0 : DWORD(deadline_ms - elapsed);
    if (WaitForSingleObject(done_, wait) == WAIT_OBJECT_0) {
        WaitForSingleObject(thread_, INFINITE);  // it returns right after setting the event
        CloseHandle(thread_);
        CloseHandle(done_);
        thread_ = done_ = nullptr;
        return true;
    }
    // Still waiting on a device. The thread keeps waiting with it (it owns the
    // event from here on: neither handle is closed) and goes when the process
    // does; SDL leaves DirectInput alone, so nothing else waits.
    SDL_SetHint(SDL_HINT_JOYSTICK_DIRECTINPUT, "0");
    LOGW("input",
         "DirectInput did not finish listing devices in %u ms: a USB device is not answering. "
         "Starting without DirectInput (XInput, Raw Input and HIDAPI controllers still work).",
         deadline_ms);
    thread_ = done_ = nullptr;
    return false;
#else
    (void)deadline_ms;
    return true;
#endif
}

}  // namespace chaotix
