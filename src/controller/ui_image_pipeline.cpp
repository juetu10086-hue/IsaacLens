#include "ui_image_pipeline.h"
#include "ui_alpha_blit.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <mutex>
#include <string_view>
#include <thread>
#include <vector>

namespace isaac_lens::controller::ui {
namespace {
constexpr wchar_t kImageTargetCookie[] = L"IsaacLens.ImageTarget.Generation";
std::atomic<std::uintptr_t> next_cookie{1};
std::atomic<WPARAM> next_generation{1};
constexpr std::size_t kMaxEntries = 8192;
constexpr std::uint64_t kMaxBytes = 128ull * 1024 * 1024;

std::wstring Key(const ImageRequest& request) {
    // Length-prefix fields; filenames may legitimately contain '#' or ','.
    std::wstring key;
    for (const auto& path : {request.path, request.fallback, request.sprite_map}) {
        const auto value = path.lexically_normal().native();
        key += std::to_wstring(value.size()) + L":" + value;
    }
    for (int value : {request.frame.X, request.frame.Y, request.frame.Width, request.frame.Height})
        key += L":" + std::to_wstring(value);
    return key;
}

std::unique_ptr<Gdiplus::Image> DecodePixels(const std::filesystem::path& path,
                                          const Gdiplus::Rect& frame) {
    if (path.empty()) return {};
    // No separate exists() call. Decode and detach while on the worker so
    // first DrawImage cannot lazily reopen/decode a file on the UI thread.
    Gdiplus::Bitmap source(path.c_str(), FALSE);
    if (source.GetLastStatus() != Gdiplus::Ok) return {};
    const UINT w = source.GetWidth(), h = source.GetHeight();
    if (!w || !h || w > 4096 || h > 4096 || static_cast<std::uint64_t>(w) * h > 4194304) return {};
    Gdiplus::Rect bounds(0, 0, static_cast<INT>(w), static_cast<INT>(h));
    if (frame.Width != 0 || frame.Height != 0) {
        if (frame.X < 0 || frame.Y < 0 || frame.Width <= 0 || frame.Height <= 0 ||
            frame.X > static_cast<INT>(w) || frame.Width > static_cast<INT>(w) - frame.X ||
            frame.Y > static_cast<INT>(h) || frame.Height > static_cast<INT>(h) - frame.Y) return {};
        bounds = frame;
    }
    // LockBits performs actual decode. Copy pixels instead of scaling through
    // a Graphics object: transparent borders and nearest-neighbour sprites
    // must remain byte-for-byte identical, with no half-pixel interpolation.
    Gdiplus::BitmapData input{};
    if (source.LockBits(&bounds, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &input) != Gdiplus::Ok)
        return {};
    struct Unlock { Gdiplus::Bitmap& bitmap; Gdiplus::BitmapData& data;
        ~Unlock() { bitmap.UnlockBits(&data); } } unlock{source, input};
    auto bitmap = std::make_unique<Gdiplus::Bitmap>(bounds.Width, bounds.Height, PixelFormat32bppARGB);
    Gdiplus::BitmapData output{};
    Gdiplus::Rect target(0, 0, bounds.Width, bounds.Height);
    if (bitmap->GetLastStatus() != Gdiplus::Ok ||
        bitmap->LockBits(&target, Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB, &output) != Gdiplus::Ok)
        return {};
    for (int row = 0; row < bounds.Height; ++row) {
        const auto* from = static_cast<const BYTE*>(input.Scan0) + static_cast<std::ptrdiff_t>(row) * input.Stride;
        auto* to = static_cast<BYTE*>(output.Scan0) + static_cast<std::ptrdiff_t>(row) * output.Stride;
        std::copy_n(from, static_cast<std::size_t>(bounds.Width) * 4, to);
    }
    bitmap->UnlockBits(&output);
    return bitmap;
}
} // namespace

thread_local ImagePaintScope::Target ImagePaintScope::current_{};
ImagePaintScope::ImagePaintScope(HWND window, const RECT* bounds) noexcept : previous_(current_) {
    current_ = {};
    if (!window || !IsWindow(window)) return;
    HANDLE cookie = GetPropW(window, kImageTargetCookie);
    if (!cookie) {
        cookie = reinterpret_cast<HANDLE>(next_cookie.fetch_add(1));
        if (!SetPropW(window, kImageTargetCookie, cookie)) return;
    }
    current_.window = window;
    current_.cookie = cookie;
    current_.entire = bounds == nullptr;
    if (bounds) current_.bounds = *bounds;
}
ImagePaintScope::~ImagePaintScope() { current_ = previous_; }
bool ImagePaintScope::Pending() noexcept { return current_.pending; }

struct ImagePipeline::Impl {
    struct Entry {
        std::uint64_t id = 0;
        bool ready = false;
        DecodedImage value;
        std::vector<ImagePaintScope::Target> subscribers;
    };
    struct Job { ImageRequest request; bool urgent = false; };
    struct Result { std::uint64_t id; DecodedImage value; };
    Decoder decoder;
    mutable std::mutex mutex;
    std::condition_variable wake;
    std::thread worker;
    bool stopping = true, posted = false, busy = false;
    HWND recipient = nullptr;
    UINT message = 0;
    WPARAM generation = 0;
    std::chrono::steady_clock::time_point notify_after{};
    std::uint64_t next_id = 1;
    std::unordered_map<std::wstring, Entry> cache; // UI only
    std::unordered_map<std::uint64_t, Entry*> by_id; // stable unordered_map nodes
    std::unordered_map<std::uint64_t, Job> jobs; // mutex-protected
    std::deque<std::uint64_t> urgent, background;
    std::deque<Result> completed;
    std::vector<ImagePaintScope::Target> dirty; // UI only
    Statistics stats;

