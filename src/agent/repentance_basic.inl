// Repentance 1.7.9b adapter upgraded with dynamic capability enrichment.
// Checks the native functions and object-field accessors it calls, then safely
// layers dynamic Lua/ABI-verified capabilities (God Mode, Stats/Speed, Slots,
// Extra Lives, Pedestal/Enemy Spawn) so 1.7.9b enjoys full parity where valid.
bool HasRepentanceBasicLayout(HMODULE image) {
    const auto base = reinterpret_cast<const unsigned char*>(image);
    if (!base) return false;
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 0x1000) return false;
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC ||
        nt->OptionalHeader.SizeOfImage <= 0x7fd660) return false;
    struct Check { std::uint32_t rva; const char* bytes; std::size_t length; };
    static constexpr Check checks[] = {
        {0x23f0, "\x8b\x81\x90\x81\x01\x00\xc3", 7},
        {0x22da0, "\x8b\x81\x0c\x13\x00\x00\xc3", 7},
        {0x27770, "\x8b\x81\x94\x81\x01\x00\xc3", 7},
        {0x19fec0, "\x8b\x81\x98\x81\x01\x00\xc3", 7},
        {0x866f0, "\x8b\x81\xb8\x12\x00\x00\xc3", 7},
        {0x238fd0, "\x8b\x81\xb4\x12\x00\x00\xc3", 7},
        {0x19ff70, "\x8b\x81\xac\x12\x00\x00\xc3", 7},
        {0x1ef440, "\x8b\x81\x94\x12\x00\x00\xc3", 7},
        {0x2b1be0, "\x8b\x81\x90\x12\x00\x00\xc3", 7},
        {0x1ef450, "\x8b\x81\x9c\x12\x00\x00\xc3", 7},
        {0x33b3b0, "\x55\x8b\xec\x83\xe4\xf8\x83\xec", 8},
        {0x32b260, "\x55\x8b\xec\x6a\xff\x68", 6},
        {0x356580, "\x55\x8b\xec\x83\xec\x2c", 6},
        {0x325740, "\x55\x8b\xec\x83\xec\x08\x53\x56", 8},
        {0x325810, "\x55\x8b\xec\x83\xe4\xf8\x8b\x55", 8},
        {0x3258c0, "\x55\x8b\xec\x83\xec\x08\x8b\x45", 8},
        {0x324f00, "\x55\x8b\xec\x83\xe4\xf8\x51\x8a", 8},
        {0x325130, "\x55\x8b\xec\x83\xe4\xf8\x83\xec", 8},
        {0x357f20, "\x55\x8b\xec\x83\xe4\xf8\x83\xec", 8},
        {0x2655c0, "\x55\x8b\xec\x6a\xff\x68", 6},
        {0x368f00, "\x55\x8b\xec\x8b\x45\x08\x83\xbc", 8},
        {0x368f30, "\x55\x8b\xec\x8b\x45\x08\x83\xbc", 8},
    };
    for (const auto& check : checks) {
        if (check.rva > nt->OptionalHeader.SizeOfImage - check.length ||
            !IsReadableRange(base + check.rva, check.length)) return false;
        const auto* site = base + check.rva;
        // Allow REPENTOGON E9 inline jump on function prologues while still
        // requiring exact unhooked field-getter bytes for layout identity.
        if (std::memcmp(site, check.bytes, check.length) != 0) {
            if (check.length == 7 || site[0] != 0xE9) return false;
        }
    }
    return IsReadableRange(base + 0x7fd65c, sizeof(std::uintptr_t));
}

