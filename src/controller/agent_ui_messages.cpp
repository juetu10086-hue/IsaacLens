#include "agent_ui_messages.h"

#include <utility>

#include "ui_helpers.h"

namespace isaac_lens::controller::agent_ui {

bool IsMessage(UINT message, const MessageIds& ids) noexcept {
    return message == ids.log || message == ids.status ||
        message == ids.game_state || message == ids.inventory;
}

bool Handle(HWND window, UINT message, LPARAM l_param,
            const MessageIds& ids, Context& context) {
    if (!IsMessage(message, ids) || context.controller == nullptr) return false;
    ControllerContext& controller = *context.controller;
    AppState& app = controller.app;
    const std::uint64_t active_session_id = controller.agent.ActiveSessionId();
    const std::uint64_t last_closed_session_id =
        controller.agent.LastClosedSessionId();
    const auto set_state_text = [&](const std::wstring& text) {
        if (controller.floating_strip.VisualsDeferred()) {
            controller.pending_state_text = text;
            controller.pending_state_text_valid = true;
            controller.ui_refresh.Hold(UiDirty::state_surface);
        } else {
            controller.pending_state_text_valid = false;
            ui::SetText(app.state_text, text);
        }
    };
    const auto set_agent_text = [&](const std::wstring& text) {
        if (controller.floating_strip.VisualsDeferred()) {
            controller.pending_agent_text = text;
            controller.pending_agent_text_valid = true;
            controller.ui_refresh.Hold(UiDirty::state_surface);
        } else {
            controller.pending_agent_text_valid = false;
            ui::SetText(app.agent_text, text);
        }
    };

    if (message == ids.log) {
        std::unique_ptr<LogEntry> message_ptr(
            reinterpret_cast<LogEntry*>(l_param));
        if (message_ptr) {
            // Every producer shares the same refresh batch. A burst of result
            // messages should not repaint/autoscroll the native log per line.
            controller.pending_visual_logs.push_back(std::move(*message_ptr));
            // Match the native list's retention bound while it is not drawn.
            while (controller.pending_visual_logs.size() > 1000u)
                controller.pending_visual_logs.pop_front();
            if (controller.floating_strip.VisualsDeferred())
                controller.ui_refresh.Hold(UiDirty::runtime_log);
            else
                controller.ui_refresh.Request(UiDirty::runtime_log);
            return true;
        }
        return true;
    }

    if (message == ids.status) {
        std::unique_ptr<AgentStatusMessage> status(
            reinterpret_cast<AgentStatusMessage*>(l_param));
        if (!status) return true;
        if (status->session_id != 0) {
            const bool is_last_closed_session = status->status == 0 &&
                active_session_id == 0 &&
                status->session_id == last_closed_session_id;
            if (status->session_id != active_session_id &&
                !is_last_closed_session) {
                return true;
            }
        }
        const bool status_changed = app.agent_status != status->status;
        if (status->status == 0) {
            app.agent_status = 0;
            set_agent_text(L"连接 · 代理休息中");
            set_state_text(L"这一局 · 代理未连接");
            if (context.on_agent_disconnected)
                context.on_agent_disconnected(status->session_id);
        } else {
            app.agent_status = status->status;
            const wchar_t* label = L"连接 · 通信已连接";
            switch (status->status) {
            case 1: label = L"连接 · 等待代理接入"; break;
            case 2: label = L"连接 · 通信已连接"; break;
            case 3: label = L"连接 · 正在定位游戏接口"; break;
            case 4: label = L"连接 · 部分接口未找到"; break;
            case 5: label = L"连接 · 局内已同步"; break;
            case 6: label = L"连接 · 等待进入游戏"; break;
            case 7: label = L"连接 · 状态读取异常"; break;
            }
            set_agent_text(label);
            if (status->status == 4)
                set_state_text(L"这一局 · 核心接口不可用，请导出诊断");
            else if (status->status == 7)
                set_state_text(L"这一局 · 部分读取失败，请查看日志");
        }
        if (status_changed && !controller.floating_strip.VisualsDeferred())
            InvalidateRect(app.agent_text, nullptr, FALSE);
        return true;
    }

    if (message == ids.game_state) {
        std::unique_ptr<GameStateMessage> state_ptr(
            reinterpret_cast<GameStateMessage*>(l_param));
        if (state_ptr && (state_ptr->session_id == 0 ||
                          state_ptr->session_id == active_session_id) &&
            (state_ptr->snapshot_sequence == 0 ||
             controller.game_state.snapshot_sequence == 0 ||
             state_ptr->session_id != controller.game_state.session_id ||
             state_ptr->snapshot_sequence >= controller.game_state.snapshot_sequence)) {
            set_state_text(state_ptr->text);
        }
        return true;
    }

    if (message == ids.inventory) {
        std::unique_ptr<InventorySnapshot> snapshot(
            reinterpret_cast<InventorySnapshot*>(l_param));
        if (snapshot) {
            if (IsIconic(window)) {
                if (context.defer_inventory) {
                    context.defer_inventory(std::move(snapshot));
                }
                return true;
            }
            if (context.apply_inventory) context.apply_inventory(*snapshot);
        }
        return true;
    }

    return false;
}

} // namespace isaac_lens::controller::agent_ui
