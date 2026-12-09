bool PropertyInternalFromDisplay(DirectPropertyKind kind, std::int32_t display,
                                 float& internal) {
    if (display < -10000000 || display > 10000000) return false;
    if (kind == DirectPropertyKind::fire_rate) {
        if (display < 1 || display > 3000) return false;
        const float rate = static_cast<float>(display) / 100.0f;
        internal = 30.0f / rate - 1.0f;
    } else if (kind == DirectPropertyKind::range) {
        const float range = static_cast<float>(display) / 100.0f;
        internal = range * static_cast<float>(isaac_lens::kTearRangeInternalUnitsPerDisplayUnit);
    } else {
        internal = static_cast<float>(display) / 100.0f;
    }
    return std::isfinite(internal) && internal >= -100000.0f && internal <= 100000.0f;
}

bool PropertyDisplayFromInternal(DirectPropertyKind kind, float internal,
                                 std::int32_t& display) {
    if (!std::isfinite(internal) || internal < -100000.0f || internal > 100000.0f) return false;
    double shown = static_cast<double>(internal);
    if (kind == DirectPropertyKind::fire_rate) {
        if (internal <= -0.999f) return false;
        shown = 30.0 / (static_cast<double>(internal) + 1.0);
    } else if (kind == DirectPropertyKind::range) {
        shown = static_cast<double>(internal) /
            isaac_lens::kTearRangeInternalUnitsPerDisplayUnit;
    }
    if (!std::isfinite(shown) || shown < -100000.0 || shown > 100000.0) return false;
    display = static_cast<std::int32_t>(std::lround(shown * 100.0));
    return true;
}
