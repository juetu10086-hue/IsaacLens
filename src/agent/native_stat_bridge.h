#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace isaac_lens::native_stats {
inline void EmitRelative(unsigned char* at, unsigned char opcode, const void* target) {
    at[0] = opcode;
    const auto displacement = static_cast<std::uint32_t>(
        reinterpret_cast<std::uintptr_t>(target)-reinterpret_cast<std::uintptr_t>(at+5));
    std::memcpy(at+1, &displacement, 4);
}
// No relative control-flow instructions are allowed in displaced bytes.
// Absolute operands must already be relocated, copied from the live image.
inline std::size_t EmitStageBridge(unsigned char* output, std::size_t capacity,
        unsigned index, const unsigned char* displaced, std::size_t length,
        const void* dispatch, const void* resume) {
    if (!output || !displaced || !dispatch || !resume || index >= 6 || length > 16 ||
        !length || capacity < 80) return 0;
    auto out = output;
    const unsigned char prefix[] = {0x9c,0x60,0xfc,0x8b,0xc4,0x81,0xec,0x20,0x02,0,0,
        0x83,0xe4,0xf0,0x89,0x84,0x24,0x00,0x02,0,0,0x0f,0xae,0x04,0x24,
        0x8b,0xd4,0x52,0x50,0x6a};
    std::memcpy(out,prefix,sizeof(prefix)); out+=sizeof(prefix); *out++=static_cast<unsigned char>(index);
    EmitRelative(out,0xe8,dispatch); out+=5;
    const unsigned char suffix[] = {0x0f,0xae,0x0c,0x24,0x8b,0xa4,0x24,0x00,0x02,0,0,0x61,0x9d};
    std::memcpy(out,suffix,sizeof(suffix)); out+=sizeof(suffix);
    std::memcpy(out,displaced,length); out+=length;
    EmitRelative(out,0xe9,resume); out+=5;
    return static_cast<std::size_t>(out-output);
}
} // namespace isaac_lens::native_stats