    static void Merge(std::vector<ImagePaintScope::Target>& targets,
                      const ImagePaintScope::Target& target) {
        if (!target.window) return;
        for (auto& existing : targets) {
            if (existing.window != target.window || existing.cookie != target.cookie) continue;
            existing.entire |= target.entire;
            if (!existing.entire) UnionRect(&existing.bounds, &existing.bounds, &target.bounds);
            return;
        }
        targets.push_back(target);
    }
    void NotifyLocked() {
        if (stopping || completed.empty() || posted || !recipient || !message) return;
        if (std::chrono::steady_clock::now() < notify_after) return;
        if (PostMessageW(recipient, message, generation, 0)) {
            posted = true;
            ++stats.notifications;
        } else notify_after = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
    }
    void Run() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        for (;;) {
            std::uint64_t id = 0;
            ImageRequest request;
            {
                std::unique_lock lock(mutex);
                for (;;) {
                    if (stopping) return;
                    NotifyLocked();
                    if (!urgent.empty() || !background.empty()) break;
                    if (!completed.empty() && !posted)
                        wake.wait_until(lock, notify_after);
                    else wake.wait(lock);
                }
                auto& queue = urgent.empty() ? background : urgent;
                id = queue.front(); queue.pop_front();
                const auto found = jobs.find(id);
                if (found == jobs.end()) continue; // promoted task's old queue position
                request = std::move(found->second.request);
                jobs.erase(found);
                busy = true;
            }
            const auto start = std::chrono::steady_clock::now();
            DecodedImage decoded;
            try { decoded = decoder(request); } catch (...) { /* terminal negative cache */ }
            const auto elapsed = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - start).count();
            std::lock_guard lock(mutex);
            busy = false;
            if (stopping) return; // decoded is destroyed on this worker, before join returns
            const std::uint64_t bytes = decoded.image
                ? static_cast<std::uint64_t>(decoded.image->GetWidth()) * decoded.image->GetHeight() * 4 : 0;
            if (bytes > kMaxBytes - stats.bytes) decoded.image.reset();
            if (decoded.image) stats.bytes += bytes;
            else ++stats.failed;
            ++stats.decoded;
            stats.decode_ms += elapsed;
            // A short event-driven delivery window avoids one WM_APP per tiny
            // icon. No periodic timer, polling or delay in the UI thread.
            if (completed.empty()) notify_after = std::chrono::steady_clock::now() + std::chrono::milliseconds(16);
            completed.push_back({id, std::move(decoded)});
            NotifyLocked();
        }
    }
};

