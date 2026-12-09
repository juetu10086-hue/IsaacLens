#include "ui_floating_compositor.h"

#include <d3d11.h>
#include <dcomp.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <new>

namespace isaac_lens::controller::ui_floating_strip {
namespace {

using Microsoft::WRL::ComPtr;

HRESULT LastGdiError() noexcept {
    const DWORD error = GetLastError();
    return error == ERROR_SUCCESS ? E_FAIL : HRESULT_FROM_WIN32(error);
}

// A composition surface's backing DXGI surface may be an atlas, and the
// returned drawing offset need not be zero, even for a full-surface upload.
// Follow the SDK's GDI-compatible BGRA path and balance every successful
// BeginDraw/GetDC, including the error paths. Never retain the update surface.
HRESULT UploadSurface(IDCompositionSurface* surface, HDC source,
                      int width, int height) noexcept {
    ComPtr<IDXGISurface1> update;
    POINT offset{};
    HRESULT hr = surface->BeginDraw(nullptr, __uuidof(IDXGISurface1),
        reinterpret_cast<void**>(update.GetAddressOf()), &offset);
    if (FAILED(hr)) return hr;

    HDC destination = nullptr;
    // FALSE preserves any atlas pixels outside our permitted update rectangle.
    hr = update->GetDC(FALSE, &destination);
    if (SUCCEEDED(hr)) {
        SetLastError(ERROR_SUCCESS);
        if (!BitBlt(destination, offset.x, offset.y, width, height,
                    source, 0, 0, SRCCOPY))
            hr = LastGdiError();
        // Flush even when the copy reported an error; pending GDI commands
        // must not outlive the DXGI DC. Preserve the original failure code.
        const BOOL flushed = GdiFlush();
        if (!flushed && SUCCEEDED(hr)) hr = LastGdiError();

        RECT dirty{offset.x, offset.y, offset.x + width, offset.y + height};
        const HRESULT release_hr = update->ReleaseDC(&dirty);
        if (SUCCEEDED(hr)) hr = release_hr;
    }
    update.Reset();
    const HRESULT end_hr = surface->EndDraw();
    return FAILED(hr) ? hr : end_hr;
}

HRESULT CreateAnimation(IDCompositionDevice* device, float from, float to,
                        float seconds, bool opening, LARGE_INTEGER begin_time,
                        IDCompositionAnimation** result) noexcept {
    const double delta = static_cast<double>(to) - from;
    const double inverse_time = 1.0 / seconds;
    // ease-out: 3u - 3u^2 + u^3; smoothstep: 3u^2 - 2u^3.
    const float linear = static_cast<float>(
        opening ? 3.0 * delta * inverse_time : 0.0);
    const float quadratic = static_cast<float>(
        (opening ? -3.0 : 3.0) * delta * inverse_time * inverse_time);
    const float cubic = static_cast<float>(
        (opening ? 1.0 : -2.0) * delta * inverse_time * inverse_time * inverse_time);
    if (!std::isfinite(linear) || !std::isfinite(quadratic) ||
        !std::isfinite(cubic))
        return E_INVALIDARG;

    ComPtr<IDCompositionAnimation> animation;
    HRESULT hr = device->CreateAnimation(animation.GetAddressOf());
    if (SUCCEEDED(hr)) hr = animation->SetAbsoluteBeginTime(begin_time);
    if (SUCCEEDED(hr))
        hr = animation->AddCubic(0.0, from, linear, quadratic, cubic);
    // The SDK method is End, not SetEnd: it holds the exact endpoint after
    // the polynomial segment finishes and stops indefinite recomposition.
    if (SUCCEEDED(hr)) hr = animation->End(seconds, to);
    if (SUCCEEDED(hr)) *result = animation.Detach();
    return hr;
}

} // namespace

struct FloatingCompositor::Impl {
    HWND overlay = nullptr;
    ComPtr<ID3D11Device> d3d;
    ComPtr<IDCompositionDevice> device;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual> root;
    ComPtr<IDCompositionVisual> frame_visual;
    ComPtr<IDCompositionVisual> bar_visual;
    ComPtr<IDCompositionRectangleClip> clip;
    ComPtr<IDCompositionEffectGroup> bar_opacity;
    ComPtr<IDCompositionSurface> frame_surface;
    ComPtr<IDCompositionSurface> bar_surface;
    int width = 0;
    int height = 0;
    int bar_height = 0;
    float static_height = 0.0f;
    std::int64_t animation_start_counter = 0;

    ~Impl() {
        // Best effort even after device loss. COM members then release in
        // reverse order, keeping the device alive until its resources are gone.
        if (target != nullptr && device != nullptr) {
            target->SetRoot(nullptr);
            device->Commit();
        }
    }

