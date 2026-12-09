#pragma once

#include <Windows.h>

namespace isaac_lens::controller::ui::paint {

// One bounded canvas per drawing thread, leased only for this scope. Nested
// paints get an independent temporary canvas, never their caller's bitmap.
// The caller must initialize the requested region and commit it explicitly.
class Buffer final {
public:
    Buffer(HDC target, int width, int height) noexcept;
    ~Buffer();
    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;

    [[nodiscard]] HDC Get() const noexcept { return saved_ != 0 ? dc_ : nullptr; }

private:
    HDC dc_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    HGDIOBJ previous_bitmap_ = nullptr;
    int saved_ = 0;
    bool shared_ = false;
};

} // namespace isaac_lens::controller::ui::paint
