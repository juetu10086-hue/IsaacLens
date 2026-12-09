#pragma once

#include <Windows.h>

#include <functional>
#include <memory>

#include "item_library_controller.h"

namespace isaac_lens::controller {

// Modeless, read-only game inspection. No commands are sent to the game.
class LibraryFitDialog {
public:
    LibraryFitDialog();
    ~LibraryFitDialog();
    LibraryFitDialog(const LibraryFitDialog&) = delete;
    LibraryFitDialog& operator=(const LibraryFitDialog&) = delete;

    bool Show(HWND owner, ItemLibraryController* library,
              std::function<ItemLibraryViewContext()> context_reader,
              int selected_item_id, HFONT body_font, HFONT small_font, UINT dpi,
              std::function<void()> refresh_search,
              std::function<void(int)> open_item);
    bool HandleDialogMessage(MSG& message) noexcept;
    void Close() noexcept;

private:
    struct State;
    std::unique_ptr<State> state_;
    static LRESULT CALLBACK WindowProc(HWND window, UINT message,
                                       WPARAM w_param, LPARAM l_param);
};

} // namespace isaac_lens::controller
