struct PeRegistrationIndex {
    HMODULE image = nullptr;
    std::vector<PeSectionSpan> sections;
    std::unordered_map<std::string_view, std::vector<RegisteredMethodHit>> methods;
    std::unordered_map<std::string_view, std::vector<RegisteredPropertyHit>> props;

    bool ContainsReadable(std::uintptr_t addr, std::size_t bytes) const noexcept {
        for (const auto& s : sections) {
            if (addr >= s.begin && addr < s.end && bytes <= s.end - addr) return true;
        }
        return false;
    }

    bool ContainsExecutable(std::uintptr_t addr) const noexcept {
        for (const auto& s : sections) {
            if (s.executable && addr >= s.begin && addr < s.end) return true;
        }
        return false;
    }

    std::string_view ExtractAsciiCString(std::uintptr_t addr) const noexcept {
        for (const auto& s : sections) {
            if (addr >= s.begin && addr < s.end) {
                const auto* p = reinterpret_cast<const char*>(addr);
                const std::size_t max_len = (std::min)(static_cast<std::size_t>(96),
                                                       static_cast<std::size_t>(s.end - addr));
                for (std::size_t i = 0; i < max_len; ++i) {
                    const unsigned char ch = static_cast<unsigned char>(p[i]);
                    if (ch == 0) {
                        return i > 0 ? std::string_view(p, i) : std::string_view{};
                    }
                    if (ch < 0x20u || ch > 0x7Eu) return {};
                }
                return {};
            }
        }
        return {};
    }

    bool MatchesCStringAt(std::uintptr_t addr, const char* expected,
                          std::size_t expected_len) const noexcept {
        if (!ContainsReadable(addr, expected_len + 1)) return false;
        const auto* p = reinterpret_cast<const char*>(addr);
        return std::memcmp(p, expected, expected_len) == 0 && p[expected_len] == '\0';
    }
};

const PeRegistrationIndex& GetPeRegistrationIndex(HMODULE image) {
    static PeRegistrationIndex cached{};
    if (image != nullptr && cached.image == image) return cached;
    cached = PeRegistrationIndex{};
    cached.image = image;
    if (image == nullptr) return cached;
    const auto base = reinterpret_cast<std::uint8_t*>(image);
    const auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return cached;
    const auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return cached;
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
        const std::size_t size = section->Misc.VirtualSize;
        if (size == 0) continue;
        const bool is_exec = (section->Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0;
        const auto sec_begin = reinterpret_cast<std::uintptr_t>(base + section->VirtualAddress);
        const auto sec_end = sec_begin + size;
        std::uintptr_t cursor = sec_begin;
        while (cursor < sec_end) {
            MEMORY_BASIC_INFORMATION mbi{};
            if (VirtualQuery(reinterpret_cast<const void*>(cursor), &mbi, sizeof(mbi)) != sizeof(mbi)) {
                break;
            }
            const std::uintptr_t reg_base = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);
            const std::uintptr_t reg_size = static_cast<std::uintptr_t>(mbi.RegionSize);
            const std::uintptr_t reg_end = (reg_size <= (std::numeric_limits<std::uintptr_t>::max)() - reg_base)
                ? (reg_base + reg_size)
                : (std::numeric_limits<std::uintptr_t>::max)();
            const std::uintptr_t span_end = (std::min)(sec_end, reg_end);
            if (span_end <= cursor) break;
            if (mbi.State == MEM_COMMIT && (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) == 0) {
                if (!cached.sections.empty() &&
                    cached.sections.back().executable == is_exec &&
                    cached.sections.back().end == cursor) {
                    cached.sections.back().end = span_end;
                } else {
                    cached.sections.push_back({cursor, span_end, is_exec});
                }
            }
            cursor = span_end;
        }
    }
    cached.methods.reserve(2048);
    cached.props.reserve(512);
    for (const auto& s : cached.sections) {
        if (!s.executable) continue;
        const auto* start = reinterpret_cast<const std::uint8_t*>(s.begin);
        const std::size_t size = s.end - s.begin;
        if (size < 10) continue;
        for (std::size_t offset = 5; offset + 5 <= size; ++offset) {
            if (start[offset] != 0x68 || start[offset - 5] != 0x68) continue;
            std::uintptr_t str_addr = 0;
            std::memcpy(&str_addr, start + offset + 1, 4);
            const std::string_view name = cached.ExtractAsciiCString(str_addr);
            if (name.empty()) continue;

            if (offset >= 7 && start[offset - 7] == 0x6A && start[offset - 6] == 0x01 &&
                start[offset - 5] == 0x68) {
                std::uint32_t field_off = 0;
                std::memcpy(&field_off, start + offset - 4, 4);
                if (field_off <= 0x10000u && (field_off & 3u) == 0) {
                    cached.props[name].push_back({
                        static_cast<std::int32_t>(field_off), start, size, offset + 1});
                }
            }
            std::uintptr_t fn_addr = 0;
            std::memcpy(&fn_addr, start + offset - 4, 4);
            if (cached.ContainsExecutable(fn_addr)) {
                cached.methods[name].push_back({fn_addr, start, size, offset});
            }
        }
    }
    return cached;
}

bool HasNeighborStringNear(const PeRegistrationIndex& index, const std::uint8_t* start,
                           std::size_t size, std::size_t center, std::size_t distance,
                           const char* neighbor_name) {
    const std::size_t nlen = std::strlen(neighbor_name);
    const std::size_t begin = center > distance ? center - distance : 0;
    const std::size_t end = (std::min)(size - 5, center + distance);
    for (std::size_t cursor = begin; cursor <= end; ++cursor) {
        if (start[cursor] == 0x68) {
            std::uintptr_t addr = 0;
            std::memcpy(&addr, start + cursor + 1, 4);
            if (index.MatchesCStringAt(addr, neighbor_name, nlen)) return true;
        }
    }
    return false;
}

// A few Lua registrations expose more than one native overload under the
// same name. The unique resolver intentionally rejects those cases, but
// ChangeRoom has a safe, version-validated pair (Game wrapper + Level
// implementation). Collect the executable candidates so the caller can keep
// exactly one fallback after pinning the preferred wrapper.
std::vector<std::uintptr_t> FindRegisteredMethodCandidates(HMODULE image,
                                                            const char* method_name) {
    std::vector<std::uintptr_t> candidates;
    if (image == nullptr || method_name == nullptr || *method_name == '\0') return candidates;
    const auto& index = GetPeRegistrationIndex(image);
    const auto it = index.methods.find(method_name);
    if (it == index.methods.end()) return candidates;
    for (const auto& hit : it->second) {
        if (std::find(candidates.begin(), candidates.end(), hit.candidate) == candidates.end()) {
            candidates.push_back(hit.candidate);
        }
    }
    return candidates;
}