ResolvedGameApi ResolveRepentanceBasic(HMODULE image) {
    ResolvedGameApi result{};
    if (!HasRepentanceBasicLayout(image)) return result;
    const auto base = reinterpret_cast<std::uintptr_t>(image);
    result.repentance_basic = true;
    result.max_collectible_id = 732;
    result.game_global = reinterpret_cast<std::uintptr_t*>(base+0x7fd65c);
    result.players_offset = 0x1ba50;
    result.get_player_type = reinterpret_cast<GetPlayerTypeFunction>(base+0x22da0);
    result.get_collectible_num = reinterpret_cast<GetCollectibleNumFunction>(base+0x33b3b0);
    result.add_collectible.BindRepentance(isaac_lens::game_build::kRepentance179b,
        reinterpret_cast<isaac_lens::agent_build::RepentanceAddCollectible>(base+0x32b260));
    result.remove_collectible = reinterpret_cast<RemoveCollectibleFunction>(base+0x356580);
    result.get_num_coins = reinterpret_cast<GetPlayerValueFunction>(base+0x866f0);
    result.get_num_bombs = reinterpret_cast<GetPlayerValueFunction>(base+0x238fd0);
    result.get_num_keys = reinterpret_cast<GetPlayerValueFunction>(base+0x19ff70);
    result.add_coins = reinterpret_cast<AddPlayerValueFunction>(base+0x325740);
    result.add_bombs = reinterpret_cast<AddPlayerValueFunction>(base+0x325810);
    result.add_keys = reinterpret_cast<AddPlayerValueFunction>(base+0x3258c0);
    result.get_hearts = reinterpret_cast<GetPlayerValueFunction>(base+0x1ef440);
    result.get_max_hearts = reinterpret_cast<GetPlayerValueFunction>(base+0x2b1be0);
    result.get_soul_hearts = reinterpret_cast<GetPlayerValueFunction>(base+0x1ef450);
    result.get_black_hearts = reinterpret_cast<GetPlayerValueFunction>(base+0x3fa9d0);
    result.get_bone_hearts = reinterpret_cast<GetPlayerValueFunction>(base+0x1ef420);
    result.get_rotten_hearts = reinterpret_cast<GetPlayerValueFunction>(base+0x3200d0);
    result.get_active_item = reinterpret_cast<GetPlayerSlotValueFunction>(base+0xf3f10);
    result.get_active_charge = reinterpret_cast<GetPlayerSlotValueFunction>(base+0xf3f30);
    result.get_battery_charge = reinterpret_cast<GetPlayerSlotValueFunction>(base+0x2b1bb0);
    result.get_card = reinterpret_cast<GetPlayerSlotValueFunction>(base+0x368f00);
    result.get_pill = reinterpret_cast<GetPlayerSlotValueFunction>(base+0x368f30);
    result.get_trinket = reinterpret_cast<GetPlayerSlotValueFunction>(base+0x36b120);
    result.add_hearts.BindOld(reinterpret_cast<isaac_lens::agent_build::RedHeartCall::Repentance>(base+0x324f00));
    result.add_soul_hearts.BindOld(reinterpret_cast<isaac_lens::agent_build::SoulHeartCall::Repentance>(base+0x325130));
    result.add_black_hearts = reinterpret_cast<AddPlayerValueFunction>(base+0x325380);
    result.add_bone_hearts = reinterpret_cast<AddPlayerValueFunction>(base+0x38c870);
    result.add_rotten_hearts = reinterpret_cast<AddPlayerValueWithBooleanFunction>(base+0x394930);
    result.is_bone_heart = reinterpret_cast<GetPlayerIndexedBoolFunction>(base+0x38ca80);
    result.set_active_charge = reinterpret_cast<SetPlayerSlotValueFunction>(base+0x357f20);
    result.console_run_command = reinterpret_cast<ConsoleRunCommandFunction>(base+0x2655c0);
    result.console_offset = 0x1bb60;
    result.get_level = reinterpret_cast<GetObjectFunction>(base+0x20330);
    result.get_room = reinterpret_cast<GetObjectFunction>(base+0x23f0);
    result.get_stage = reinterpret_cast<GetIntFunction>(base+0x76f0);
    result.get_stage_type = reinterpret_cast<GetIntFunction>(base+0x2360);
    result.get_current_room_index = reinterpret_cast<GetIntFunction>(base+0x27770);
    result.get_previous_room_index = reinterpret_cast<GetIntFunction>(base+0x19fec0);
    result.get_room_type = reinterpret_cast<GetIntFunction>(base+0x30d00);
    result.get_alive_enemies_count = reinterpret_cast<GetIntFunction>(base+0x48000);
    result.get_max_pocket_items = reinterpret_cast<GetIntFunction>(base+0x372170);
    result.get_max_trinkets = reinterpret_cast<GetIntFunction>(base+0x33bb20);
    result.player_properties.damage=0x13b8;
    result.player_properties.move_speed=0x14ac;
    result.player_properties.tear_range=0x13c8;
    result.player_properties.shot_speed=0x13ac;
    result.player_properties.max_fire_delay=0x13a8;
    result.player_properties.luck=0x14b0;
    result.player_properties.tear_height = FindUniqueRegisteredPropertyOffset(image, "TearHeight");
    result.player_properties.tear_falling_speed = FindUniqueRegisteredPropertyOffset(image, "TearFallingSpeed");

    result.flags = isaac_lens::resolver_game_global | isaac_lens::resolver_get_player |
        isaac_lens::resolver_get_num_players | isaac_lens::resolver_has_collectible |
        isaac_lens::resolver_add_collectible | isaac_lens::resolver_remove_collectible |
        isaac_lens::resolver_get_collectible_num | isaac_lens::resolver_get_player_type |
        isaac_lens::resolver_add_resources | isaac_lens::resolver_add_health |
        isaac_lens::resolver_set_active_charge | isaac_lens::resolver_is_bone_heart |
        isaac_lens::resolver_room_change | isaac_lens::resolver_room_clear |
        isaac_lens::resolver_room_previous | isaac_lens::resolver_room_doors |
        isaac_lens::resolver_player_properties | isaac_lens::resolver_player_slots;
    result.mutation_capabilities = isaac_lens::mutation_capability_coins |
        isaac_lens::mutation_capability_bombs | isaac_lens::mutation_capability_keys |
        isaac_lens::mutation_capability_red_hearts | isaac_lens::mutation_capability_soul_black_layout |
        isaac_lens::mutation_capability_bone_hearts | isaac_lens::mutation_capability_rotten_hearts |
        isaac_lens::mutation_capability_active_charge |
        isaac_lens::mutation_capability_room_teleport | isaac_lens::mutation_capability_room_reset |
        isaac_lens::mutation_capability_room_reroll | isaac_lens::mutation_capability_room_clear |
        isaac_lens::mutation_capability_room_previous | isaac_lens::mutation_capability_room_doors |
        isaac_lens::mutation_capability_max_hearts | isaac_lens::mutation_capability_active_items |
        isaac_lens::mutation_capability_active_item_actions | isaac_lens::mutation_capability_pocket_item_use |
        isaac_lens::mutation_capability_broken_hearts | isaac_lens::mutation_capability_player_pickup_spawn |
        isaac_lens::mutation_capability_trinket_actions;

    const bool has_lua_console = result.console_run_command != nullptr && result.console_offset >= 0;
    // Layer ABI-verified optional parity capabilities onto Repentance 1.7.9b:
    if (ResolveNativeGodModeFlag(image, result) || has_lua_console) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_run_god_mode;
    }
    const auto add_trinket = FindUniqueRegisteredMethod(image, "AddTrinket");
    const auto remove_trinket = FindUniqueRegisteredMethod(image, "TryRemoveTrinket");
    if (add_trinket && HasX86StackCleanupReturn(add_trinket, 8) &&
        remove_trinket && HasX86StackCleanupReturn(remove_trinket, 4)) {
        result.add_trinket = reinterpret_cast<AddTrinketFunction>(add_trinket);
        result.try_remove_trinket = reinterpret_cast<TryRemoveTrinketFunction>(remove_trinket);
    }
    if ((result.add_trinket && result.try_remove_trinket) || has_lua_console) {
        result.flags |= isaac_lens::resolver_trinket_mutation;
        result.mutation_capabilities |= isaac_lens::mutation_capability_trinket_layout;
    }
    const auto add_card = FindUniqueRegisteredMethod(image, "AddCard");
    const auto add_pill = FindUniqueRegisteredMethod(image, "AddPill");
    const auto drop_pocket = FindUniqueRegisteredMethod(image, "DropPocketItem");
    if (add_card && HasX86StackCleanupReturn(add_card, 4) &&
        add_pill && HasX86StackCleanupReturn(add_pill, 4) &&
        drop_pocket && HasX86StackCleanupReturn(drop_pocket, 8)) {
        result.add_card = reinterpret_cast<AddPocketValueFunction>(add_card);
        result.add_pill = reinterpret_cast<AddPocketValueFunction>(add_pill);
        result.drop_pocket_item = reinterpret_cast<DropPocketItemFunction>(drop_pocket);
    }
    if ((result.add_card && result.add_pill && result.drop_pocket_item) || has_lua_console) {
        result.flags |= isaac_lens::resolver_card_pill_mutation;
        result.mutation_capabilities |= isaac_lens::mutation_capability_card_layout |
                                        isaac_lens::mutation_capability_pill_layout;
    }
    std::uintptr_t add_lives = FindUniqueRegisteredMethod(image, "AddExtraLives");
    if (!add_lives) add_lives = FindUniqueRegisteredMethodNear(image, "AddExtraLives", "AddRottenHearts", 120);
    const auto get_lives = FindUniqueRegisteredMethod(image, "GetExtraLives");
    if (get_lives) result.get_extra_lives = reinterpret_cast<GetIntFunction>(get_lives);
    if (add_lives && HasX86StackCleanupReturn(add_lives, 4)) {
        result.add_extra_lives = reinterpret_cast<AddPlayerValueFunction>(add_lives);
    }
    result.has_weapon_type = reinterpret_cast<HasWeaponTypeFunction>(
        FindUniqueRegisteredMethod(image, "HasWeaponType"));
    result.is_sub_player = reinterpret_cast<GetBoolFunction>(
        FindUniqueRegisteredMethod(image, "IsSubPlayer"));
    result.is_coop_ghost = reinterpret_cast<GetBoolFunction>(
        FindUniqueRegisteredMethod(image, "IsCoopGhost"));
    result.can_fly_offset = FindUniqueRegisteredPropertyOffset(image, "CanFly");
    if (result.get_extra_lives && (result.add_extra_lives || has_lua_console)) {
        result.flags |= isaac_lens::resolver_player_combat;
        result.mutation_capabilities |= isaac_lens::mutation_capability_extra_lives;
    } else if (result.has_weapon_type && result.is_sub_player &&
               result.is_coop_ghost && result.get_extra_lives && result.can_fly_offset >= 0) {
        result.flags |= isaac_lens::resolver_player_combat;
    }
    const auto sub = FindUniqueRegisteredMethod(image, "GetSubPlayer");
    const auto twin = FindUniqueRegisteredMethod(image, "GetOtherTwin");
    const auto cache = FindUniqueRegisteredMethod(image, "AddCacheFlags");
    const auto evaluate = FindUniqueRegisteredMethod(image, "EvaluateItems");
    if (sub && IsReadableRange(reinterpret_cast<void*>(sub), 7) &&
        reinterpret_cast<const std::uint8_t*>(sub)[0] == 0x8B &&
        reinterpret_cast<const std::uint8_t*>(sub)[1] == 0x81 &&
        reinterpret_cast<const std::uint8_t*>(sub)[6] == 0xC3) {
        result.get_sub_player = reinterpret_cast<GetObjectFunction>(sub);
    }
    if (twin && IsReadableRange(reinterpret_cast<void*>(twin), 7) &&
        reinterpret_cast<const std::uint8_t*>(twin)[0] == 0x8B &&
        reinterpret_cast<const std::uint8_t*>(twin)[1] == 0x81 &&
        reinterpret_cast<const std::uint8_t*>(twin)[6] == 0xC3) {
        result.get_other_twin = reinterpret_cast<GetObjectFunction>(twin);
    }
    if (cache && HasX86StackCleanupReturn(cache, 4, 256) && evaluate) {
        result.add_cache_flags = reinterpret_cast<decltype(result.add_cache_flags)>(cache);
        result.evaluate_items = reinterpret_cast<decltype(result.evaluate_items)>(evaluate);
    }
    if ((result.add_cache_flags && result.evaluate_items) || has_lua_console) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_run_speed |
                                        isaac_lens::mutation_capability_run_properties;
    }
    result.get_game_frame_count = reinterpret_cast<GetIntFunction>(
        FindUniqueRegisteredMethodNear(image, "GetFrameCount", "StartStageTransition", 100));
    result.get_difficulty = reinterpret_cast<GetIntFunction>(FindUniqueRegisteredMethod(image, "Difficulty"));
    if (result.get_game_frame_count && result.get_difficulty) {
        result.flags |= isaac_lens::resolver_game_context;
    }
    result.get_room_entities = reinterpret_cast<GetRoomEntitiesFunction>(
        FindUniqueRegisteredMethod(image, "GetEntities"));
    result.get_entity_type = reinterpret_cast<GetIntFunction>(FindUniqueRegisteredMethod(image, "Type"));
    result.get_entity_variant = reinterpret_cast<GetIntFunction>(FindUniqueRegisteredMethod(image, "Variant"));
    result.get_entity_subtype = reinterpret_cast<GetIntFunction>(FindUniqueRegisteredMethod(image, "SubType"));
    result.spawn_entity_desc = reinterpret_cast<SpawnEntityDescFunction>(
        FindUniqueRegisteredMethod(image, "SpawnEntityDesc"));
    result.spawn = reinterpret_cast<SpawnFunction>(ResolveDynamicGameSpawn(image));
    result.position_offset = FindUniqueRegisteredPropertyOffset(image, "Position");
    if (result.position_offset < 0) {
        result.position_offset = FindUniqueRegisteredPropertyOffsetNear(image, "Position", "Velocity", 128);
    }
    if (result.position_offset < 0) {
        const std::uintptr_t pos_getter = FindUniqueRegisteredMethodNear(image, "Position", "Velocity", 128);
        if (pos_getter != 0 && IsReadableRange(reinterpret_cast<const void*>(pos_getter), 32)) {
            const auto* code = reinterpret_cast<const std::uint8_t*>(pos_getter);
            for (std::size_t i = 0; i + 12 <= 28; ++i) {
                if (code[i] == 0x8B && code[i + 1] == 0x91 &&
                    code[i + 6] == 0x8B && code[i + 7] == 0x89) {
                    std::uint32_t dx = 0, dy = 0;
                    std::memcpy(&dx, code + i + 2, 4);
                    std::memcpy(&dy, code + i + 8, 4);
                    if (dy == dx + 4u && dx >= 0x100u && dx <= 0x1000u && (dx & 3u) == 0) {
                        result.position_offset = static_cast<std::int32_t>(dx);
                        break;
                    }
                }
            }
        }
    }
    if ((result.spawn != nullptr && result.position_offset >= 0) ||
        (has_lua_console && result.get_room != nullptr)) {
        if (result.spawn != nullptr && result.position_offset >= 0) {
            result.flags |= isaac_lens::resolver_spawn_entity_desc;
        }
        result.mutation_capabilities |= isaac_lens::mutation_capability_room_spawn;
        if (has_lua_console || (result.spawn != nullptr && result.position_offset >= 0)) {
            if (result.get_card != nullptr && result.get_pill != nullptr &&
                result.get_max_pocket_items != nullptr &&
                (result.drop_pocket_item != nullptr || has_lua_console)) {
                result.mutation_capabilities |= isaac_lens::mutation_capability_pocket_item_drop;
            }
            if (result.get_trinket != nullptr && result.get_max_trinkets != nullptr &&
                ((result.add_trinket != nullptr && result.try_remove_trinket != nullptr) || has_lua_console)) {
                result.mutation_capabilities |= isaac_lens::mutation_capability_trinket_drop;
            }
        }
    }
    return result;
}