ImagePipeline::ImagePipeline(Decoder decoder) : impl_(std::make_unique<Impl>()) {
    impl_->decoder = decoder ? std::move(decoder) : Decode;
}
ImagePipeline::~ImagePipeline() { Stop(); }
bool ImagePipeline::Start(HWND recipient, UINT message) noexcept {
    Stop();
    if (!recipient || !message) return false;
    auto& p = *impl_;
    p.recipient = recipient; p.message = message;
    p.generation = next_generation.fetch_add(1);
    p.stopping = false;
    try { p.worker = std::thread([&p] { p.Run(); }); }
    catch (...) { p.stopping = true; p.recipient = nullptr; return false; }
    return true;
}
const DecodedImage* ImagePipeline::Request(const ImageRequest& request, bool background) {
    auto& p = *impl_;
    const auto key = Key(request);
    auto found = p.cache.find(key);
    const bool urgent = !background;
    if (found == p.cache.end()) {
        if (request.path.empty() || p.cache.size() >= kMaxEntries) return nullptr;
        std::lock_guard lock(p.mutex);
        if (p.stopping) return nullptr;
        found = p.cache.try_emplace(key).first;
        auto& entry = found->second;
        entry.id = p.next_id++;
        p.by_id.emplace(entry.id, &entry);
        p.jobs.emplace(entry.id, Impl::Job{request, urgent});
        (urgent ? p.urgent : p.background).push_back(entry.id);
        ++p.stats.requests;
        p.wake.notify_one();
    }
    auto& entry = found->second;
    if (entry.ready) return &entry.value; // terminal null image is a negative hit, not another disk access
    if (ImagePaintScope::current_.window) ImagePaintScope::current_.pending = true;
    Impl::Merge(entry.subscribers, ImagePaintScope::current_);
    if (urgent) {
        std::lock_guard lock(p.mutex);
        if (auto job = p.jobs.find(entry.id); job != p.jobs.end() && !job->second.urgent) {
            job->second.urgent = true;
            p.urgent.push_back(entry.id);
            ++p.stats.promoted;
        }
        p.NotifyLocked(); // retry a failed post on a later demand, without an idle polling timer
    }
    return nullptr;
}
void ImagePipeline::Dispatch(WPARAM generation, bool repaint) {
    auto& p = *impl_;
    if (generation != p.generation) return;
    std::vector<Impl::Result> batch;
    {
        std::lock_guard lock(p.mutex);
        p.posted = false; // clear before consuming: concurrent completions cannot lose their wakeup
        for (int count = 0; count < 64 && !p.completed.empty(); ++count) {
            batch.push_back(std::move(p.completed.front()));
            p.completed.pop_front();
        }
        p.NotifyLocked();
    }
    for (auto& result : batch) {
        const auto entry = p.by_id.find(result.id);
        if (entry == p.by_id.end()) continue;
        entry->second->value = std::move(result.value);
        entry->second->ready = true;
        for (const auto& subscriber : entry->second->subscribers) Impl::Merge(p.dirty, subscriber);
        entry->second->subscribers.clear();
    }
    if (repaint) FlushInvalidations();
}
void ImagePipeline::FlushInvalidations() {
    auto& p = *impl_;
    for (const auto& target : p.dirty) {
        if (GetPropW(target.window, kImageTargetCookie) != target.cookie || !IsWindowVisible(target.window)) continue;
        InvalidateRect(target.window, target.entire ? nullptr : &target.bounds, FALSE);
        std::lock_guard lock(p.mutex);
        ++p.stats.invalidations;
    }
    p.dirty.clear();
}
void ImagePipeline::Stop() noexcept {
    auto& p = *impl_;
    {
        std::lock_guard lock(p.mutex);
        p.stopping = true; p.recipient = nullptr; p.message = 0;
        p.jobs.clear(); p.urgent.clear(); p.background.clear();
    }
    p.wake.notify_one();
    if (p.worker.joinable()) p.worker.join();
    p.completed.clear(); p.cache.clear(); p.by_id.clear(); p.dirty.clear();
    InvalidateAlphaBlitCache();
    p.posted = false; p.busy = false; p.stats = {};
}
ImagePipeline::Statistics ImagePipeline::Stats() const {
    std::lock_guard lock(impl_->mutex); return impl_->stats;
}
bool ImagePipeline::Idle() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->jobs.empty() && !impl_->busy && impl_->completed.empty();
}
WPARAM ImagePipeline::Generation() const { return impl_->generation; }

DecodedImage ImagePipeline::Decode(const ImageRequest& request) {
    DecodedImage result;
    result.image = DecodePixels(request.path, request.frame);
    if (!result.image && !request.fallback.empty()) result.image = DecodePixels(request.fallback, request.frame);
    if (!request.sprite_map.empty()) {
        std::ifstream input(request.sprite_map, std::ios::binary | std::ios::ate);
        if (input) {
            const auto file_size = input.tellg();
            std::string content;
            if (file_size > 0) {
                content.resize(static_cast<std::size_t>(file_size));
                input.seekg(0, std::ios::beg);
                input.read(content.data(), static_cast<std::streamsize>(content.size()));
            }
            const std::string_view text(content);
            std::size_t pos = 0;
            while (pos < text.size()) {
                const std::size_t eol = text.find('\n', pos);
                std::string_view line = eol == std::string_view::npos
                    ? text.substr(pos) : text.substr(pos, eol - pos);
                pos = eol == std::string_view::npos ? text.size() : eol + 1;
                if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
                if (line.empty() || line[0] == '#') continue;
                std::array<int, 5> values{};
                const char* cur = line.data();
                const char* const end = cur + line.size();
                bool ok = true;
                for (int& out : values) {
                    while (cur < end && (*cur == ' ' || *cur == '\t')) ++cur;
                    auto [next, ec] = std::from_chars(cur, end, out);
                    if (ec != std::errc{} || next == cur) { ok = false; break; }
                    cur = next;
                }
                if (ok && values[0] > 0 && values[1] >= 0 && values[2] >= 0 && values[3] > 0 && values[4] > 0)
                    result.sprites.emplace(values[0], Gdiplus::Rect(values[1], values[2], values[3], values[4]));
            }
        }
    }
    return result;
}
} // namespace isaac_lens::controller::ui
