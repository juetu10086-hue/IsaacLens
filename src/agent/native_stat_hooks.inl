// x86-only, pinned 1.9.7.17 adapter. Included after native field helpers.
// Executable files are never modified. All patch transactions freeze peer
// threads and refuse an instruction pointer in EvaluateItems or our bridges.
struct NativeSavedRegisters {
    std::uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax;
};
void __stdcall NativeStatStage(unsigned kind, NativeSavedRegisters*, unsigned char*);
void __fastcall NativeEvaluateHook(void* player, void*);
struct NativePatch {
    std::uint32_t rva;
    unsigned size;
    std::array<unsigned char, 16> expected;
    int relocation;
    unsigned char original[16]{};
    unsigned char replacement[16]{};
    unsigned char* site = nullptr;
    unsigned char* bridge = nullptr;
    bool installed = false;
};
std::array<NativePatch, 7> g_native_patches{{
    {0x3662a9,6,{0x8b,0x8d,0xa8,0xfb,0xff,0xff},-1},
    {0x364864,8,{0xf3,0x0f,0x59,0x0d,0xcc,0xa4,0xba,0x00},4},
    {0x3684aa,6,{0x6a,0x00,0x6a,0x06,0x8b,0xcf},-1},
    {0x3678a6,8,{0xf3,0x0f,0x11,0x87,0x64,0x14,0x00,0x00},-1},
    {0x36f7fd,6,{0x8b,0x0d,0x90,0x16,0xc7,0x00},2},
    {0x369204,8,{0xf3,0x0f,0x10,0x95,0x80,0xfb,0xff,0xff},-1},
    {0x363570,5,{0x55,0x8b,0xec,0x6a,0xff},-1}
}};
unsigned char* g_native_code = nullptr;
HMODULE g_native_module_hold = nullptr;
bool g_native_hooks_installed = false;
volatile LONG g_native_hooks_active = 0;
thread_local unsigned g_native_eval_depth = 0;

struct NativeFrozenThreads {
    std::array<HANDLE, 256> handles{};
    std::size_t count = 0, suspended = 0;
    ~NativeFrozenThreads() {
        for (std::size_t i = suspended; i > 0; --i) ResumeThread(handles[i-1]);
        for (std::size_t i = 0; i < count; ++i) CloseHandle(handles[i]);
    }
    bool Acquire(std::uintptr_t image) {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snapshot == INVALID_HANDLE_VALUE) return false;
        THREADENTRY32 entry{}; entry.dwSize = sizeof(entry);
        BOOL more = Thread32First(snapshot, &entry);
        bool ok = more != FALSE;
        while (more) {
            if (entry.th32OwnerProcessID == GetCurrentProcessId() && entry.th32ThreadID != GetCurrentThreadId()) {
                if (count == handles.size()) { ok = false; break; }
                HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION,
                                           FALSE, entry.th32ThreadID);
                if (!thread) { ok = false; break; }
                handles[count++] = thread;
            }
            more = Thread32Next(snapshot, &entry);
        }
        CloseHandle(snapshot);
        if (!ok) return false;
        for (std::size_t i = 0; i < count; ++i) {
            if (SuspendThread(handles[i]) == DWORD(-1)) return false;
            ++suspended;
            CONTEXT context{}; context.ContextFlags = CONTEXT_CONTROL;
            if (!GetThreadContext(handles[i], &context)) return false;
            const auto ip = static_cast<std::uintptr_t>(context.Eip);
            if (ip >= image+0x363570 && ip < image+0x370600) return false;
            const auto bridge = reinterpret_cast<std::uintptr_t>(g_native_code);
            if (bridge && ip >= bridge && ip < bridge+4096) return false;
            // A thread anywhere in this module may be inside a callback that
            // will return to a bridge. Never free code under that stack.
            const auto module = reinterpret_cast<std::uintptr_t>(g_module);
            const auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(module);
            const auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(module+dos->e_lfanew);
            if (ip >= module && ip < module+nt->OptionalHeader.SizeOfImage &&
                context.Eip != 0) {
                // The normal worker waits in kernel32/ntdll while the game
                // thread performs the patch. Other agent execution is busy.
                return false;
            }
        }
        return true;
    }
};

