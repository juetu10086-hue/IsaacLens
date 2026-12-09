#pragma once

#include <string>

#include "protocol.h"

namespace isaac_lens::controller::command_messages {

struct ResultMessage {
    std::wstring action;
    std::wstring detail;
};

ResultMessage FormatResult(const isaac_lens::CommandResultPacket& packet,
                           bool mutation_result);

} // namespace isaac_lens::controller::command_messages