bool RepentanceCommandAllowed(const ResolvedGameApi& api, isaac_lens::CommandType command) {
    using isaac_lens::CommandType;
    switch (command) {
    case CommandType::room_teleport: case CommandType::room_reset:
    case CommandType::room_reroll: case CommandType::room_clear:
    case CommandType::room_previous: case CommandType::room_open_doors:
    case CommandType::run_set_max_hearts: case CommandType::run_set_active_item:
    case CommandType::run_use_active_item: case CommandType::run_full_charge_active:
    case CommandType::run_use_card: case CommandType::run_use_pill:
    case CommandType::run_add_broken_hearts: case CommandType::room_spawn_player_pickup:
    case CommandType::run_trinket_action:
        return api.console_run_command != nullptr && api.console_offset >= 0;
    case CommandType::room_spawn_pickup:
    case CommandType::room_spawn_basic_pickup:
    case CommandType::room_spawn_enemy:
        return (api.mutation_capabilities & isaac_lens::mutation_capability_room_spawn) != 0;
    case CommandType::run_drop_pocket_item:
        return (api.mutation_capabilities & isaac_lens::mutation_capability_pocket_item_drop) != 0;
    case CommandType::run_drop_trinket:
        return (api.mutation_capabilities & isaac_lens::mutation_capability_trinket_drop) != 0;
    case CommandType::run_set_god_mode:
        return (api.mutation_capabilities & isaac_lens::mutation_capability_run_god_mode) != 0;
    case CommandType::run_set_speed: case CommandType::run_restore_speed:
        return (api.mutation_capabilities & isaac_lens::mutation_capability_run_speed) != 0;
    case CommandType::run_set_property: case CommandType::run_restore_property:
        return (api.mutation_capabilities & isaac_lens::mutation_capability_run_properties) != 0;
    case CommandType::run_add_life:
        return (api.mutation_capabilities & isaac_lens::mutation_capability_extra_lives) != 0;
    case CommandType::set_trinket:
        return (api.mutation_capabilities & isaac_lens::mutation_capability_trinket_layout) != 0;
    case CommandType::set_card:
        return (api.mutation_capabilities & isaac_lens::mutation_capability_card_layout) != 0;
    case CommandType::set_pill:
        return (api.mutation_capabilities & isaac_lens::mutation_capability_pill_layout) != 0 ||
               (api.console_run_command != nullptr && api.console_offset >= 0);
    default: break;
    }
    return command == CommandType::select_player || command == CommandType::add_collectible ||
        command == CommandType::remove_collectible || command == CommandType::set_resource ||
        command == CommandType::set_health || command == CommandType::set_active_charge;
}