void NativeEmitRel(unsigned char* at, unsigned char opcode, const void* target) {
    at[0] = opcode;
    const std::uint32_t displacement = static_cast<std::uint32_t>(
        reinterpret_cast<std::uintptr_t>(target)-reinterpret_cast<std::uintptr_t>(at+5));
    std::memcpy(at+1, &displacement, 4);
}

bool NativePatchWrite(NativePatch& patch, bool install) {
    const auto expected = install ? patch.original : patch.replacement;
    if (std::memcmp(patch.site, expected, patch.size) != 0) return false;
    DWORD protection = 0;
    if (!VirtualProtect(patch.site, patch.size, PAGE_EXECUTE_READWRITE, &protection)) return false;
    std::memcpy(patch.site, install ? patch.replacement : patch.original, patch.size);
    patch.installed = install;
    const BOOL flushed = FlushInstructionCache(GetCurrentProcess(), patch.site, patch.size);
    DWORD ignored = 0;
    const BOOL restored = VirtualProtect(patch.site, patch.size, protection, &ignored);
    return flushed && restored;
}

bool SnapshotNativeEvaluationCode(HMODULE image, std::vector<unsigned char>& snapshot) {
    constexpr std::uint32_t begin = 0x363570, end = 0x370600;
    const auto base = reinterpret_cast<std::uintptr_t>(image);
    if (image == nullptr) return false;
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 0x1000) return false;
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base+dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.SizeOfImage < end ||
        !IsReadableRange(reinterpret_cast<const void*>(base+begin), end-begin)) return false;
    // The patcher below checks the exact instruction bytes at every hook
    // site. Keep this snapshot only to detect concurrent code changes while
    // installing, not to whitelist the whole function body by a digest.
    snapshot.assign(reinterpret_cast<unsigned char*>(base+begin), reinterpret_cast<unsigned char*>(base+end));
    return true;
}

// Called only from the game dispatcher, after all overrides were removed.
bool RemoveNativeStatHooks() {
    InterlockedExchange(&g_native_hooks_active, 0);
    g_native_hooks_installed = false;
    if (g_native_eval_depth || InterlockedCompareExchange(&g_native_active_calls,0,0)) return false;
    const auto image = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    bool success = true;
    {
        NativeFrozenThreads frozen;
        if (g_native_code && !frozen.Acquire(image)) return false;
        if (InterlockedCompareExchange(&g_native_active_calls,0,0)) return false;
        for (auto& patch : g_native_patches)
            if (patch.installed && !NativePatchWrite(patch, false)) success = false;
    }
    if (!success) return false; // Keep bridges and module reference alive.
    g_native_hooks_installed = false;
    if (g_native_code) { VirtualFree(g_native_code, 0, MEM_RELEASE); g_native_code = nullptr; }
    if (g_native_module_hold) {
        const HMODULE hold = g_native_module_hold; g_native_module_hold = nullptr;
        FreeLibrary(hold); // The worker still owns the original module ref.
    }
    return true;
}