    HRESULT Initialize(HWND window, D3D_DRIVER_TYPE driver) noexcept {
        overlay = window;
        HRESULT hr = D3D11CreateDevice(nullptr, driver, nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
            d3d.GetAddressOf(), nullptr, nullptr);
        if (FAILED(hr)) return hr;

        ComPtr<IDXGIDevice> dxgi;
        if (FAILED(hr = d3d.As(&dxgi))) return hr;
        if (FAILED(hr = DCompositionCreateDevice(dxgi.Get(),
                __uuidof(IDCompositionDevice),
                reinterpret_cast<void**>(device.GetAddressOf()))))
            return hr;
        if (FAILED(hr = device->CreateTargetForHwnd(window, TRUE,
                target.GetAddressOf()))) return hr;
        if (FAILED(hr = device->CreateVisual(root.GetAddressOf()))) return hr;
        if (FAILED(hr = device->CreateVisual(frame_visual.GetAddressOf()))) return hr;
        if (FAILED(hr = device->CreateVisual(bar_visual.GetAddressOf()))) return hr;
        if (FAILED(hr = device->CreateRectangleClip(clip.GetAddressOf()))) return hr;
        if (FAILED(hr = device->CreateEffectGroup(bar_opacity.GetAddressOf()))) return hr;
        if (FAILED(hr = clip->SetLeft(0.0f))) return hr;
        if (FAILED(hr = clip->SetTop(0.0f))) return hr;
        if (FAILED(hr = clip->SetRight(0.0f))) return hr;
        if (FAILED(hr = clip->SetBottom(0.0f))) return hr;
        if (FAILED(hr = root->SetClip(clip.Get()))) return hr;
        if (FAILED(hr = bar_opacity->SetOpacity(1.0f))) return hr;
        if (FAILED(hr = bar_visual->SetEffect(bar_opacity.Get()))) return hr;
        if (FAILED(hr = root->AddVisual(frame_visual.Get(), FALSE, nullptr))) return hr;
        if (FAILED(hr = root->AddVisual(bar_visual.Get(), TRUE, frame_visual.Get())))
            return hr;
        if (FAILED(hr = target->SetRoot(root.Get()))) return hr;
        return device->Commit();
    }

    bool Ready() const noexcept {
        if (!IsWindow(overlay) || d3d == nullptr || device == nullptr ||
            target == nullptr || root == nullptr ||
            FAILED(d3d->GetDeviceRemovedReason()))
            return false;
        BOOL valid = FALSE;
        return SUCCEEDED(device->CheckDeviceState(&valid)) && valid != FALSE;
    }

    float ClampHeight(float value) const noexcept {
        return std::clamp(value, static_cast<float>(bar_height),
                          static_cast<float>(height));
    }

    float Opacity(float value) const noexcept {
        return std::clamp(1.0f - (value - static_cast<float>(bar_height)) /
            static_cast<float>(height - bar_height), 0.0f, 1.0f);
    }

