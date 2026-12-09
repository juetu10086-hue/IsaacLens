#pragma once

namespace isaac_lens::controller::ui {
// Only when the primary ID's own texture is absent. These are forms of the
// same named item, not unrelated look-alikes. Keep the original gameplay ID.
constexpr int FallbackItemIconId(int id) {
    switch (id) {
    case 59: return 34;   // Birthright's passive Book of Belial -> book form.
    case 656: return 577; // Permanent Damocles effect -> its activating item.
    default: return 0;
    }
}
}
