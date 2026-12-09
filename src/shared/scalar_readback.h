#pragma once
#include "protocol.h"

namespace isaac_lens::scalar_readback {
// Use locals owned by the dispatcher and publish once at its common exit.
// Failure after mutation preserves the before value for diagnosis; an
// unreadable after value is never converted into a success result.
template<class Read, class Write>
DWORD Apply(int target, int maximum, int& before, int& after, Read read, Write write) {
    before = after = -1;
    if (target < 0 || target > maximum) return ERROR_INVALID_PARAMETER;
    const int current = read();
    if (current < 0 || current > maximum) return ERROR_NOT_SUPPORTED;
    before = current;
    if (current != target) write(target - current);
    const int actual = read();
    if (actual < 0 || actual > maximum) return ERROR_INVALID_DATA;
    after = actual;
    return actual == target ? ERROR_SUCCESS : ERROR_INVALID_DATA;
}
} // namespace isaac_lens::scalar_readback
