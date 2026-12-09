// Replaces the legacy final-value delta reconciler. Single game-thread owner.
namespace ng = isaac_lens::native_stats;
ng::GainStore<> g_native_gains;
ResolvedGameApi g_native_api{};
struct NativeBinding { void* player = nullptr; ng::GroupKey group{}; };
std::array<NativeBinding, isaac_lens::kMaxPlayers*2> g_native_bindings{};
std::uintptr_t g_native_game = 0;
std::uint64_t g_native_epoch = 1;
int g_native_frame = -1;
void* g_native_capture_player = nullptr;
std::array<unsigned, 6> g_native_capture_hits{};
bool g_native_capture_failed = false;
volatile LONG g_native_active_calls = 0;
thread_local bool g_native_evaluation_allowed = false;

#ifndef ISAAC_LENS_NATIVE_BACKEND_TEST
#include "native_stat_hooks.inl"
#endif

int PropertyCacheFlag(DirectPropertyKind kind) {
    constexpr int flags[] = {1,2,8,4,1024,16};
    const auto index = static_cast<std::size_t>(kind);
    return index < 6 ? flags[index] : 0;
}
double PropertyShown(DirectPropertyKind kind, float value) {
    if (kind == DirectPropertyKind::fire_rate) return value > -0.999f ? 30.0/(value+1.0) : NAN;
    if (kind == DirectPropertyKind::range) return value/isaac_lens::kTearRangeInternalUnitsPerDisplayUnit;
    return value;
}
void ClearPropertyOverrideRecords() {
    g_native_gains.Clear(); g_native_bindings = {};
    g_native_game = 0; g_native_frame = -1; ++g_native_epoch;
}
bool HasActivePropertyOverrides() noexcept {
    return !g_native_gains.Empty();
}
void ClearSpeedOverrideRecords() {}
void UpdateSpeedOverrideContext(const ResolvedGameApi&, std::uintptr_t, std::uintptr_t, std::size_t) {}
void RestoreAllSpeedOverrides(const ResolvedGameApi&) {}

// Resolve live native relationships in either direction. Form type is only
// used to choose the native getter, never to identify the relationship owner.
int NativePartnerType(int type) {
    switch (type) {
    case 16: return 17; case 17: return 16;
    case 19: return 20; case 20: return 19;
    case 35: return 40; case 40: return 35;
    default: return -1;
    }
}
std::size_t MinReadablePlayerSpan(const ResolvedGameApi& api) {
    std::size_t span = 0x1000;
    for (unsigned k = 0; k < 6; ++k) {
        const int off = PropertyOffset(api, static_cast<DirectPropertyKind>(k));
        if (off > 0 && static_cast<std::size_t>(off) + sizeof(float) > span) {
            span = static_cast<std::size_t>(off) + sizeof(float);
        }
    }
    return span;
}
void* RelatedPropertyPlayer(const ResolvedGameApi& api, void* player) {
    if (!player || !api.get_player_type) return nullptr;
    const std::size_t min_span = MinReadablePlayerSpan(api);
    __try {
        const int type = api.get_player_type(player);
        const bool forms = type == 16 || type == 17;
        const bool twins = type == 19 || type == 20 || type == 35 || type == 40;
        const auto getter = forms ? api.get_sub_player : twins ? api.get_other_twin : nullptr;
        if (!getter) return nullptr;
        void* other = getter(player);
        if (!other || other == player || !IsReadableRange(other, min_span)) return nullptr;
        const int other_type = api.get_player_type(other);
        if (forms && other_type == NativePartnerType(type)) return other;
        if (forms && other_type == type) {
            // During an in-place form exchange, trust only an already verified
            // native link with identical entities, never pair arbitrary types.
            const auto key = ng::GroupKey::Make(g_native_epoch,reinterpret_cast<std::uintptr_t>(player),
                                                reinterpret_cast<std::uintptr_t>(other));
            for (const auto& binding:g_native_bindings)
                if (binding.player == player && binding.group == key) return other;
        }
        if (twins && other_type == NativePartnerType(type) && getter(other) == player) return other;
    } __except(EXCEPTION_EXECUTE_HANDLER) {}
    return nullptr;
}

