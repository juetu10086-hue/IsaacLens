#include <Windows.h>
#include <CommCtrl.h>
#include <imm.h>
#include <array>
#include <iostream>
#include <stdexcept>
#include "ui_helpers.h"

namespace isaac_lens::controller::tests {
namespace {
void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
struct Probe {
    int messages = 0;
    UINT message = 0;
    WPARAM key = 0;
    LPARAM flags = 0;
};
LRESULT CALLBACK InputProbe(HWND window, UINT message, WPARAM wp, LPARAM lp,
                           UINT_PTR, DWORD_PTR reference) {
    if (message >= WM_KEYFIRST && message <= WM_KEYLAST) {
        auto& probe = *reinterpret_cast<Probe*>(reference);
        ++probe.messages;
        probe.message = message;
        probe.key = wp;
        probe.flags = lp;
    }
    return DefSubclassProc(window, message, wp, lp);
}
struct NativeTarget {
    HWND window = CreateWindowExW(0, L"EDIT", L"", WS_POPUP | ES_AUTOHSCROLL,
        0, 0, 240, 30, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    Probe probe;
    NativeTarget() {
        Require(window != nullptr, "Cannot create hidden input target");
        if (!SetWindowSubclass(window, InputProbe, 6701,
                               reinterpret_cast<DWORD_PTR>(&probe))) {
            DestroyWindow(window);
            throw std::runtime_error("Cannot install native input probe");
        }
    }
    ~NativeTarget() {
        RemoveWindowSubclass(window, InputProbe, 6701);
        DestroyWindow(window);
    }
};
} // namespace

void RunImeInputRoutingRegressions() {
    // Explicit composition states test policy only. They do not install an
    // IME, change the user's language, or pretend to exercise real candidates.
    for (UINT message : {WM_KEYDOWN, WM_KEYUP, WM_SYSKEYDOWN, WM_SYSKEYUP,
                         WM_CHAR, WM_SYSCHAR, WM_DEADCHAR, WM_SYSDEADCHAR}) {
        for (WPARAM key : std::array<WPARAM, 10>{VK_TAB, VK_RETURN, VK_ESCAPE,
                 VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, 'D', 'F', 'K'}) {
            Require(ui::ImeOwnsKeyboardMessage(message, key, true),
                    "Composition key leaked to application pretranslation");
            Require(!ui::ImeOwnsKeyboardMessage(message, key, false),
                    "Ordinary keyboard navigation/shortcut was consumed");
        }
    }
    for (UINT message : {WM_KEYDOWN, WM_KEYUP, WM_SYSKEYDOWN, WM_SYSKEYUP}) {
        Require(ui::ImeOwnsKeyboardMessage(message, VK_PROCESSKEY, false),
                "Process key lost at composition boundary");
    }
    Require(!ui::ImeOwnsKeyboardMessage(WM_CHAR, VK_PROCESSKEY, false),
            "A character with the same numeric value was treated as a virtual key");
    for (UINT message : {WM_PAINT, WM_TIMER, WM_COMMAND, WM_MOUSEWHEEL,
                         WM_IME_STARTCOMPOSITION, WM_IME_COMPOSITION,
                         WM_IME_ENDCOMPOSITION, WM_QUIT}) {
        Require(!ui::ImeOwnsKeyboardMessage(message, VK_RETURN, true),
                "Non-keyboard/IME lifecycle message was consumed");
    }
    std::cout << "Composition policy: candidate keys, modifiers, characters and lifecycle boundaries passed\n";

    NativeTarget target;
    // No active input method is needed for PROCESSKEY. Exercise the actual
    // dispatcher against an independent native control, not another app.
    ImmAssociateContext(target.window, nullptr);
    for (UINT kind : {WM_KEYDOWN, WM_KEYUP, WM_SYSKEYDOWN, WM_SYSKEYUP}) {
        MSG message{};
        message.hwnd = target.window;
        message.message = kind;
        message.wParam = VK_PROCESSKEY;
        message.lParam = MAKELPARAM(1, 0x001e);
        const int before = target.probe.messages;
        Require(ui::DispatchImeKeyboardMessage(message), "Process key was not dispatched");
        Require(target.probe.messages == before + 1 && target.probe.message == kind &&
                    target.probe.key == VK_PROCESSKEY && target.probe.flags == message.lParam,
                "Native message target, flags, or exactly-once delivery changed");
    }
    for (UINT kind : {WM_KEYDOWN, WM_KEYUP, WM_CHAR, WM_TIMER, WM_IME_COMPOSITION}) {
        MSG message{};
        message.hwnd = target.window;
        message.message = kind;
        message.wParam = VK_TAB;
        const int before = target.probe.messages;
        Require(!ui::DispatchImeKeyboardMessage(message), "Unowned input was dispatched early");
        Require(target.probe.messages == before, "Unowned message was delivered twice");
    }
    MSG thread_message{};
    thread_message.message = WM_KEYDOWN;
    thread_message.wParam = VK_PROCESSKEY;
    Require(!ui::DispatchImeKeyboardMessage(thread_message), "Thread message was consumed");
    thread_message.hwnd = target.window;
    thread_message.message = WM_PAINT;
    Require(!ui::DispatchImeKeyboardMessage(thread_message), "Paint was dispatched early");
    std::cout << "Native dispatcher: exactly-once delivery; ordinary input, timers and paint remain untouched\n";
}
} // namespace isaac_lens::controller::tests