    HRESULT SetStaticHeight(float value) noexcept {
        HRESULT hr = clip->SetBottom(value);
        if (SUCCEEDED(hr)) hr = bar_opacity->SetOpacity(Opacity(value));
        return hr;
    }
};

FloatingCompositor::FloatingCompositor() noexcept = default;

FloatingCompositor::~FloatingCompositor() = default;

bool FloatingCompositor::Initialize(HWND overlay) {
    if (!IsWindow(overlay)) {
        Reset();
        return false;
    }
    const LONG_PTR style = GetWindowLongPtrW(overlay, GWL_STYLE);
    const LONG_PTR extended_style = GetWindowLongPtrW(overlay, GWL_EXSTYLE);
    if ((style & WS_POPUP) == 0 ||
        (extended_style & WS_EX_NOREDIRECTIONBITMAP) == 0 ||
        (extended_style & WS_EX_LAYERED) != 0) {
        Reset();
        return false;
    }
    if (impl_ != nullptr && impl_->overlay == overlay && Ready()) return true;
    Reset();

    // Retry the entire initialization with WARP, not just device creation.
    // A failed candidate detaches its target before the next attempt.
    for (D3D_DRIVER_TYPE driver : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
        std::unique_ptr<Impl> candidate(new (std::nothrow) Impl);
        if (candidate == nullptr) return false;
        if (SUCCEEDED(candidate->Initialize(overlay, driver))) {
            impl_ = std::move(candidate);
            return true;
        }
    }
    return false;
}

bool FloatingCompositor::Upload(HDC frame, HDC bar, int width, int height,
                               int bar_height) {
    if (frame == nullptr || bar == nullptr || width <= 0 || height <= 0 ||
        bar_height <= 0 || bar_height >= height)
        return false;
    if (!Ready()) {
        Reset();
        return false;
    }

    const bool dimensions_changed = impl_->width != width ||
        impl_->height != height || impl_->bar_height != bar_height;
    ComPtr<IDCompositionSurface> frame_surface = impl_->frame_surface;
    ComPtr<IDCompositionSurface> bar_surface = impl_->bar_surface;
    HRESULT hr = S_OK;
    if (dimensions_changed) {
        frame_surface.Reset();
        bar_surface.Reset();
        hr = impl_->device->CreateSurface(static_cast<UINT>(width),
            static_cast<UINT>(height), DXGI_FORMAT_B8G8R8A8_UNORM,
            DXGI_ALPHA_MODE_IGNORE, frame_surface.GetAddressOf());
        if (SUCCEEDED(hr))
            hr = impl_->device->CreateSurface(static_cast<UINT>(width),
                static_cast<UINT>(bar_height), DXGI_FORMAT_B8G8R8A8_UNORM,
                DXGI_ALPHA_MODE_IGNORE, bar_surface.GetAddressOf());
    }
    if (SUCCEEDED(hr)) hr = UploadSurface(frame_surface.Get(), frame, width, height);
    if (SUCCEEDED(hr)) hr = UploadSurface(bar_surface.Get(), bar, width, bar_height);
    if (SUCCEEDED(hr)) hr = impl_->frame_visual->SetContent(frame_surface.Get());
    if (SUCCEEDED(hr)) hr = impl_->bar_visual->SetContent(bar_surface.Get());
    if (SUCCEEDED(hr)) hr = impl_->clip->SetRight(static_cast<float>(width));
    if (SUCCEEDED(hr)) {
        const bool first_upload = impl_->height == 0;
        impl_->width = width;
        impl_->height = height;
        impl_->bar_height = bar_height;
        impl_->static_height = first_upload ? static_cast<float>(height) :
            impl_->ClampHeight(impl_->static_height);
        hr = impl_->SetStaticHeight(impl_->static_height);
    }
    if (SUCCEEDED(hr)) hr = impl_->device->Commit();
    if (FAILED(hr)) {
        Reset();
        return false;
    }
    impl_->frame_surface = std::move(frame_surface);
    impl_->bar_surface = std::move(bar_surface);
    impl_->animation_start_counter = 0;
    return true;
}

bool FloatingCompositor::SetHeight(float height) {
    if (!std::isfinite(height)) return false;
    if (!Ready()) {
        Reset();
        return false;
    }
    if (impl_->height == 0) return false;
    height = impl_->ClampHeight(height);
    HRESULT hr = impl_->SetStaticHeight(height);
    if (SUCCEEDED(hr)) hr = impl_->device->Commit();
    if (FAILED(hr)) {
        Reset();
        return false;
    }
    impl_->static_height = height;
    impl_->animation_start_counter = 0;
    return true;
}

bool FloatingCompositor::Animate(float from, float to, float seconds, bool opening) {
    if (!std::isfinite(from) || !std::isfinite(to) ||
        !std::isfinite(seconds) || seconds < 0.0f)
        return false;
    if (!Ready()) {
        Reset();
        return false;
    }
    if (impl_->height == 0) return false;
    from = impl_->ClampHeight(from);
    to = impl_->ClampHeight(to);

    // DirectComposition frame statistics use the QPC clock. Explicitly using
    // the current counter is supported even if Commit is presented later:
    // that frame samples the function at the elapsed offset, rather than
    // resetting its origin to first-present time. CPU reversal/completion
    // calculations can therefore use exactly the same timeline as the GPU.
    LARGE_INTEGER begin_time{};
    if (!QueryPerformanceCounter(&begin_time)) {
        Reset();
        return false;
    }
    if (seconds == 0.0f || from == to) {
        if (!SetHeight(to)) return false;
        impl_->animation_start_counter = begin_time.QuadPart;
        return true;
    }

    ComPtr<IDCompositionAnimation> height_animation;
    ComPtr<IDCompositionAnimation> opacity_animation;
    HRESULT hr = CreateAnimation(impl_->device.Get(), from, to, seconds,
        opening, begin_time, height_animation.GetAddressOf());
    if (SUCCEEDED(hr))
        hr = CreateAnimation(impl_->device.Get(), impl_->Opacity(from),
            impl_->Opacity(to), seconds, opening, begin_time,
            opacity_animation.GetAddressOf());
    if (SUCCEEDED(hr)) hr = impl_->clip->SetBottom(height_animation.Get());
    if (SUCCEEDED(hr)) hr = impl_->bar_opacity->SetOpacity(opacity_animation.Get());
    // Both properties use the same absolute clock origin and easing;
    // opacity is the affine height mapping, not an independent cross-fade.
    if (SUCCEEDED(hr)) hr = impl_->device->Commit();
    if (FAILED(hr)) {
        Reset();
        return false;
    }
    impl_->static_height = to;
    impl_->animation_start_counter = begin_time.QuadPart;
    return true;
}

std::int64_t FloatingCompositor::AnimationStartCounter() const noexcept {
    return impl_ != nullptr ? impl_->animation_start_counter : 0;
}

void FloatingCompositor::Reset() noexcept {
    impl_.reset();
}

bool FloatingCompositor::Ready() const noexcept {
    return impl_ != nullptr && impl_->Ready();
}

} // namespace isaac_lens::controller::ui_floating_strip