bool SyncNativePropertyGroups(const ResolvedGameApi& api, std::uintptr_t game) {
    std::array<void*, isaac_lens::kMaxPlayers*2> players{};
    std::array<NativeBinding, isaac_lens::kMaxPlayers*2> bindings{};
    std::array<ng::GroupKey, isaac_lens::kMaxPlayers*2> groups{};
    std::size_t count = 0;
    int frame = -1;
    const std::size_t min_span = MinReadablePlayerSpan(api);
    __try {
        if (!game || !api.players_offset ||
            !IsReadableRange(reinterpret_cast<void*>(game+api.players_offset), 8)) return false;
#ifdef ISAAC_LENS_NATIVE_BACKEND_TEST
        if (!api.get_player_type) return false;
#endif
        if (api.get_game_frame_count) frame = api.get_game_frame_count(reinterpret_cast<void*>(game));
        auto first = *reinterpret_cast<std::uintptr_t*>(game+api.players_offset);
        auto last = *reinterpret_cast<std::uintptr_t*>(game+api.players_offset+4);
        if (last < first || (last-first)%4 || (last-first)/4 > isaac_lens::kMaxPlayers ||
            (last != first && (!first || !IsReadableRange(reinterpret_cast<void*>(first), last-first)))) return false;
        for (auto at = first; at < last; at += 4) {
            void* p = *reinterpret_cast<void**>(at);
            if (!p || !IsReadableRange(p, min_span)) return false;
            if (std::find(players.begin(), players.begin()+count, p) == players.begin()+count) players[count++] = p;
            void* other = RelatedPropertyPlayer(api, p);
            if (other && std::find(players.begin(), players.begin()+count, other) == players.begin()+count) players[count++] = other;
        }
        if ((g_native_game && g_native_game != game) ||
            (frame >= 0 && g_native_frame >= 0 && frame < g_native_frame)) ClearPropertyOverrideRecords();
        g_native_game = game; g_native_frame = frame;
        for (std::size_t i = 0; i < count; ++i) {
            void* other = RelatedPropertyPlayer(api, players[i]);
            if (!other) for (std::size_t j = 0; j < count; ++j)
                if (RelatedPropertyPlayer(api, players[j]) == players[i]) { other = players[j]; break; }
            // A transient missing partner is not a new single-player identity.
            const int type = api.get_player_type ? api.get_player_type(players[i]) : -1;
            if (!other && NativePartnerType(type) >= 0) return false;
            groups[i] = ng::GroupKey::Make(g_native_epoch, reinterpret_cast<std::uintptr_t>(players[i]),
                                          reinterpret_cast<std::uintptr_t>(other));
            bindings[i] = {players[i], groups[i]};
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
    g_native_bindings = bindings;
    g_native_gains.Retain(std::span<const ng::GroupKey>(groups.data(), count));
    return true;
}
ng::GroupKey NativeGroupFor(void* player) {
    for (const auto& binding : g_native_bindings) if (binding.player == player) return binding.group;
    return {};
}
std::uint32_t NativePropertyPinMask(void* player) {
    const auto group = NativeGroupFor(player);
    std::uint32_t mask = 0;
    for (unsigned i = 0; i < 6; ++i) {
        const auto setting = g_native_gains.Find(group, static_cast<ng::Stat>(i));
        if (setting && setting->mode == ng::Mode::pinned) mask |= 1u << i;
    }
    return mask;
}
void ApplyNativeFinalPins(void* player) {
    const auto group = NativeGroupFor(player);
    for (unsigned i = 0; i < 6; ++i) {
        const auto setting = g_native_gains.Find(group, static_cast<ng::Stat>(i));
        if (!setting || setting->mode != ng::Mode::pinned) continue;
        const auto kind = static_cast<DirectPropertyKind>(i);
        float desired = 0, current = 0;
        if (PropertyInternalFromDisplay(kind, static_cast<int>(std::lround(setting->pinned_display*100)), desired) &&
            ReadPlayerFloat(player, PropertyOffset(g_native_api, kind), current) && current != desired)
            WritePlayerFloat(player, PropertyOffset(g_native_api, kind), desired);
    }
}

void __stdcall NativeStatStage(unsigned kind, NativeSavedRegisters* regs, unsigned char* fx) {
    if (kind >= 6 || !g_native_evaluation_allowed || !InterlockedCompareExchange(&g_native_hooks_active,0,0) ||
        GetCurrentThreadId() != static_cast<DWORD>(InterlockedCompareExchange(&g_dispatch_thread_id,0,0))) return;
    __try {
        void* player = reinterpret_cast<void*>(regs->edi);
        if (kind == 0) player = *reinterpret_cast<void**>(regs->ebp-0x458);
        if (kind == 1) player = reinterpret_cast<void*>(regs->eax);
        const auto group = NativeGroupFor(player);
        if (!group.Valid()) { if (g_native_capture_player) g_native_capture_failed = true; return; }
        if (player == g_native_capture_player) ++g_native_capture_hits[kind];
        const auto setting = g_native_gains.Find(group, static_cast<ng::Stat>(kind));
        if (!setting || setting->mode == ng::Mode::disabled || setting->gain == 0) return;
        float* value = nullptr;
        if (kind == 0) {
            // This build uses the damage field as its pre-formula accumulator.
            if (regs->esi != reinterpret_cast<std::uintptr_t>(player)+0x1470) {
                g_native_capture_failed = true; return;
            }
            value = reinterpret_cast<float*>(regs->esi);
        } else if (kind == 1) value = reinterpret_cast<float*>(fx+176); // saved XMM1
        else if (kind == 3) value = reinterpret_cast<float*>(fx+160); // saved XMM0 before store
        else value = reinterpret_cast<float*>(reinterpret_cast<std::uintptr_t>(player)+
                                                PropertyOffset(g_native_api, static_cast<DirectPropertyKind>(kind)));
        const double next = static_cast<double>(*value)+setting->gain;
        if (!std::isfinite(next) || std::abs(next) > 1e7) { g_native_capture_failed = true; return; }
        *value = static_cast<float>(next);
    } __except(EXCEPTION_EXECUTE_HANDLER) { g_native_capture_failed = true; }
}

void __fastcall NativeEvaluateHook(void* player, void*) {
    using Evaluate = void(__thiscall*)(void*);
    const auto original = reinterpret_cast<Evaluate>(g_native_patches[6].bridge);
    InterlockedIncrement(&g_native_active_calls);
    ++g_native_eval_depth;
    const bool previous_allowed = g_native_evaluation_allowed;
    __try {
        const bool ours = GetCurrentThreadId() == static_cast<DWORD>(InterlockedCompareExchange(&g_dispatch_thread_id,0,0));
        const bool active = ours && InterlockedCompareExchange(&g_native_hooks_active,0,0);
        g_native_evaluation_allowed = active && previous_allowed;
        if (active && g_native_eval_depth == 1) {
            const auto game = g_native_api.game_global ? *g_native_api.game_global : 0;
            g_native_evaluation_allowed = game && SyncNativePropertyGroups(g_native_api, game);
        }
        original(player);
        if (g_native_evaluation_allowed) ApplyNativeFinalPins(player);
    } __finally {
        g_native_evaluation_allowed = previous_allowed;
        --g_native_eval_depth;
        InterlockedDecrement(&g_native_active_calls);
    }
}

bool NativeEvaluateProtected(const ResolvedGameApi& api, void* player, int flags) {
    __try { api.add_cache_flags(player, flags); api.evaluate_items(player); return true; }
    __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool NativeEvaluate(const ResolvedGameApi& api, void* player, int flags) {
    if (!player) return false;
    if (api.add_cache_flags && api.evaluate_items) {
        return NativeEvaluateProtected(api, player, flags);
    }
#ifndef ISAAC_LENS_NATIVE_BACKEND_TEST
    if (api.console_run_command && api.console_offset >= 0 && api.game_global && *api.game_global != 0) {
        const auto game = *api.game_global;
        if (api.players_offset && IsReadableRange(reinterpret_cast<void*>(game + api.players_offset), 8)) {
            const auto first = *reinterpret_cast<std::uintptr_t*>(game + api.players_offset);
            const auto last = *reinterpret_cast<std::uintptr_t*>(game + api.players_offset + 4);
            for (std::size_t idx = 0; first + idx * 4 < last && idx < isaac_lens::kMaxPlayers; ++idx) {
                if (*reinterpret_cast<void**>(first + idx * 4) == player) {
                    char cmd[128]{};
                    std::snprintf(cmd, sizeof(cmd),
                        "l local p=Isaac.GetPlayer(%u); if p then p:AddCacheFlags(%d); p:EvaluateItems() end",
                        static_cast<unsigned>(idx), flags);
                    return InvokeInvisibleConsoleCommandNoOutput(api, reinterpret_cast<void*>(game), player, cmd);
                }
            }
        }
    }
#endif
    return false;
}

void UpdatePropertyOverrideContext(const ResolvedGameApi& api, std::uintptr_t game, std::uintptr_t, std::size_t) {
    if (g_native_gains.Empty()) return;
    if (!game) { ClearPropertyOverrideRecords(); return; }
    if (!SyncNativePropertyGroups(api, game)) return;
    // Only explicit locks use snapshot enforcement. Ordinary gains are applied
    // exclusively inside native evaluation, without inventory polling/writes.
    for (const auto& binding : g_native_bindings) if (binding.player) ApplyNativeFinalPins(binding.player);
}

bool TryRestoreNativePropertyOverrides(const ResolvedGameApi& api) {
    if (g_native_eval_depth || g_native_capture_player) return false;
    // A read-only/partially resolved session has no stat gains to restore.
    // Do not trap its unload forever waiting for an optional player-type API.
    if (g_native_gains.Empty()) { ClearPropertyOverrideRecords(); return true; }
    const auto game = api.game_global ? *api.game_global : 0;
    if (game) {
        if (!SyncNativePropertyGroups(api, game)) return false;
        std::array<int, isaac_lens::kMaxPlayers*2> flags{};
        for (std::size_t i = 0; i < g_native_bindings.size(); ++i) {
            const auto& binding = g_native_bindings[i];
            if (!binding.player) continue;
            for (unsigned kind = 0; kind < 6; ++kind) {
                const auto setting = g_native_gains.Find(binding.group, static_cast<ng::Stat>(kind));
                if (setting && setting->mode != ng::Mode::disabled) flags[i] |= PropertyCacheFlag(static_cast<DirectPropertyKind>(kind));
            }
        }
        const auto previous = g_native_gains;
        g_native_gains.Clear();
        const auto bindings = g_native_bindings;
        bool restored = true;
        for (std::size_t i = 0; i < bindings.size(); ++i)
            if (flags[i]) restored = NativeEvaluate(api, bindings[i].player, flags[i]) && restored;
        if (!restored) {
            // Keep the sources available for retry; do not discard the only
            // record of an override whose removal has not completed.
            g_native_gains = previous;
            for (std::size_t i = 0; i < bindings.size(); ++i)
                if (flags[i]) NativeEvaluate(api, bindings[i].player, flags[i]);
            return false;
        }
    }
    ClearPropertyOverrideRecords();
    return true;
}
void RestoreAllPropertyOverrides(const ResolvedGameApi& api) {
    TryRestoreNativePropertyOverrides(api);
}

DWORD EditRelatedProperties(const ResolvedGameApi& api, void* player, DirectPropertyKind kind,
                            int value, bool pinned, bool restore, int& before, int& after) {
    if (g_native_eval_depth || g_native_capture_player) return ERROR_BUSY;
#ifdef ISAAC_LENS_NATIVE_BACKEND_TEST
    if (!api.evaluate_items || !api.add_cache_flags || !api.get_player_type) return ERROR_NOT_SUPPORTED;
#else
    const bool has_eval = (api.evaluate_items && api.add_cache_flags) ||
                          (api.console_run_command && api.console_offset >= 0);
    if (!has_eval) return ERROR_NOT_SUPPORTED;
#endif
    const auto game = api.game_global ? *api.game_global : 0;
    if (!SyncNativePropertyGroups(api, game)) return ERROR_INVALID_DATA;
    const auto group = NativeGroupFor(player);
    if (!group.Valid()) return ERROR_INVALID_DATA;
    const auto stat = static_cast<ng::Stat>(kind);
    if (static_cast<unsigned>(kind) >= 6) return ERROR_INVALID_PARAMETER;
    float original_value = 0, desired = 0;
    if (!ReadPlayerFloat(player, PropertyOffset(api,kind), original_value) ||
        !PropertyDisplayFromInternal(kind, original_value, before)) return ERROR_INVALID_DATA;
    if (!restore && !PropertyInternalFromDisplay(kind, value, desired)) return ERROR_INVALID_PARAMETER;
    g_native_api = api;
    if (!InstallNativeStatHooks(api)) {
        // Patchless fallback for Repentance 1.7.x, non-1.9.7.17 patches, and
        // REPENTOGON environments: write to the verified Player property field
        // and use native AddCacheFlags + EvaluateItems for clean restoration.
        const auto previous_fallback = g_native_gains;
        const int cache_flags = PropertyCacheFlag(kind);
        if (restore) {
            if (!g_native_gains.Commit(group, stat, ng::Setting{})) return ERROR_NOT_ENOUGH_MEMORY;
            bool ok = true;
            for (const auto& b : g_native_bindings)
                if (b.player && b.group == group && b.player != player)
                    ok = NativeEvaluate(api, b.player, cache_flags) && ok;
            ok = NativeEvaluate(api, player, cache_flags) && ok;
            float actual_restored = 0;
            if (!ok || !ReadPlayerFloat(player, PropertyOffset(api, kind), actual_restored) ||
                !PropertyDisplayFromInternal(kind, actual_restored, after)) {
                g_native_gains = previous_fallback;
                for (const auto& b : g_native_bindings)
                    if (b.player && b.group == group) ApplyNativeFinalPins(b.player);
                return ERROR_INVALID_DATA;
            }
            return ERROR_SUCCESS;
        }
        // In patchless mode, any subsequent game-side EvaluateItems would
        // overwrite an unpinned field; keep the override in pinned mode so it
        // survives room/item updates until the user restores or unloads.
        (void)pinned;
        if (!g_native_gains.Commit(group, stat, ng::Setting{ng::Mode::pinned, 0.0, value / 100.0}))
            return ERROR_NOT_ENOUGH_MEMORY;
        for (const auto& b : g_native_bindings)
            if (b.player && b.group == group) ApplyNativeFinalPins(b.player);
        float actual_written = 0;
        if (!ReadPlayerFloat(player, PropertyOffset(api, kind), actual_written) ||
            !PropertyDisplayFromInternal(kind, actual_written, after) || after != value) {
            g_native_gains = previous_fallback;
            NativeEvaluate(api, player, cache_flags);
            return ERROR_INVALID_DATA;
        }
        return ERROR_SUCCESS;
    }
    const auto previous = g_native_gains;
    const auto found = g_native_gains.Find(group, stat);
    const ng::Setting prior = found ? *found : ng::Setting{};
    const int flags = PropertyCacheFlag(kind);
    const auto bindings = g_native_bindings;
    auto evaluate_group = [&](bool verify_stages = false) {
        bool ok = true;
        auto evaluate_one = [&](void* target) {
            if (verify_stages) {
                g_native_capture_player = target;
                g_native_capture_hits = {};
                g_native_capture_failed = false;
            }
            const bool evaluated = NativeEvaluate(api,target,flags);
            g_native_capture_player = nullptr;
            float result = 0;
            const bool read = ReadPlayerFloat(target,PropertyOffset(api,kind),result);
            return evaluated && read && std::isfinite(PropertyShown(kind,result)) &&
                (!verify_stages || (!g_native_capture_failed &&
                 g_native_capture_hits[static_cast<unsigned>(kind)] == 1));
        };
        // Evaluate the selected body last for authoritative command readback;
        // the game's own twin speed reconciliation remains enabled.
        for (const auto& b : bindings) if (b.player && b.group == group && b.player != player)
            ok = evaluate_one(b.player) && ok;
        return evaluate_one(player) && ok;
    };
    auto rollback = [&]() {
        g_native_capture_player = nullptr;
        g_native_gains = previous;
        // Rebuild from the previous sources, not from stale final-value copies.
        return evaluate_group();
    };
    if (restore || pinned) {
        const auto setting = restore ? ng::Setting{} : ng::Setting{ng::Mode::pinned, prior.gain, value/100.0};
        if (!g_native_gains.Commit(group,stat,setting)) return ERROR_NOT_ENOUGH_MEMORY;
        if (!evaluate_group()) { const bool ok = rollback(); return ok ? ERROR_INVALID_DATA : ERROR_PARTIAL_COPY; }
    } else {
        // Calibration executes native cache evaluation; no synthetic character
        // formulas are used. Other mods' arbitrary callback side effects cannot
        // be rolled back. Bound work tightly and never modify inventory or RNG.
        ng::SolveOptions options{-100000,100000,prior.gain,1,0.004,32};
        if (kind == DirectPropertyKind::range) { options.first_step = 40; }
        const ULONGLONG calibration_started = GetTickCount64();
        auto evaluate = [&](double gain) -> std::optional<double> {
            if (GetTickCount64()-calibration_started > 750) return std::nullopt;
            if (!g_native_gains.Commit(group,stat,{ng::Mode::gain,gain,0})) return std::nullopt;
            const bool ok = evaluate_group(true);
            float result = 0;
            if (!ok ||
                !ReadPlayerFloat(player,PropertyOffset(api,kind),result)) return std::nullopt;
            const double shown = PropertyShown(kind,result);
            return std::isfinite(shown) ? std::optional<double>(shown) : std::nullopt;
        };
        const auto solved = ng::SolveGain(value/100.0, options, evaluate);
        if (!solved.Matched()) {
            const bool restored = rollback();
            return !restored ? ERROR_PARTIAL_COPY : solved.status == ng::SolveStatus::unreachable ? ERROR_INVALID_PARAMETER : ERROR_INVALID_DATA;
        }
        // The successful sample is already the committed source and readback.
    }
    float actual = 0;
    if (!ReadPlayerFloat(player,PropertyOffset(api,kind),actual) ||
        !PropertyDisplayFromInternal(kind,actual,after) || (!restore && after != value)) {
        const bool ok = rollback(); return ok ? ERROR_INVALID_DATA : ERROR_PARTIAL_COPY;
    }
    return ERROR_SUCCESS;
}