bool InstallNativeStatHooks(const ResolvedGameApi& api) {
    if (g_native_hooks_installed) {
        if (!InterlockedCompareExchange(&g_native_hooks_active,0,0)) return false;
        for (const auto& patch : g_native_patches)
            if (!patch.installed || !patch.site ||
                std::memcmp(patch.site,patch.replacement,patch.size) != 0) return false;
        return true;
    }
    if (g_native_code || g_native_eval_depth) return false;
    HMODULE module = GetModuleHandleW(nullptr);
    // If REPENTOGON (libzhl.dll) is present in the game process, defer to the
    // patchless persistent-property + EvaluateItems path to avoid hook clashes.
    if (GetModuleHandleW(L"libzhl.dll") != nullptr) return false;
    if (!HasPlusFixedLayoutEvidence(module) ||
        reinterpret_cast<std::uintptr_t>(api.evaluate_items) != reinterpret_cast<std::uintptr_t>(module)+0x363570)
        return false;
    const auto base = reinterpret_cast<std::uintptr_t>(module);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const std::uintptr_t preferred_base = nt->OptionalHeader.ImageBase != 0
        ? static_cast<std::uintptr_t>(nt->OptionalHeader.ImageBase)
        : static_cast<std::uintptr_t>(0x400000u);
    std::vector<unsigned char> evaluation_snapshot;
    if (!SnapshotNativeEvaluationCode(module,evaluation_snapshot)) return false;
    // Validate every site before allocating or touching any code.
    for (auto& patch : g_native_patches) {
        patch.site = reinterpret_cast<unsigned char*>(base+patch.rva);
        auto expected = patch.expected;
        if (patch.relocation >= 0) {
            std::uint32_t address = 0;
            std::memcpy(&address, expected.data()+patch.relocation, 4);
            address += static_cast<std::uint32_t>(base - preferred_base);
            std::memcpy(expected.data()+patch.relocation, &address, 4);
        }
        if (std::memcmp(patch.site, expected.data(), patch.size) != 0) return false;
        std::memcpy(patch.original, patch.site, patch.size);
    }
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            reinterpret_cast<LPCWSTR>(&NativeStatStage), &g_native_module_hold)) return false;
    g_native_code = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096, MEM_RESERVE|MEM_COMMIT, PAGE_READWRITE));
    if (!g_native_code) {
        FreeLibrary(g_native_module_hold); g_native_module_hold = nullptr;
        return false;
    }
    for (std::size_t index = 0; index < g_native_patches.size(); ++index) {
        auto& patch = g_native_patches[index];
        patch.bridge = g_native_code+index*256;
        auto out = patch.bridge;
        if (index < 6) {
            // pushfd/pushad; aligned FXSAVE; preserve pointer to saved GP state.
            // Callback edits only its intended float, then FPU/SSE/flags and
            // every other register are restored before original instructions.
            isaac_lens::native_stats::EmitStageBridge(out, 256, static_cast<unsigned>(index),
                patch.original, patch.size, reinterpret_cast<void*>(&NativeStatStage), patch.site+patch.size);
        } else {
            std::memcpy(out, patch.original, patch.size); out += patch.size;
            NativeEmitRel(out, 0xe9, patch.site+patch.size);
        }
        std::memset(patch.replacement, 0x90, patch.size);
        // rel32 is computed for its future location, not this data buffer.
        patch.replacement[0] = 0xe9;
        const void* destination = index < 6 ? patch.bridge : reinterpret_cast<void*>(&NativeEvaluateHook);
        const auto delta = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(destination)-
            reinterpret_cast<std::uintptr_t>(patch.site+5));
        std::memcpy(patch.replacement+1, &delta, 4);
    }
    DWORD previous = 0;
    bool ok = VirtualProtect(g_native_code, 4096, PAGE_EXECUTE_READ, &previous) &&
              FlushInstructionCache(GetCurrentProcess(), g_native_code, 4096);
    if (ok) {
        NativeFrozenThreads frozen;
        ok = frozen.Acquire(base);
        if (InterlockedCompareExchange(&g_native_active_calls,0,0)) ok = false;
        if (ok) {
            if (std::memcmp(reinterpret_cast<void*>(base+0x363570),evaluation_snapshot.data(),evaluation_snapshot.size()) != 0)
                ok=false;
            for (const auto& patch : g_native_patches)
                if (std::memcmp(patch.site, patch.original, patch.size) != 0) ok = false;
            if (ok) for (auto& patch : g_native_patches) {
                if (!NativePatchWrite(patch, true)) { ok = false; break; }
            }
            if (!ok) for (auto& patch : g_native_patches)
                if (patch.installed) NativePatchWrite(patch, false);
        }
    }
    if (!ok) { RemoveNativeStatHooks(); return false; }
    g_native_hooks_installed = true;
    InterlockedExchange(&g_native_hooks_active, 1);
    return true;
}
