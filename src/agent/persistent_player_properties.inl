// Included in dllmain's anonymous namespace after native field helpers.
// All access occurs on the game window thread. No worker writes Player data.
struct PersistentProperty {
    void* player = nullptr;
    int player_type = -1;
    DirectPropertyKind kind{};
    float base = 0;
    float applied = 0;
    double delta = 0;
    int target = 0;
    bool pinned = false;
    std::uint64_t inventory_signature = 0;
};
constexpr std::size_t kPersistentCapacity = isaac_lens::kMaxPlayers * 2 *
    static_cast<std::size_t>(DirectPropertyKind::count);
std::array<PersistentProperty, kPersistentCapacity> g_persistent{};
std::uintptr_t g_persistent_game = 0;
int g_persistent_frame = -1;

std::uint64_t PropertyInventorySignature(const ResolvedGameApi& api, void* player) {
    std::uint64_t hash = 1469598103934665603ull;
    if (api.get_collectible_num) {
        for (int id = 1; id <= static_cast<int>(isaac_lens::kMaxCollectibleTypes); ++id) {
            hash ^= static_cast<std::uint32_t>(api.get_collectible_num(player, id, true));
            hash *= 1099511628211ull;
        }
    }
    return hash;
}

double PropertyShown(DirectPropertyKind kind, float value) {
    if (kind == DirectPropertyKind::fire_rate)
        return value > -0.999f ? 30.0 / (value + 1.0) : NAN;
    if (kind == DirectPropertyKind::range)
        return value / isaac_lens::kTearRangeInternalUnitsPerDisplayUnit;
    return value;
}

int PropertyCacheFlag(DirectPropertyKind kind) {
    switch (kind) {
    case DirectPropertyKind::damage: return 1;
    case DirectPropertyKind::fire_rate: return 2;
    case DirectPropertyKind::shot_speed: return 4;
    case DirectPropertyKind::range: return 8;
    case DirectPropertyKind::move_speed: return 16;
    case DirectPropertyKind::luck: return 1024;
    default: return 0;
    }
}

