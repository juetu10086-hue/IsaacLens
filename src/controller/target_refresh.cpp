#include "target_refresh.h"

#include "ui_helpers.h"

namespace isaac_lens::controller::target_refresh {

void Refresh(Context& context) {
    if (context.controller == nullptr) return;
    ControllerContext& controller = *context.controller;
    AppState& app = controller.app;
    const DWORD selected_process = context.find_target_process ? context.find_target_process() : 0;
    if (controller.agent.HasPipe() && controller.agent.PipeProcessId() != selected_process) {
        // Retire the old session before publishing a different target PID.
        // Its queued inventory packets then fail the session check in the UI.
        controller.agent.Stop();
        if (context.post_inactive_inventory) context.post_inactive_inventory();
    }
    app.process_id = selected_process;
    app.process_path.clear();
    app.supported_build = false;
    controller.game_compatibility_diagnostic.clear();
    controller.target_process_lost = false;

    const auto inactive = [&] {
        controller.agent.StateRefreshPendingFlag() = false;
        if (context.post_inactive_inventory) context.post_inactive_inventory();
        if (context.update_mutation_controls) context.update_mutation_controls();
    };
    const auto log = [&](const std::wstring& text) {
        if (context.post_log) context.post_log(text);
    };
    if (app.process_id == 0) {
        ui::SetText(app.process_text, L"游戏进程：未找到");
        ui::SetText(app.build_text, L"游戏检测：不可用");
        EnableWindow(app.inject_button, FALSE);
        inactive();
        log(L"未找到运行中的《以撒的结合》进程（支持 Steam 版与各类学习版 / 整合包），请先启动游戏。");
        return;
    }

    std::wstring error;
    if (!context.get_process_path ||
        !context.get_process_path(app.process_id, app.process_path, error)) {
        ui::SetText(app.process_text, L"游戏进程：访问失败");
        ui::SetText(app.build_text, L"游戏检测：失败");
        EnableWindow(app.inject_button, FALSE);
        inactive();
        log(L"无法读取游戏路径：" + error);
        return;
    }

    ui::SetText(app.process_text, L"游戏进程：PID " +
        std::to_wstring(app.process_id) + L"  " + app.process_path);
    const std::filesystem::path offline_root = context.executable_directory
        ? context.executable_directory() : std::filesystem::path();
    const std::filesystem::path game_root =
        std::filesystem::path(app.process_path).parent_path();
    OfflineSummary offline;
    if (context.load_offline_data) offline = context.load_offline_data(offline_root, game_root);
    if (context.report_offline_data) context.report_offline_data(offline);

    const VersionMatch match = context.match_version
        ? context.match_version(app.process_path) : VersionMatch{};
    app.supported_build = match.supported;
    controller.game_compatibility_diagnostic = match.diagnostic;
    if (app.supported_build) {
        ui::SetText(app.build_text, L"游戏检测：" + match.label);
        log(L"游戏检测：" + match.label + L"。");
        if (!match.diagnostic.empty()) log(match.diagnostic);
    } else {
        ui::SetText(app.build_text, L"游戏检测：" +
            (match.label.empty() ? L"无法读取游戏文件" : match.label));
        log(match.diagnostic.empty() ? L"无法检测游戏文件。" : match.diagnostic);
    }
    EnableWindow(app.inject_button, app.supported_build ? TRUE : FALSE);
    if (!app.supported_build) {
        if (context.post_inactive_inventory) context.post_inactive_inventory();
    }
    if (context.update_mutation_controls) context.update_mutation_controls();
    if (app.supported_build && controller.agent.IsConnectedTo(app.process_id)) {
        std::wstring refresh_error;
        if (controller.agent.SendStateRefreshRequest(
                app.process_id, app.supported_build, refresh_error)) {
            log(L"已请求即时刷新当前游戏状态。");
        } else {
            log(L"即时状态刷新未发送：" + refresh_error + L"。");
        }
    }
}

} // namespace isaac_lens::controller::target_refresh
