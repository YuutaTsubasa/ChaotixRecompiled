// Windows: makes sure a USB device that never answers cannot stop the game
// from starting.
//
// SDL's DirectInput controller support lists the attached devices with
// IDirectInput8::EnumDevices when the gamepad subsystem starts, on the main
// thread. DirectInput asks every HID device for its product name on the way,
// and some devices never answer (seen with a keyboard, USB 258A:01AF, whose
// every HID interface leaves HidD_GetProductString waiting forever). SDL_Init
// then never returns and the window never opens.
//
// DirectInputCheck runs that same enumeration on a thread of its own as soon
// as the program starts. If it has not finished by the time the gamepad
// subsystem is about to start, SDL is told not to use DirectInput: XInput,
// Raw Input, GameInput and HIDAPI controllers (Xbox, PlayStation, Switch and
// most others) still work, and only controllers that nothing but DirectInput
// knows are missing for that run.
#pragma once

namespace chaotix {

class DirectInputCheck {
public:
    // Starts the enumeration (Windows; nothing elsewhere).
    DirectInputCheck();
    // Waits for it to finish, until `deadline_ms` after the constructor at the
    // latest. When it has not finished, sets SDL_HINT_JOYSTICK_DIRECTINPUT to
    // "0" and returns false. Call before SDL_InitSubSystem(SDL_INIT_GAMEPAD).
    bool finish_or_turn_off(unsigned deadline_ms);

    DirectInputCheck(const DirectInputCheck&) = delete;
    DirectInputCheck& operator=(const DirectInputCheck&) = delete;

#ifdef _WIN32  // only Windows has DirectInput; elsewhere the class does nothing
private:
    void* done_ = nullptr;    // event the thread sets when it has finished
    void* thread_ = nullptr;
    unsigned long long started_ms_ = 0;
#endif
};

}  // namespace chaotix