bool NativeEvaluate(const ResolvedGameApi& api, void* player, int flags) {
    if (!api.add_cache_flags || !api.evaluate_items || !player) return false;
    __try {
        api.add_cache_flags(player, flags);
        api.evaluate_items(player);
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void* RelatedPropertyPlayer(const ResolvedGameApi& api, void* player) {
    if (!player || !api.get_player_type) return nullptr;
    __try {
        const int type = api.get_player_type(player);
        const bool forgotten = type == 16 || type == 17;
        const bool twins = type == 19 || type == 20;
        const auto getter = forgotten ? api.get_sub_player : twins ? api.get_other_twin : nullptr;
        if (!getter) return nullptr;
        void* other = getter(player);
        if (!other || other == player || !IsReadableRange(other, 0x2100)) return nullptr;
        const int other_type = api.get_player_type(other);
        // Forgotten owns its Soul through a one-way GetSubPlayer link.
        // The Soul's GetSubPlayer is null in the supported native build.
        // Twins, by contrast, have reciprocal GetOtherTwin links.
        if ((forgotten && other_type == (type == 16 ? 17 : 16)) ||
            (twins && other_type == (type == 19 ? 20 : 19))) {
            if (forgotten || getter(other) == player) return other;
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    return nullptr;
}

struct LivePropertyPlayers {
    std::array<void*, isaac_lens::kMaxPlayers * 2> players{};
    std::size_t size = 0;
    bool Contains(void* p) const {
        return std::find(players.begin(), players.begin() + size, p) != players.begin() + size;
    }
    void Add(void* p) {
        if (p && !Contains(p) && size < players.size()) players[size++] = p;
    }
};

LivePropertyPlayers LivePlayers(const ResolvedGameApi& api, std::uintptr_t game) {
    LivePropertyPlayers result;
    __try {
        if (!game || !IsReadableRange(reinterpret_cast<void*>(game + 0x1BAA8), 8)) return result;
        const auto first = *reinterpret_cast<const std::uintptr_t*>(game + 0x1BAA8);
        const auto last = *reinterpret_cast<const std::uintptr_t*>(game + 0x1BAAC);
        if (!first || last < first || (last-first) % sizeof(void*) != 0 ||
            (last-first)/sizeof(void*) > isaac_lens::kMaxPlayers ||
            !IsReadableRange(reinterpret_cast<void*>(first), last-first)) return result;
        for (auto at = first; at < last; at += sizeof(void*)) {
            void* p = *reinterpret_cast<void* const*>(at);
            if (!p || !IsReadableRange(p, 0x2100)) continue;
            result.Add(p);
            result.Add(RelatedPropertyPlayer(api, p));
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) { result.size = 0; }
    return result;
}

void ClearPropertyOverrideRecords() {
    g_persistent = {};
    g_persistent_game = 0;
    g_persistent_frame = -1;
}
// Speed now participates in the same six-property transaction and evaluation.
void ClearSpeedOverrideRecords() {}
void UpdateSpeedOverrideContext(const ResolvedGameApi&, std::uintptr_t, std::uintptr_t, std::size_t) {}
void RestoreAllSpeedOverrides(const ResolvedGameApi&) {}

bool ReconcilePropertyPlayerImpl(const ResolvedGameApi& api, void* player, bool force) {
    int flags = 0;
    bool changed = force;
    const bool tracked = std::any_of(g_persistent.begin(), g_persistent.end(),
        [player](const auto& r) { return r.player == player; });
    if (!tracked) return true;
    const auto signature = PropertyInventorySignature(api, player);
    for (const auto& r : g_persistent) {
        if (r.player != player) continue;
        float current = 0;
        if (!ReadPlayerFloat(player, PropertyOffset(api, r.kind), current)) return false;
        if (std::fabs(current - r.applied) > 0.0005f) changed = true;
        // A pickup can recalculate the native value to exactly the previous
        // edited value. Equality alone must not swallow that pickup's bonus.
        if (signature != r.inventory_signature) changed = true;
        flags |= PropertyCacheFlag(r.kind);
    }
    if (!flags || !changed) return true;
    // Rebuild the game's native baseline once, rather than guessing whether
    // a changed value already includes our delta. Repeated snapshots are inert.
    for (const auto& r : g_persistent) {
        if (r.player == player && !WritePlayerFloat(player, PropertyOffset(api, r.kind), r.base)) return false;
    }
    if (!NativeEvaluate(api, player, flags)) return false;
    for (auto& r : g_persistent) {
        if (r.player != player) continue;
        float base = 0;
        if (!ReadPlayerFloat(player, PropertyOffset(api, r.kind), base)) return false;
        r.base = base;
        const double shown = r.pinned ? r.target / 100.0 : PropertyShown(r.kind, base) + r.delta;
        if (!std::isfinite(shown)) return false;
        // Preserve the established editing bounds; never write NaN/negative
        // attack intervals when a pickup pushes an edited rate past the cap.
        double bounded = std::clamp(shown, -100000.0, 100000.0);
        if (r.kind == DirectPropertyKind::fire_rate) bounded = std::clamp(bounded, 0.01, 30.0);
        if (r.kind == DirectPropertyKind::move_speed) bounded = std::clamp(bounded, 0.1, 5.0);
        float desired = 0;
        if (!PropertyInternalFromDisplay(r.kind, static_cast<int>(std::lround(bounded*100)), desired) ||
            !WritePlayerFloat(player, PropertyOffset(api, r.kind), desired)) return false;
        r.applied = desired;
        r.inventory_signature = signature;
    }
    return true;
}

bool ReconcilePropertyPlayer(const ResolvedGameApi& api, void* player, bool force = false) {
    const auto previous = g_persistent;
    std::array<float, static_cast<std::size_t>(DirectPropertyKind::count)> values{};
    for (std::size_t i = 0; i < values.size(); ++i)
        if (!ReadPlayerFloat(player, PropertyOffset(api, static_cast<DirectPropertyKind>(i)), values[i])) return false;
    if (ReconcilePropertyPlayerImpl(api, player, force)) return true;
    g_persistent = previous;
    for (std::size_t i = 0; i < values.size(); ++i)
        WritePlayerFloat(player, PropertyOffset(api, static_cast<DirectPropertyKind>(i)), values[i]);
    return false;
}

void UpdatePropertyOverrideContext(const ResolvedGameApi& api, std::uintptr_t game,
                                   std::uintptr_t, std::size_t) {
    const int frame = game && api.get_game_frame_count ? api.get_game_frame_count(reinterpret_cast<void*>(game)) : -1;
    if (!game || (g_persistent_game && g_persistent_game != game) ||
        (frame >= 0 && g_persistent_frame >= 0 && frame < g_persistent_frame)) {
        // Discard without touching stale pointers from another run.
        ClearPropertyOverrideRecords();
    }
    g_persistent_game = game;
    g_persistent_frame = frame;
    const auto live = LivePlayers(api, game);
    for (auto& r : g_persistent) {
        if (!r.player) continue;
        if (!live.Contains(r.player) || !api.get_player_type || api.get_player_type(r.player) != r.player_type) r = {};
    }
    for (std::size_t i = 0; i < live.size; ++i) {
        if (!ReconcilePropertyPlayer(api, live.players[i])) {
            for (auto& r : g_persistent) if (r.player == live.players[i]) r = {};
        }
    }
}

void RestoreAllPropertyOverrides(const ResolvedGameApi& api) {
    const auto game = api.game_global ? *api.game_global : 0;
    const auto live = LivePlayers(api, game);
    const int frame = game && api.get_game_frame_count ? api.get_game_frame_count(reinterpret_cast<void*>(game)) : -1;
    if (game == g_persistent_game && (frame < 0 || g_persistent_frame < 0 || frame >= g_persistent_frame)) {
        for (std::size_t i = 0; i < live.size; ++i) {
            int flags = 0;
            for (const auto& r : g_persistent) {
                if (r.player != live.players[i] || api.get_player_type(r.player) != r.player_type) continue;
                WritePlayerFloat(r.player, PropertyOffset(api, r.kind), r.base);
                flags |= PropertyCacheFlag(r.kind);
            }
            if (flags) NativeEvaluate(api, live.players[i], flags);
        }
    }
    ClearPropertyOverrideRecords();
}

DWORD EditRelatedProperties(const ResolvedGameApi& api, void* player,
    DirectPropertyKind kind, int value, bool pinned, bool restore, int& before, int& after) {
    if (!api.evaluate_items || !api.add_cache_flags || !api.get_player_type) return ERROR_NOT_SUPPORTED;
    const auto game = api.game_global ? *api.game_global : 0;
    UpdatePropertyOverrideContext(api, game, 0, 0);
    const auto live = LivePlayers(api, game);
    if (!live.Contains(player)) return ERROR_INVALID_DATA;
    const int type = api.get_player_type(player);
    void* other = RelatedPropertyPlayer(api, player);
    if (!other && type == 17) {
        // Resolve the inverse from the authoritative live list, never by
        // scanning arbitrary memory or guessing the adjacent coop slot.
        for (std::size_t i = 0; i < live.size; ++i) {
            void* candidate = live.players[i];
            if (api.get_player_type(candidate) == 16 &&
                RelatedPropertyPlayer(api, candidate) == player) {
                other = candidate;
                break;
            }
        }
    }
    if ((type == 16 || type == 17 || type == 19 || type == 20) && !other) return ERROR_NOT_SUPPORTED;
    void* targets[] = {player, other};
    const auto previous = g_persistent;
    std::array<float, 2> old{};
    std::array<std::array<float, static_cast<std::size_t>(DirectPropertyKind::count)>, 2> rollback_values{};
    std::array<PersistentProperty*, 2> records{};
    float desired = 0;
    if (!restore && !PropertyInternalFromDisplay(kind, value, desired)) return ERROR_INVALID_PARAMETER;
    const auto offset = PropertyOffset(api, kind);
    for (int i = 0; i < 2; ++i) {
        if (!targets[i]) continue;
        if (!live.Contains(targets[i]) || !ReadPlayerFloat(targets[i], offset, old[i])) return ERROR_INVALID_DATA;
        for (std::size_t k = 0; k < rollback_values[i].size(); ++k)
            if (!ReadPlayerFloat(targets[i], PropertyOffset(api, static_cast<DirectPropertyKind>(k)), rollback_values[i][k]))
                return ERROR_INVALID_DATA;
        for (auto& r : g_persistent) if (r.player == targets[i] && r.kind == kind) { records[i] = &r; break; }
        if (!records[i] && !restore) {
            for (auto& r : g_persistent) if (!r.player && &r != records[0]) { records[i] = &r; break; }
            if (!records[i]) return ERROR_NOT_ENOUGH_MEMORY;
        }
    }
    if (!PropertyDisplayFromInternal(kind, old[0], before)) return ERROR_INVALID_DATA;
    bool ok = true;
    for (int i = 0; i < 2; ++i) {
        if (!targets[i] || !records[i]) continue;
        auto& r = *records[i];
        if (restore) {
            ok = WritePlayerFloat(targets[i], offset, r.base) && ok;
            r = {};
            ok = NativeEvaluate(api, targets[i], PropertyCacheFlag(kind)) && ok;
            // Reapply any other edited stats affected by coupled cache logic.
            ok = ReconcilePropertyPlayer(api, targets[i]) && ok;
        } else {
            if (!r.player) { r.player = targets[i]; r.kind = kind; r.base = old[i]; r.player_type = api.get_player_type(targets[i]); }
            r.delta = value / 100.0 - PropertyShown(kind, r.base);
            r.target = value;
            r.pinned = pinned;
            r.inventory_signature = PropertyInventorySignature(api, targets[i]);
            r.applied = desired;
            ok = WritePlayerFloat(targets[i], offset, desired) && ok;
        }
        float actual = 0;
        int display = 0;
        ok = ReadPlayerFloat(targets[i], offset, actual) && PropertyDisplayFromInternal(kind, actual, display) && ok;
        if (!restore) ok = display == value && ok;
        if (i == 0) after = display;
    }
    if (restore && !records[0]) after = before;
    if (!ok) {
        g_persistent = previous;
        bool rollback = true;
        for (int i = 0; i < 2; ++i) if (targets[i])
            for (std::size_t k = 0; k < rollback_values[i].size(); ++k)
                rollback = WritePlayerFloat(targets[i], PropertyOffset(api, static_cast<DirectPropertyKind>(k)), rollback_values[i][k]) && rollback;
        return rollback ? ERROR_INVALID_DATA : ERROR_PARTIAL_COPY;
    }
    return ERROR_SUCCESS;
}
