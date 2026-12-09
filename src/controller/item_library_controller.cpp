#include "item_library_controller.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <sstream>
#include <utility>

#include "database.h"
#include "detail_formatter.h"
#include "detail_renderer.h"
#include "recommendation_manager.h"
#include "sqlite_item_database.h"
#include "text_utils.h"
#include "ui_helpers.h"
#include "trinket_inventory.h"

namespace isaac_lens::controller {
namespace {

using recommendation::RecommendationContext;
using recommendation::RecommendationEntry;
using recommendation::RecommendationGameContext;
using recommendation::RiskAssessment;
using recommendation::RiskLevel;
using recommendation::SynergyRule;
using text::CompactSearchKey;
using text::HumanizeWikiMarkup;
using text::Lowercase;
using text::ReplaceAll;
using text::TrimDetailText;
using text::TrimListToken;
using ui::SetText;

std::wstring ControlText(HWND control) {
    if (control == nullptr) return L"";
    const int length = GetWindowTextLengthW(control);
    if (length <= 0) return L"";
    std::wstring value(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(control, value.data(), length + 1);
    value.resize(static_cast<std::size_t>(length));
    return value;
}

std::wstring RichNumber(double value) {
    if (!std::isfinite(value)) return L"未知";
    std::wostringstream output;
    output << std::fixed << std::setprecision(3) << value;
    std::wstring text = output.str();
    while (!text.empty() && text.back() == L'0') text.pop_back();
    if (!text.empty() && text.back() == L'.') text.pop_back();
    return text.empty() ? L"0" : text;
}

std::wstring LocalizeDbCode(std::wstring value) {
    if (value == L"stable") return L"已确认";
    if (value == L"review_required") return L"待复核";
    if (value == L"pending") return L"待复核";
    if (value == L"accepted") return L"已确认";
    if (value == L"rejected") return L"已驳回";
    if (value == L"deferred") return L"已延期";
    if (value == L"available") return L"已找到";
    if (value == L"missing") return L"缺失";
    if (value == L"existing") return L"已有记录";
    if (value == L"fallback_candidate") return L"候选补全";
    if (value == L"same") return L"一致";
    if (value == L"alias") return L"别名补全";
    if (value == L"wiki-text") return L"维基文本";
    if (value == L"zh-CN") return L"中文";
    if (value == L"en") return L"外文";
    if (value == L"active") return L"主动";
    if (value == L"passive") return L"被动";
    if (value == L"familiar") return L"跟班";
    if (value == L"repp") return L"忏悔+";
    if (value == L"repp_offline_revision") return L"忏悔+离线分支已修订";
    if (value == L"item") return L"道具数据表";
    if (value == L"image") return L"图片";
    if (value == L"icon") return L"图标";
    if (value == L"sprite") return L"精灵图";
    if (value == L"normalized") return L"已匹配";
    if (value == L"not_downloaded") return L"未下载";
    if (value == L"high") return L"高";
    if (value == L"medium") return L"中";
    if (value == L"low") return L"低";
    return value;
}

std::wstring LocalizeDlc(const std::wstring& value) {
    if (value == L"Afterbirth+") return L"胎衣+";
    if (value == L"Afterbirth") return L"胎衣";
    if (value == L"Repentance") return L"忏悔";
    return value;
}

std::wstring LocalizeSource(const std::wstring& value) {
    if (value == L"wiki.gg") return L"官方维基";
    if (value == L"wiki") return L"官方维基";
    if (value == L"item") return L"道具数据表";
    if (value == L"api") return L"官方接口";
    if (value == L"existing") return L"现有资料";
    if (value == L"本地 External Item Descriptions") return L"本地道具说明资料";
    return value;
}

std::wstring LocalizeLicense(const std::wstring& value) {
    if (value == L"CC BY-SA 4.0") return L"知识共享署名-相同方式共享 4.0";
    if (value == L"CC BY-SA 4.0 unless a source page states otherwise")
        return L"知识共享署名-相同方式共享 4.0；如来源页面另有标注，以页面为准";
    if (value == L"CC BY-NC-SA 3.0 / 具体条款以页面标注为准")
        return L"知识共享署名-非商业性使用-相同方式共享 3.0；具体条款以页面标注为准";
    return value;
}

std::wstring LocalizeReviewField(const std::wstring& value) {
    if (value == L"quality") return L"品质";
    if (value == L"title_zh") return L"中文名称";
    if (value == L"title_en") return L"外文名称";
    if (value == L"description_zh") return L"中文说明";
    if (value == L"description_en") return L"外文说明";
    if (value == L"icon") return L"图标";
    return value;
}

std::wstring ChineseRuns(const std::wstring& value) {
    std::wstring result;
    std::wstring current;
    const auto flush = [&]() {
        if (!current.empty()) {
            if (!result.empty()) result += L"、";
            result += current;
            current.clear();
        }
    };
    for (const wchar_t ch : value) {
        if ((ch >= L'\x3400' && ch <= L'\x9fff') || ch == L'·') {
            current.push_back(ch);
        } else {
            flush();
        }
    }
    flush();
    return result;
}

std::wstring LocalizeTags(const std::wstring& value) {
    struct TagName { const wchar_t* code; const wchar_t* label; };
    constexpr std::array<TagName, 14> tags{{
        {L"offensive", L"进攻"}, {L"defensive", L"防御"},
        {L"summonable", L"可生成跟班"}, {L"tearsup", L"泪弹强化"},
        {L"tearsdown", L"泪弹削弱"}, {L"baby", L"宝宝"},
        {L"familiar", L"跟班"}, {L"homing", L"追踪"},
        {L"flight", L"飞行"}, {L"piercing", L"穿透"},
        {L"nolostbr", L"不消耗红心"}, {L"monstermanual", L"怪物手册"},
        {L"transformative", L"变身"}, {L"special", L"特殊"},
    }};
    std::wstring result;
    for (const TagName& tag : tags) {
        if (value.find(tag.code) == std::wstring::npos) continue;
        if (!result.empty()) result += L"、";
        result += tag.label;
    }
    return result.empty() && !value.empty() ? L"已登记" : result;
}

std::vector<std::wstring> SplitRichValue(const std::wstring& value,
                                         wchar_t delimiter) {
    std::vector<std::wstring> parts;
    std::size_t begin = 0;
    while (begin <= value.size()) {
        const std::size_t end = value.find(delimiter, begin);
        parts.push_back(TrimDetailText(value.substr(
            begin, end == std::wstring::npos ? end : end - begin)));
        if (end == std::wstring::npos) break;
        begin = end + 1;
    }
    return parts;
}

bool ContainsChineseText(const std::wstring& value) {
    return std::any_of(value.begin(), value.end(), [](wchar_t ch) {
        return ch >= L'\x3400' && ch <= L'\x9fff';
    });
}

std::wstring WikiTemplateReplacement(const std::wstring& content) {
    const std::vector<std::wstring> parts = SplitRichValue(content, L'|');
    if (parts.empty()) return L"";
    const std::wstring kind = Lowercase(parts.front());
    if (kind == L"infobox familiar") {
        std::vector<std::wstring> ids;
        for (std::size_t index = 1; index < parts.size() && ids.size() < 3; ++index) {
            if (!parts[index].empty()) ids.push_back(parts[index]);
        }
        if (ids.empty()) return L"实体数据";
        std::wstring result = L"类型 " + ids[0];
        if (ids.size() > 1) result += L" · 变体 " + ids[1];
        if (ids.size() > 2) result += L" · 子类型 " + ids[2];
        return result;
    }

    const auto readable_value = [&]() {
        for (std::size_t index = 1; index < parts.size(); ++index) {
            const std::wstring& token = parts[index];
            const std::size_t equals = token.find(L'=');
            if (equals != std::wstring::npos) {
                const std::wstring key = Lowercase(TrimDetailText(token.substr(0, equals)));
                const std::wstring value = TrimDetailText(token.substr(equals + 1));
                if ((key == L"name" || key == L"title" || key == L"名称") &&
                    !value.empty()) return value;
                continue;
            }
            if (!token.empty() && (ContainsChineseText(token) ||
                std::any_of(token.begin(), token.end(), [](wchar_t ch) {
                    return iswalpha(ch) != 0;
                }))) return token;
        }
        return std::wstring{};
    };
    const std::wstring readable = readable_value();
    if (kind == L"item") return readable.empty() ? L"相关道具" : readable;
    if (kind == L"chara" || kind == L"character")
        return readable.empty() ? L"相关角色" : readable;
    if (kind == L"room") return readable.empty() ? L"相关房间" : readable;
    if (kind == L"stage" || kind == L"floor")
        return readable.empty() ? L"相关楼层" : readable;
    if (!readable.empty()) return readable;
    return ChineseRuns(content);
}

std::wstring NormalizeRichText(std::wstring value) {
    ReplaceAll(value, L"\\r\\n", L"\n");
    ReplaceAll(value, L"\\n", L"\n");
    ReplaceAll(value, L"\\t", L" ");
    ReplaceAll(value, L"\r\n", L"\n");
    ReplaceAll(value, L"\r", L"\n");

    std::size_t template_position = 0;
    int template_guard = 0;
    while ((template_position = value.find(L"{{", template_position)) !=
               std::wstring::npos && template_guard++ < 256) {
        const std::size_t template_end = value.find(L"}}", template_position + 2);
        if (template_end == std::wstring::npos) break;
        std::wstring replacement = WikiTemplateReplacement(value.substr(
            template_position + 2, template_end - template_position - 2));
        if (!replacement.empty() && template_end + 2 < value.size() &&
            value.compare(template_end + 2, 2, L"{{") == 0) {
            replacement += L"；";
        }
        value.replace(template_position, template_end - template_position + 2,
                      replacement);
        template_position += replacement.size();
    }

    std::size_t link_position = 0;
    while ((link_position = value.find(L"[[", link_position)) != std::wstring::npos) {
        const std::size_t link_end = value.find(L"]]", link_position + 2);
        if (link_end == std::wstring::npos) break;
        std::wstring content = value.substr(link_position + 2,
                                            link_end - link_position - 2);
        const std::size_t pipe = content.find_last_of(L'|');
        if (pipe != std::wstring::npos) content = content.substr(pipe + 1);
        value.replace(link_position, link_end - link_position + 2, content);
        link_position += content.size();
    }
    value = HumanizeWikiMarkup(value);
    return TrimDetailText(value);
}

std::wstring FormatCharge(const std::wstring& value) {
    if (value.empty()) return L"";
    int maximum = -1;
    std::wstring type;
    for (const std::wstring& token : SplitRichValue(value, L',')) {
        const std::size_t equals = token.find(L'=');
        if (equals == std::wstring::npos) continue;
        const std::wstring key = Lowercase(TrimDetailText(token.substr(0, equals)));
        const std::wstring field = Lowercase(TrimDetailText(token.substr(equals + 1)));
        if (key == L"maxcharges") {
            try { maximum = std::stoi(field); } catch (...) { maximum = -1; }
        } else if (key == L"chargetype") {
            type = field;
        }
    }
    if (type == L"timed") {
        return maximum > 0 ? L"定时充能 · 计量 " + std::to_wstring(maximum)
                           : L"定时充能";
    }
    if (type == L"special") {
        return maximum > 0 ? L"特殊充能 · 最大值 " + std::to_wstring(maximum)
                           : L"特殊充能";
    }
    if (maximum > 0) return L"最大充能 " + std::to_wstring(maximum);
    if (maximum == 0) return L"无标准充能槽";
    return NormalizeRichText(value);
}

std::wstring FormatAppearance(const std::wstring& value) {
    if (value.size() > 1 && (value.front() == L'c' || value.front() == L'C') &&
        std::all_of(value.begin() + 1, value.end(), [](wchar_t ch) {
            return iswdigit(ch) != 0;
        })) {
        return L"收藏品 " + value.substr(1);
    }
    return NormalizeRichText(value);
}

std::wstring CanonicalRichText(std::wstring value) {
    value = NormalizeRichText(std::move(value));
    constexpr std::array<const wchar_t*, 8> labels{
        L"[效果]", L"[注意 · 覆盖/不叠加]", L"[注意·覆盖/不叠加]",
        L"核心效果", L"本地简述", L"数据库资料", L"效果摘要", L"合并说明"};
    for (const wchar_t* label : labels) ReplaceAll(value, label, L"");
    std::wstring canonical;
    canonical.reserve(value.size());
    for (wchar_t ch : value) {
        if (iswspace(ch) != 0 || ch == L'•' || ch == L'◆' || ch == L'◇' ||
            ch == L'✦' || ch == L'：' || ch == L':' || ch == L'，' ||
            ch == L',' || ch == L'。' || ch == L'.' || ch == L'[' || ch == L']') {
            continue;
        }
        canonical.push_back(static_cast<wchar_t>(towlower(ch)));
    }
    return canonical;
}

bool SameRichText(const std::wstring& left, const std::wstring& right) {
    const std::wstring normalized_left = CanonicalRichText(left);
    const std::wstring normalized_right = CanonicalRichText(right);
    return !normalized_left.empty() && normalized_left == normalized_right;
}

void AppendRichField(std::wstring& output, const wchar_t* label,
                     const std::wstring& value);

void AppendUniqueRichField(std::wstring& output, const wchar_t* label,
                           const std::wstring& value,
                           std::vector<std::wstring>& seen) {
    const std::wstring normalized = NormalizeRichText(value);
    const std::wstring canonical = CanonicalRichText(normalized);
    if (canonical.empty() ||
        std::find(seen.begin(), seen.end(), canonical) != seen.end()) return;
    seen.push_back(canonical);
    AppendRichField(output, label, normalized);
}

std::wstring FormatSourceTime(std::wstring value) {
    if (value.size() >= 19) value.resize(19);
    ReplaceAll(value, L"T", L" ");
    return value;
}

std::wstring PreferredRichSourceUrl(const ItemRichData* rich) {
    if (rich == nullptr) return L"";
    for (const ItemSourceRecord& source : rich->sources) {
        if (source.locale == L"zh-CN" && !source.url.empty()) return source.url;
    }
    for (const ItemSourceRecord& source : rich->sources) {
        if (!source.url.empty()) return source.url;
    }
    return L"";
}

void AppendRichField(std::wstring& output, const wchar_t* label,
                     const std::wstring& value) {
    if (value.empty()) return;
    std::wstring normalized = NormalizeRichText(value);
    if (normalized.empty()) return;
    ReplaceAll(normalized, L"\r\n", L"\n");
    ReplaceAll(normalized, L"\r", L"\n");
    const std::wstring indent = L"              ";
    std::size_t begin = 0;
    bool first = true;
    while (begin <= normalized.size()) {
        const std::size_t end = normalized.find(L'\n', begin);
        const std::wstring line = normalized.substr(
            begin, end == std::wstring::npos ? end : end - begin);
        if (!line.empty()) {
            output += first ? std::wstring(label) : indent;
            output += line + L"\r\n";
            first = false;
        }
        if (end == std::wstring::npos) break;
        begin = end + 1;
    }
}

std::wstring RichGameplayText(const ItemRichData& rich,
                              game_build::Family family) {
    std::wstring body;
    const bool use_repp = family == game_build::Family::repentance_plus ||
                          family == game_build::Family::unknown;
    const std::wstring charge = use_repp
        ? (!rich.charge_repp.empty() ? rich.charge_repp
           : !rich.api_charge.empty() ? rich.api_charge : rich.charge)
        : (!rich.charge.empty() ? rich.charge : rich.api_charge);
    AppendRichField(body, L"充能方式      ", FormatCharge(charge));
    const int repp_quality = rich.quality_repp >= 0
        ? rich.quality_repp : rich.effective_quality;
    if (rich.wiki_quality >= 0 && repp_quality >= 0 &&
        rich.wiki_quality != repp_quality) {
        AppendRichField(body, L"版本品质差异  ",
                        L"忏悔 1.7 品质 " + std::to_wstring(rich.wiki_quality) +
                        L" · 忏悔+ 品质 " + std::to_wstring(repp_quality));
    }
    if (!rich.unlock.empty() && rich.unlock != L"0")
        AppendRichField(body, L"解锁条件      ", rich.unlock);
    if (rich.shop_price >= 0)
        AppendRichField(body, L"商店价格      ", std::to_wstring(rich.shop_price));
    if (rich.devil_price >= 0)
        AppendRichField(body, L"恶魔房价格    ", std::to_wstring(rich.devil_price));
    return body.empty() ? L"" : L"\r\n\r\n◆ 游戏属性\r\n\r\n" + body;
}

std::wstring RichExtensionText(const ItemRichData& rich,
                               const ItemMetadata* metadata,
                               const std::wstring& primary_effect,
                               const std::wstring& primary_notes) {
    std::wstring body;
    std::wstring descriptions;
    std::wstring technical;
    std::vector<std::wstring> seen;
    std::vector<std::wstring> description_seen;
    std::vector<std::wstring> technical_seen;

    std::wstring alternate_names;
    const std::wstring& primary_name = !rich.wiki_official_title_zh.empty()
        ? rich.wiki_official_title_zh : rich.effective_title_zh;
    const auto append_name = [&](const std::wstring& name) {
        if (name.empty() || SameRichText(name, primary_name)) return;
        if (!alternate_names.empty()) alternate_names += L"、";
        if (alternate_names.find(name) == std::wstring::npos) alternate_names += name;
    };
    append_name(rich.effective_title_zh);
    append_name(rich.runtime_title_zh);
    append_name(rich.wiki_name_zh);
    AppendUniqueRichField(body, L"其他中文名    ", alternate_names, seen);

    const std::wstring runtime_type = !rich.runtime_type.empty()
        ? LocalizeDbCode(rich.runtime_type)
        : metadata != nullptr ? LocalizeDbCode(metadata->type) : L"";
    AppendUniqueRichField(body, L"道具类型      ", runtime_type, seen);
    const std::wstring version = !rich.runtime_dlc.empty()
        ? LocalizeDlc(rich.runtime_dlc)
        : metadata != nullptr ? LocalizeDlc(metadata->dlc) : L"";
    AppendUniqueRichField(body, L"内容版本      ", version, seen);

    std::wstring sources;
    const auto append_source = [&](const std::wstring& source) {
        const std::wstring localized = LocalizeSource(source);
        if (localized.empty() || sources.find(localized) != std::wstring::npos) return;
        if (!sources.empty()) sources += L"、";
        sources += localized;
    };
    append_source(rich.wiki_source);
    append_source(rich.item_source);
    AppendUniqueRichField(body, L"资料来源      ", sources, seen);

    if (rich.effective_quality >= 0) {
        std::wstring quality = std::to_wstring(rich.effective_quality);
        if (rich.runtime_quality == rich.effective_quality &&
            rich.wiki_quality == rich.effective_quality) {
            quality += L"（游戏与维基一致）";
        } else {
            if (rich.runtime_quality >= 0)
                quality += L" · 游戏 " + std::to_wstring(rich.runtime_quality);
            if (rich.wiki_quality >= 0)
                quality += L" · 维基 " + std::to_wstring(rich.wiki_quality);
        }
        AppendRichField(body, L"品质          ", quality);
    }
    AppendUniqueRichField(body, L"数据标签      ", LocalizeTags(rich.tags), seen);
    AppendUniqueRichField(body, L"检索别名      ", ChineseRuns(rich.aliases), seen);

    const std::wstring combined_player_text = primary_effect + L"\n" + primary_notes;
    if (primary_effect.empty())
        AppendUniqueRichField(descriptions, L"效果摘要      ", rich.effect_summary,
                              description_seen);
    if (!SameRichText(rich.effective_description_zh, combined_player_text))
        AppendUniqueRichField(descriptions, L"合并说明      ",
                              rich.effective_description_zh, description_seen);
    if (!SameRichText(rich.runtime_description_zh, rich.effective_description_zh) &&
        !SameRichText(rich.runtime_description_zh, combined_player_text)) {
        AppendUniqueRichField(descriptions, L"游戏内说明    ",
                              rich.runtime_description_zh, description_seen);
    }
    if (!SameRichText(rich.wiki_desc_zh, primary_effect))
        AppendUniqueRichField(descriptions, L"维基说明      ", rich.wiki_desc_zh,
                              description_seen);
    if (!SameRichText(rich.wiki_effect, primary_effect) &&
        !SameRichText(rich.wiki_effect, rich.wiki_desc_zh)) {
        AppendUniqueRichField(descriptions, L"维基效果      ", rich.wiki_effect,
                              description_seen);
    }

    AppendUniqueRichField(technical, L"图鉴编号      ", FormatAppearance(rich.appearance),
                          technical_seen);
    AppendUniqueRichField(technical, L"解锁条件      ",
                          rich.unlock == L"0" ? L"默认解锁" : rich.unlock,
                          technical_seen);
    AppendUniqueRichField(technical, L"充能方式      ", FormatCharge(rich.charge),
                          technical_seen);
    AppendUniqueRichField(technical, L"子类型        ", rich.subtype, technical_seen);
    AppendUniqueRichField(technical, L"实体数据      ", rich.entity, technical_seen);
    AppendUniqueRichField(technical, L"泪弹数据      ", rich.tear, technical_seen);
    if (rich.quality_repp >= 0 && rich.quality_repp != rich.effective_quality)
        AppendRichField(technical, L"忏悔+品质     ", std::to_wstring(rich.quality_repp));
    if (rich.craft_quality >= 0)
        AppendRichField(technical, L"制作品质      ", std::to_wstring(rich.craft_quality));
    if (rich.craft_quality_repp >= 0 &&
        rich.craft_quality_repp != rich.craft_quality) {
        AppendRichField(technical, L"忏悔+制作品质 ",
                        std::to_wstring(rich.craft_quality_repp));
    }
    if (rich.shop_price >= 0)
        AppendRichField(technical, L"商店价格      ", std::to_wstring(rich.shop_price));
    if (rich.devil_price >= 0)
        AppendRichField(technical, L"恶魔房价格    ", std::to_wstring(rich.devil_price));

    std::wstring icon = LocalizeDbCode(rich.icon_status);
    if (!rich.runtime_icon_path.empty()) {
        const std::size_t slash = rich.runtime_icon_path.find_last_of(L"/\\");
        const std::wstring filename = slash == std::wstring::npos
            ? rich.runtime_icon_path : rich.runtime_icon_path.substr(slash + 1);
        if (!icon.empty()) icon += L" · ";
        icon += filename;
    }
    AppendUniqueRichField(technical, L"图标资料      ", icon, technical_seen);

    if (!SameRichText(LocalizeTags(rich.api_tag), LocalizeTags(rich.tags)) &&
        !SameRichText(LocalizeTags(rich.api_tag), LocalizeTags(rich.tag_repp))) {
        AppendUniqueRichField(technical, L"接口标签差异  ", LocalizeTags(rich.api_tag),
                              technical_seen);
    }
    if (!SameRichText(rich.api_appearance, rich.appearance))
        AppendUniqueRichField(technical, L"接口图鉴差异  ",
                              FormatAppearance(rich.api_appearance), technical_seen);
    if (!SameRichText(rich.api_unlock, rich.unlock))
        AppendUniqueRichField(technical, L"接口解锁差异  ", rich.api_unlock,
                              technical_seen);
    if (!SameRichText(FormatCharge(rich.api_charge), FormatCharge(rich.charge)))
        AppendUniqueRichField(technical, L"接口充能差异  ",
                              FormatCharge(rich.api_charge), technical_seen);
    if (!SameRichText(rich.api_subtype, rich.subtype))
        AppendUniqueRichField(technical, L"接口子类差异  ", rich.api_subtype,
                              technical_seen);
    if (!SameRichText(rich.api_entity, rich.entity))
        AppendUniqueRichField(technical, L"接口实体差异  ", rich.api_entity,
                              technical_seen);
    if (!SameRichText(rich.api_tear, rich.tear))
        AppendUniqueRichField(technical, L"接口泪弹差异  ", rich.api_tear,
                              technical_seen);
    if (rich.api_shop_price >= 0 && rich.api_shop_price != rich.shop_price)
        AppendRichField(technical, L"接口商店差异  ",
                        std::to_wstring(rich.api_shop_price));
    if (rich.api_devil_price >= 0 && rich.api_devil_price != rich.devil_price)
        AppendRichField(technical, L"接口恶魔差异  ",
                        std::to_wstring(rich.api_devil_price));
    if (!rich.applied_fallbacks.empty() && rich.applied_fallbacks != L"[]")
        AppendUniqueRichField(technical, L"资料补全      ",
                              ChineseRuns(rich.applied_fallbacks), technical_seen);

    std::wstring output;
    if (!body.empty()) output += L"\r\n◆ 完整数据库资料\r\n\r\n" + body;
    if (!descriptions.empty()) output += L"\r\n◇ 说明差异\r\n\r\n" + descriptions;
    if (!technical.empty()) output += L"\r\n◇ 技术字段\r\n\r\n" + technical;
    return output;
}

std::wstring RichPoolText(const ItemRichData& rich) {
    if (rich.pool_rules.empty()) return L"";
    std::wstring output = L"\r\n◇ 道具池权重（忏悔+）\r\n\r\n";
    for (const ItemPoolRule& pool : rich.pool_rules) {
        output += L"• " + (pool.pool_label.empty() ? pool.pool_key : pool.pool_label) +
            L" · 权重 " + RichNumber(pool.weight) +
            L" · 递减 " + RichNumber(pool.decrease_by) +
            L" · 移除阈值 " + RichNumber(pool.remove_on) + L"\r\n";
    }
    return output;
}

std::wstring RichSynergyText(const ItemRichData& rich,
                            const std::function<std::wstring(int)>& display_name,
                            std::vector<detail::ItemLink>& links) {
    if (rich.synergies.empty() && rich.transformations.empty()) return L"";
    std::wstring output;
    std::vector<std::wstring> seen;
    for (const ItemSynergyRecord& synergy : rich.synergies) {
        if (synergy.locale == L"en") continue;
        const std::wstring text = NormalizeRichText(synergy.text);
        const std::wstring canonical = CanonicalRichText(text);
        if (canonical.empty() ||
            std::find(seen.begin(), seen.end(), canonical) != seen.end()) continue;
        seen.push_back(canonical);
        if (synergy.partner_id > 0) {
            const std::wstring name = display_name(synergy.partner_id);
            const std::wstring label = L"关联道具 · " +
                (name == std::to_wstring(synergy.partner_id)
                    ? L"#" + name + L"（离线资料未收录）" : name);
            output += L"• " + label + L"\r\n  ";
            if (name != std::to_wstring(synergy.partner_id) &&
                std::none_of(links.begin(), links.end(), [&](const auto& link) {
                    return link.item_id == synergy.partner_id && link.label == label;
                })) links.push_back({synergy.partner_id, label});
        }
        output += text;
        if (!synergy.confidence.empty())
            output += L"\r\n  可信度：" + LocalizeDbCode(synergy.confidence);
        output += L"\r\n";
    }
    for (const ItemTransformationRecord& transformation : rich.transformations) {
        output += L"• 变身组合：" + transformation.set_name;
        if (transformation.minimum_count > 0)
            output += L"（至少 " + std::to_wstring(transformation.minimum_count) + L" 件）";
        if (!transformation.bonus.empty()) output += L"：" + transformation.bonus;
        output += L"\r\n";
    }
    return TrimDetailText(output);
}

std::wstring RichReviewText(const ItemRichData& rich) {
    if (rich.merge_state.empty() && rich.review_summary.empty() && rich.reviews.empty())
        return L"";
    const std::wstring state = LocalizeDbCode(rich.merge_state);
    std::wstring output = L"\r\n◆ 数据审核\r\n\r\n";
    output += L"合并状态      " + (state.empty() ? L"未标注" : state);
    if (!rich.name_zh_status.empty())
        output += L" · 名称 " + LocalizeDbCode(rich.name_zh_status);
    if (!rich.description_zh_status.empty())
        output += L" · 说明 " + LocalizeDbCode(rich.description_zh_status);
    if (!rich.icon_status.empty())
        output += L" · 图标 " + LocalizeDbCode(rich.icon_status);
    output += L"\r\n";
    if (rich.reviews.empty() && !rich.review_summary.empty())
        output += L"\r\n" + NormalizeRichText(rich.review_summary) + L"\r\n";
    for (const ItemReviewRecord& review : rich.reviews) {
        if (review.field == L"title_en" || review.field == L"description_en") continue;
        output += L"\r\n• " + LocalizeReviewField(review.field) +
            L" · 优先级 " + std::to_wstring(review.priority) +
            L" · " + LocalizeDbCode(review.status) + L"\r\n";
        const auto review_value = [](const std::wstring& value) {
            if (value.empty()) return std::wstring{};
            const std::wstring chinese = ChineseRuns(value);
            return chinese.empty() ? LocalizeDlc(LocalizeDbCode(value)) : chinese;
        };
        const std::wstring current = review_value(review.current_value);
        const std::wstring offline = review_value(review.offline_value);
        const std::wstring suggested = review_value(review.suggested_value);
        AppendRichField(output, L"  当前资料    ", current);
        if (!SameRichText(offline, current))
            AppendRichField(output, L"  离线资料    ", offline);
        if (!SameRichText(suggested, current) && !SameRichText(suggested, offline))
            AppendRichField(output, L"  建议采用    ", suggested);
        AppendRichField(output, L"  原因        ", review.reason);
        AppendRichField(output, L"  备注        ", review.notes);
    }
    for (const ItemConflictRecord& conflict : rich.conflicts) {
        output += L"\r\n• 冲突道具 #" + std::to_wstring(conflict.partner_id) +
            L" · " + LocalizeDbCode(conflict.severity) + L"\r\n";
        AppendRichField(output, L"  原因        ", conflict.reason);
    }
    return output;
}

std::wstring RichSourceText(const ItemRichData& rich,
                            const std::wstring& primary_url) {
    std::wstring output;
    if (!rich.source_document.empty())
        output += L"\r\n◆ 数据来源文档\r\n\r\n" + LocalizeSource(rich.source_document) + L"\r\n";
    std::wstring sources;
    for (const ItemSourceRecord& source : rich.sources) {
        if (!primary_url.empty() && source.url == primary_url) continue;
        if (source.url.empty() && source.label.empty()) continue;
        sources += L"• " + LocalizeSource(source.label);
        if (!source.locale.empty() && source.locale != L"en")
            sources += L" · " + LocalizeDbCode(source.locale);
        if (source.revision != 0)
            sources += L" · 修订 #" + std::to_wstring(source.revision);
        sources += L"\r\n";
        if (!source.url.empty()) sources += L"  来源地址：" + source.url + L"\r\n";
        if (!source.license.empty())
            sources += L"  使用许可：" + LocalizeLicense(source.license) + L"\r\n";
        if (!source.fetched_at.empty())
            sources += L"  收录时间：" + FormatSourceTime(source.fetched_at) + L"\r\n";
    }
    if (!sources.empty()) {
        output += L"\r\n◆ 其他来源记录\r\n\r\n" + sources;
    }
    if (!rich.media.empty()) {
        output += L"\r\n◆ 媒体关联\r\n\r\n";
        for (const ItemMediaRecord& media : rich.media) {
            output += L"• " + (media.role.empty() ? L"媒体" : LocalizeDbCode(media.role)) +
                (media.title.empty() ? L"" : L" · " + media.title);
            if (media.animated) output += L" · 动态";
            if (!media.match_status.empty()) output += L" · " + LocalizeDbCode(media.match_status);
            if (!media.local_path.empty()) output += L"\r\n  本地文件：" + media.local_path;
            output += L"\r\n";
        }
    }
    return output;
}

void SetListItemId(HWND list, LRESULT index, int item_id) {
    if (list != nullptr && index != LB_ERR && index != LB_ERRSPACE) {
        SendMessageW(list, LB_SETITEMDATA, static_cast<WPARAM>(index),
                     static_cast<LPARAM>(item_id));
    }
}

int SelectedListItemId(HWND list) {
    if (list == nullptr) return 0;
    const LRESULT selected = SendMessageW(list, LB_GETCURSEL, 0, 0);
    if (selected == LB_ERR) return 0;
    const LRESULT data = SendMessageW(list, LB_GETITEMDATA,
                                     static_cast<WPARAM>(selected), 0);
    return data == LB_ERR ? 0 : static_cast<int>(data);
}

struct ListViewState {
    int selected_id = 0;
    int top_id = 0;
};

ListViewState CaptureListViewState(HWND list) {
    ListViewState state{};
    if (list == nullptr) return state;
    state.selected_id = SelectedListItemId(list);
    const LRESULT top = SendMessageW(list, LB_GETTOPINDEX, 0, 0);
    if (top != LB_ERR) {
        const LRESULT data = SendMessageW(list, LB_GETITEMDATA,
                                         static_cast<WPARAM>(top), 0);
        if (data != LB_ERR) state.top_id = static_cast<int>(data);
    }
    return state;
}

void RestoreListViewState(HWND list, const ListViewState& state) {
    if (list == nullptr) return;
    const LRESULT count = SendMessageW(list, LB_GETCOUNT, 0, 0);
    int selected_index = -1;
    int top_index = -1;
    for (LRESULT index = 0; index < count; ++index) {
        const LRESULT data = SendMessageW(list, LB_GETITEMDATA,
                                         static_cast<WPARAM>(index), 0);
        if (data == state.selected_id && state.selected_id > 0)
            selected_index = static_cast<int>(index);
        if (data == state.top_id && state.top_id > 0)
            top_index = static_cast<int>(index);
    }
    if (selected_index >= 0)
        SendMessageW(list, LB_SETCURSEL, static_cast<WPARAM>(selected_index), 0);
    if (top_index >= 0)
        SendMessageW(list, LB_SETTOPINDEX, static_cast<WPARAM>(top_index), 0);
}

struct RecommendationRow {
    int item_id = 0;
    std::wstring text;
};

std::wstring ListItemText(HWND list, int index) {
    const LRESULT length = SendMessageW(
        list, LB_GETTEXTLEN, static_cast<WPARAM>(index), 0);
    if (length == LB_ERR || length < 0) return L"";
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    if (SendMessageW(list, LB_GETTEXT, static_cast<WPARAM>(index),
                     reinterpret_cast<LPARAM>(text.data())) == LB_ERR) return L"";
    text.resize(static_cast<std::size_t>(length));
    return text;
}

bool ApplyRecommendationRows(HWND list,
                             const std::vector<RecommendationRow>& rows) {
    if (list == nullptr) return false;
    const ListViewState state = CaptureListViewState(list);
    bool changed = false;
    const bool redraw_suspended = ui::SuspendRedrawIfVisible(list);
    for (std::size_t index = 0; index < rows.size(); ++index) {
        const RecommendationRow& row = rows[index];
        LRESULT count = SendMessageW(list, LB_GETCOUNT, 0, 0);
        int current_id = 0;
        if (index < static_cast<std::size_t>(
                (std::max)(count, static_cast<LRESULT>(0)))) {
            const LRESULT data = SendMessageW(
                list, LB_GETITEMDATA, static_cast<WPARAM>(index), 0);
            current_id = data == LB_ERR ? 0 : static_cast<int>(data);
        }
        if (current_id == row.item_id &&
            index < static_cast<std::size_t>(
                (std::max)(count, static_cast<LRESULT>(0)))) {
            if (ListItemText(list, static_cast<int>(index)) == row.text) continue;
            SendMessageW(list, LB_DELETESTRING, static_cast<WPARAM>(index), 0);
        } else {
            for (LRESULT search = static_cast<LRESULT>(index) + 1;
                 search < count; ++search) {
                const LRESULT data = SendMessageW(
                    list, LB_GETITEMDATA, static_cast<WPARAM>(search), 0);
                if (data == row.item_id) {
                    SendMessageW(list, LB_DELETESTRING,
                                 static_cast<WPARAM>(search), 0);
                    break;
                }
            }
        }
        const LRESULT inserted = SendMessageW(
            list, LB_INSERTSTRING, static_cast<WPARAM>(index),
            reinterpret_cast<LPARAM>(row.text.c_str()));
        SetListItemId(list, inserted, row.item_id);
        changed = true;
    }
    for (;;) {
        const LRESULT count = SendMessageW(list, LB_GETCOUNT, 0, 0);
        if (count <= static_cast<LRESULT>(rows.size())) break;
        SendMessageW(list, LB_DELETESTRING, static_cast<WPARAM>(count - 1), 0);
        changed = true;
    }
    RestoreListViewState(list, state);
    ui::ResumeRedrawIfSuspended(list, redraw_suspended, changed);
    return changed;
}

void StabilizeRecommendationOrder(
    std::vector<RecommendationEntry>& entries,
    const std::vector<int>& previous_order,
    const std::unordered_map<int, int>& previous_scores,
    std::size_t limit) {
    std::unordered_map<int, std::size_t> previous_rank;
    for (std::size_t index = 0; index < previous_order.size(); ++index)
        previous_rank.emplace(previous_order[index], index);
    const auto adjusted_score = [&](const RecommendationEntry& entry) {
        return entry.score + (previous_rank.contains(entry.item_id) ? 3 : 0);
    };
    std::stable_sort(entries.begin(), entries.end(), [&](const auto& left,
                                                          const auto& right) {
        const int left_adjusted = adjusted_score(left);
        const int right_adjusted = adjusted_score(right);
        const auto left_rank = previous_rank.find(left.item_id);
        const auto right_rank = previous_rank.find(right.item_id);
        if (left_adjusted != right_adjusted) return left_adjusted > right_adjusted;
        if (left_rank != previous_rank.end() && right_rank != previous_rank.end())
            return left_rank->second < right_rank->second;
        const int left_previous = previous_scores.contains(left.item_id)
            ? previous_scores.at(left.item_id) : -1;
        const int right_previous = previous_scores.contains(right.item_id)
            ? previous_scores.at(right.item_id) : -1;
        if (left_previous != right_previous) return left_previous > right_previous;
        return left.item_id < right.item_id;
    });
    if (entries.size() > limit) entries.resize(limit);
}

std::wstring WikiDescriptionSection(const std::wstring& description,
                                    const std::wstring& marker,
                                    const std::wstring& next_marker = L"") {
    const std::size_t begin_found = description.find(marker);
    if (begin_found == std::wstring::npos) return L"";
    const std::size_t begin = begin_found + marker.size();
    const std::size_t end = next_marker.empty()
        ? std::wstring::npos : description.find(next_marker, begin);
    return HumanizeWikiMarkup(TrimDetailText(description.substr(
        begin, end == std::wstring::npos ? end : end - begin)));
}

RiskAssessment AssessRiskMention(const std::wstring& text_value) {
    RiskAssessment result;
    const std::wstring text = Lowercase(text_value);
    if (text.empty()) return result;
    constexpr std::array<const wchar_t*, 5> fatal_words{
        L"角色直接死亡", L"角色立即死亡", L"角色会死亡", L"杀死角色", L"消灭角色"};
    constexpr std::array<const wchar_t*, 5> high_words{
        L"自伤", L"伤害角色", L"对角色造成", L"容易误伤", L"主动造成伤害"};
    constexpr std::array<const wchar_t*, 6> conflict_words{
        L"完全无效", L"不生效", L"无法生效", L"覆盖原有", L"替换攻击", L"攻击方式改为"};
    constexpr std::array<const wchar_t*, 5> information_words{
        L"不叠加", L"不受影响", L"降低", L"收益较低", L"效果较弱"};
    const auto contains_any = [&](const auto& words) {
        return std::any_of(words.begin(), words.end(), [&](const wchar_t* word) {
            return text.find(word) != std::wstring::npos;
        });
    };
    if (contains_any(fatal_words)) {
        result.level = RiskLevel::fatal;
        result.reason = L"资料警告：该组合明确描述了角色死亡结果。";
    } else if (contains_any(high_words)) {
        result.level = RiskLevel::high;
        result.reason = L"资料警告：该组合具有明确自伤风险。";
    } else if (contains_any(conflict_words)) {
        result.level = RiskLevel::conflict;
        result.reason = L"资料提醒：该组合存在无效或攻击覆盖。";
    } else if (contains_any(information_words)) {
        result.level = RiskLevel::information;
        result.reason = L"资料提醒：该组合存在部分收益折损。";
    }
    return result;
}

std::wstring JoinReasons(const std::vector<std::wstring>& reasons) {
    std::wstring result;
    for (const auto& reason : reasons) {
        if (reason.empty() || result.find(reason) != std::wstring::npos) continue;
        if (!result.empty()) result += L" · ";
        result += reason;
    }
    return result;
}

std::wstring ScoreBreakdownText(const recommendation::ScoreBreakdown& score) {
    std::wstring result = L"质量 " + std::to_wstring(score.base);
    const auto append = [&](const wchar_t* label, int value) {
        if (value == 0) return;
        result += L" · ";
        result += label;
        result += L" ";
        if (value > 0) result += L"+";
        result += std::to_wstring(value);
    };
    append(L"协同", score.synergy);
    append(L"角色", score.character);
    append(L"属性", score.attribute);
    append(L"阶段", score.stage);
    append(L"资源", score.resource);
    append(L"风险", score.risk);
    return result;
}

bool RuleScopesOverlap(const SynergyRule& left, const SynergyRule& right) {
    if (left.player_type >= 0 && right.player_type >= 0 &&
        left.player_type != right.player_type) return false;
    if (left.room_type >= 0 && right.room_type >= 0 &&
        left.room_type != right.room_type) return false;
    const int left_end = left.max_stage == 0
        ? (std::numeric_limits<int>::max)() : left.max_stage;
    const int right_end = right.max_stage == 0
        ? (std::numeric_limits<int>::max)() : right.max_stage;
    return (std::max)(left.min_stage, right.min_stage) <=
           (std::min)(left_end, right_end);
}

std::wstring RuleId(const SynergyRule& rule) {
    return std::wstring(rule.id.begin(), rule.id.end());
}

std::string RuleSignature(const SynergyRule& rule) {
    int first = rule.trigger;
    int second = rule.partner;
    if (rule.kind == recommendation::RecommendationRuleKind::synergy &&
        first > second) std::swap(first, second);
    return std::to_string(static_cast<int>(rule.kind)) + "|" +
        std::to_string(first) + "|" + std::to_string(second) + "|" +
        std::to_string(rule.player_type) + "|" +
        std::to_string(rule.min_stage) + "|" +
        std::to_string(rule.max_stage) + "|" +
        std::to_string(rule.room_type);
}

std::wstring SearchSignature(
    const std::wstring& query, const std::wstring& compact_query,
    const search::FilterOptions& options, int sort_mode,
    std::uint64_t index_generation, const std::unordered_set<int>& owned_ids) {
    std::wstring signature = std::to_wstring(index_generation) + L"\n" + query +
        L"\n" + compact_query + L"\n" + std::to_wstring(options.quality_filter) +
        L"\n" + std::wstring(options.type_value) + L"\n" +
        std::wstring(options.tag_token) + L"\n" + std::wstring(options.dlc_value) +
        L"\n" + std::wstring(options.pool_value) + L"\n" +
        std::to_wstring(options.owned_filter) + L"\n" +
        std::to_wstring(options.recommendation_filter) + L"\n" +
        std::to_wstring(sort_mode) + L"\n";
    std::vector<int> sorted_owned(owned_ids.begin(), owned_ids.end());
    std::sort(sorted_owned.begin(), sorted_owned.end());
    for (const int id : sorted_owned) {
        signature += std::to_wstring(id);
        signature.push_back(L',');
    }
    return signature;
}

std::wstring RecommendationSignature(const ItemLibraryViewContext& context) {
    std::wstring signature =
        std::to_wstring(context.inventory_active ? 1 : 0) + L"\n" +
        std::to_wstring(context.game_context_available ? 1 : 0) + L"\n" +
        std::to_wstring(context.stage) + L"\n" +
        std::to_wstring(context.stage_type) + L"\n" +
        std::to_wstring(context.room_type) + L"\n" +
        std::to_wstring(context.difficulty) + L"\n";
    if (context.player == nullptr) {
        signature += L"no-player\n";
    } else {
        const auto& player = *context.player;
        signature += std::to_wstring(player.flags) + L"\n" +
            std::to_wstring(player.player_type) + L"\n" +
            std::to_wstring(player.hearts) + L"\n" +
            std::to_wstring(player.soul_hearts) + L"\n" +
            std::to_wstring(player.bone_hearts) + L"\n" +
            std::to_wstring(player.coins) + L"\n" +
            std::to_wstring(player.bombs) + L"\n" +
            std::to_wstring(player.keys) + L"\n" +
            std::to_wstring(player.damage) + L"\n" +
            std::to_wstring(player.move_speed) + L"\n" +
            std::to_wstring(player.tear_range) + L"\n" +
            std::to_wstring(player.shot_speed) + L"\n" +
            std::to_wstring(player.tear_height) + L"\n" +
            std::to_wstring(player.max_fire_delay) + L"\n" +
            std::to_wstring(player.luck) + L"\n" +
            std::to_wstring(player.weapon_type_mask) + L"\n" +
            std::to_wstring(player.combat_flags) + L"\n" +
            std::to_wstring(player.extra_lives) + L"\n";
        for (std::size_t slot = 0; slot < isaac_lens::kActiveSlotCount; ++slot) {
            signature += std::to_wstring(player.active_items[slot]) + L":" +
                std::to_wstring(player.active_charges[slot]) + L":" +
                std::to_wstring(player.battery_charges[slot]) + L",";
        }
        signature.push_back(L'\n');
    }
    if (context.collectibles != nullptr) {
        std::vector<std::pair<int, int>> items;
        items.reserve(context.collectibles->size());
        for (const auto& stack : *context.collectibles)
            items.emplace_back(stack.item_id, stack.count);
        std::sort(items.begin(), items.end());
        for (const auto& [item_id, count] : items) {
            signature += std::to_wstring(item_id) + L":" +
                std::to_wstring(count) + L",";
        }
    }
    return signature;
}

} // namespace

std::wstring ItemLibraryController::DisplayName(int item_id) const {
    std::lock_guard lock(names_mutex_);
    const auto rich = rich_item_data_.find(item_id);
    if (rich != rich_item_data_.end() &&
        !rich->second.wiki_official_title_zh.empty())
        return rich->second.wiki_official_title_zh + L" [" +
            std::to_wstring(item_id) + L"]";
    const auto found = item_names_.find(item_id);
    if (found != item_names_.end() && !ChineseRuns(found->second).empty())
        return found->second + L" [" + std::to_wstring(item_id) + L"]";
    if (rich != rich_item_data_.end() && !rich->second.effective_title_zh.empty())
        return rich->second.effective_title_zh + L" [" + std::to_wstring(item_id) + L"]";
    return std::to_wstring(item_id);
}

std::wstring ItemLibraryController::Description(int item_id) const {
    std::lock_guard lock(names_mutex_);
    const auto found = item_descriptions_.find(item_id);
    if (found != item_descriptions_.end() && !found->second.empty()) return found->second;
    const auto rich = rich_item_data_.find(item_id);
    if (rich != rich_item_data_.end()) {
        if (!rich->second.runtime_description_zh.empty()) return rich->second.runtime_description_zh;
        if (!rich->second.effective_description_zh.empty()) return rich->second.effective_description_zh;
    }
    return L"暂无中文说明。";
}

const ItemMetadata* ItemLibraryController::FindMetadata(int item_id) const {
    const auto found = metadata_.find(item_id);
    return found == metadata_.end() ? nullptr : &found->second;
}

int ItemLibraryController::Quality(int item_id) const {
    const bool prefer_pre_repp =
        active_game_family_ != game_build::Family::repentance_plus &&
        active_game_family_ != game_build::Family::unknown;
    if (prefer_pre_repp) {
        if (const auto rich = rich_item_data_.find(item_id);
            rich != rich_item_data_.end() && rich->second.wiki_quality >= 0) {
            return rich->second.wiki_quality;
        }
        if (const auto wiki = wiki_items_.find(item_id);
            wiki != wiki_items_.end() && wiki->second.quality >= 0) {
            return wiki->second.quality;
        }
    }
    if (const ItemMetadata* metadata = FindMetadata(item_id);
        metadata != nullptr && metadata->quality >= 0) {
        return metadata->quality;
    }
    if (const auto rich = rich_item_data_.find(item_id);
        rich != rich_item_data_.end()) {
        if (rich->second.quality_repp >= 0) return rich->second.quality_repp;
        if (rich->second.effective_quality >= 0) return rich->second.effective_quality;
    }
    const auto wiki = wiki_items_.find(item_id);
    return wiki == wiki_items_.end() ? -1 : wiki->second.quality;
}

std::wstring ItemLibraryController::SortName(int item_id) const {
    {
        std::lock_guard lock(names_mutex_);
        const auto rich = rich_item_data_.find(item_id);
        if (rich != rich_item_data_.end() &&
            !rich->second.wiki_official_title_zh.empty())
            return rich->second.wiki_official_title_zh;
        const auto local = item_names_.find(item_id);
        if (local != item_names_.end() && !ChineseRuns(local->second).empty()) return local->second;
    }
    const auto rich = rich_item_data_.find(item_id);
    if (rich != rich_item_data_.end() && !rich->second.effective_title_zh.empty())
        return rich->second.effective_title_zh;
    const auto wiki = wiki_items_.find(item_id);
    return wiki == wiki_items_.end() || !wiki->second.chinese
        ? std::to_wstring(item_id) : wiki->second.title;
}

std::unordered_set<std::wstring> ItemLibraryController::Tags(int item_id) const {
    std::unordered_set<std::wstring> result;
    const ItemMetadata* metadata = FindMetadata(item_id);
    if (metadata == nullptr) return result;
    if (!metadata->tag_tokens.empty()) return metadata->tag_tokens;
    const std::wstring_view view(metadata->tags);
    std::size_t pos = 0;
    while (pos < view.size()) {
        while (pos < view.size() && (view[pos] == L' ' || view[pos] == L'\t' ||
               view[pos] == L'\r' || view[pos] == L'\n')) {
            ++pos;
        }
        const std::size_t start = pos;
        while (pos < view.size() && view[pos] != L' ' && view[pos] != L'\t' &&
               view[pos] != L'\r' && view[pos] != L'\n') {
            ++pos;
        }
        if (pos > start) result.insert(Lowercase(std::wstring(view.substr(start, pos - start))));
    }
    return result;
}

std::wstring ItemLibraryController::PoolLabel(int item_id) const {
    const auto found = pool_labels_.find(item_id);
    return found == pool_labels_.end() ? L"无随机道具池（忏悔+）" : found->second;
}

std::size_t ItemLibraryController::LoadNames(
    const std::filesystem::path& game_directory) {
    std::unordered_map<int, std::wstring> loaded;
    const std::size_t count = database::LoadItemNames(game_directory, loaded);
    std::lock_guard lock(names_mutex_);
    item_names_ = std::move(loaded);
    InvalidateRecommendationCache();
    return count;
}

std::size_t ItemLibraryController::LoadDescriptions(
    const std::filesystem::path& game_directory) {
    std::unordered_map<int, std::wstring> loaded;
    const std::size_t count = database::LoadItemDescriptions(game_directory, loaded);
    std::lock_guard lock(names_mutex_);
    item_descriptions_ = std::move(loaded);
    local_description_count_ = count;
    InvalidateRecommendationCache();
    return count;
}

std::size_t ItemLibraryController::LoadWikiCaches(
    const std::filesystem::path& directory,
    const ItemLibraryViewContext& context) {
    std::unordered_map<int, std::wstring> local_names;
    {
        std::lock_guard lock(names_mutex_);
        local_names = item_names_;
    }
    const std::size_t count = database::LoadWikiCaches(
        directory, wiki_english_items_, wiki_items_, local_names,
        wiki_fetched_at_, chinese_wiki_count_);
    RebuildWikiSynergyIndex();
    InvalidateRecommendationCache();
    if (context.app != nullptr && context.app->data_text != nullptr) {
        SetText(context.app->data_text,
                L"资料 · " + std::to_wstring(wiki_items_.size()) + L" 条中文记录");
    }
    return count;
}

void ItemLibraryController::MergeWikiFallbacksIntoLocalNames() {
    std::lock_guard lock(names_mutex_);
    for (const auto& [item_id, wiki] : wiki_items_) {
        if (!wiki.chinese) continue;
        if (!wiki.title.empty()) item_names_[item_id] = wiki.title;
        if (!wiki.description.empty()) item_descriptions_[item_id] = wiki.description;
    }
    for (const auto& [item_id, rich] : rich_item_data_) {
        if (item_names_.find(item_id) == item_names_.end() && !rich.effective_title_zh.empty())
            item_names_[item_id] = rich.effective_title_zh;
        if (item_descriptions_.find(item_id) == item_descriptions_.end()) {
            if (!rich.runtime_description_zh.empty()) item_descriptions_[item_id] = rich.runtime_description_zh;
            else if (!rich.effective_description_zh.empty()) item_descriptions_[item_id] = rich.effective_description_zh;
        }
    }
    local_description_count_ = item_descriptions_.size();
    InvalidateRecommendationCache();
}

std::size_t ItemLibraryController::LoadSearchAliases(
    const std::filesystem::path& source) {
    const std::size_t count = database::LoadSearchAliases(
        source, search_aliases_by_id_);
    RebuildWikiSynergyIndex();
    return count;
}

std::size_t ItemLibraryController::LoadMetadata(
    const std::filesystem::path& source) {
    const std::size_t count = database::LoadItemMetadata(source, metadata_);
    InvalidateRecommendationCache();
    return count;
}

std::size_t ItemLibraryController::LoadItemPools(
    const std::filesystem::path& source) {
    return database::LoadItemPools(source, pool_memberships_, pool_labels_);
}

std::size_t ItemLibraryController::LoadItemEffects(
    const std::filesystem::path& source) {
    const std::size_t count = recommendation::LoadItemEffects(
        source, item_effects_, item_effect_version_, item_effect_diagnostics_);
    if (count == 0) {
        item_effects_ = recommendation::BuiltInItemEffects();
        item_effect_version_ = L"内置降级效果表";
    }
    for (auto effect = item_effects_.begin(); effect != item_effects_.end();) {
        if (metadata_.contains(effect->first) || wiki_items_.contains(effect->first)) {
            ++effect;
            continue;
        }
        item_effect_diagnostics_.push_back(
            L"道具效果 ID " + std::to_wstring(effect->first) +
            L" 不存在，已隔离。");
        effect = item_effects_.erase(effect);
    }
    InvalidateRecommendationCache();
    return item_effects_.size();
}

std::size_t ItemLibraryController::LoadRecommendationRules(
    const std::filesystem::path& source) {
    const std::size_t count = recommendation::LoadRules(
        source, recommendation_rules_, recommendation_rule_version_,
        recommendation_rule_diagnostics_);
    if (count == 0) {
        recommendation_rules_ = recommendation::BuiltInRules();
        recommendation_rule_version_ = L"内置降级规则";
    }
    ValidateRecommendationRules();
    if (recommendation_rules_.empty()) {
        recommendation_rule_diagnostics_.push_back(
            L"外置规则均未通过语义自检，已启用内置降级规则。");
        recommendation_rules_ = recommendation::BuiltInRules();
        recommendation_rule_version_ = L"内置降级规则";
        ValidateRecommendationRules();
    }
    InvalidateRecommendationCache();
    return recommendation_rules_.size();
}

std::size_t ItemLibraryController::LoadRichDatabase(
    const std::filesystem::path& source) {
    const rich_database::LoadResult result = rich_database::LoadItemDetails(
        source, rich_item_data_);
    rich_database_diagnostic_ = result.diagnostic;
    return result.item_count;
}

const ItemRichData* ItemLibraryController::RichData(int item_id) const noexcept {
    const auto found = rich_item_data_.find(item_id);
    return found == rich_item_data_.end() ? nullptr : &found->second;
}

std::size_t ItemLibraryController::RebuildWikiSynergyIndex() {
    wiki_synergy_index_.clear();
    wiki_synergy_pair_count_ = 0;
    std::unordered_map<std::wstring, std::vector<int>> title_index;
    title_index.reserve(wiki_items_.size() * 3);
    const auto add_names = [&](int item_id, const std::wstring& names) {
        std::size_t begin = 0;
        while (begin <= names.size()) {
            const std::size_t end = names.find_first_of(L"\r\n|", begin);
            const std::wstring name = Lowercase(TrimListToken(names.substr(
                begin, end == std::wstring::npos ? end : end - begin)));
            if (!name.empty()) title_index[name].push_back(item_id);
            if (end == std::wstring::npos) break;
            begin = end + 1;
            while (begin < names.size() &&
                   (names[begin] == L'\r' || names[begin] == L'\n' ||
                    names[begin] == L'|')) ++begin;
        }
    };
    for (const auto& [item_id, item] : wiki_items_) {
        add_names(item_id, item.title);
    }
    for (const auto& [item_id, item] : wiki_english_items_) {
        add_names(item_id, item.title);
    }
    {
        std::lock_guard lock(names_mutex_);
        for (const auto& [item_id, name] : item_names_) add_names(item_id, name);
    }
    for (const auto& [item_id, aliases] : search_aliases_by_id_)
        add_names(item_id, aliases);
    for (auto& [title, ids] : title_index) {
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    }

    for (const auto& [source_id, item] : wiki_items_) {
        if (item.synergies.empty()) continue;
        std::unordered_map<int, std::wstring> candidates;
        const std::wstring_view syn_view(item.synergies);
        std::size_t line_start = 0;
        while (line_start <= syn_view.size()) {
            const std::size_t line_end = syn_view.find(L'\n', line_start);
            std::wstring_view line = line_end == std::wstring_view::npos
                ? syn_view.substr(line_start)
                : syn_view.substr(line_start, line_end - line_start);
            if (!line.empty() && line.back() == L'\r') line.remove_suffix(1);
            if (const std::size_t colon = line.find_first_of(L"：:");
                colon != std::wstring_view::npos) {
                const std::wstring_view names = line.substr(0, colon);
                const std::wstring effect = HumanizeWikiMarkup(
                    TrimDetailText(std::wstring(line.substr(colon + 1))));
                if (!effect.empty()) {
                    std::size_t begin = 0;
                    for (;;) {
                        const std::size_t slash = names.find(L'/', begin);
                        const std::wstring token = Lowercase(TrimListToken(std::wstring(names.substr(
                            begin, slash == std::wstring_view::npos ? slash : slash - begin))));
                        const auto title = title_index.find(token);
                        if (title != title_index.end()) {
                            for (int candidate : title->second) {
                                if (candidate != source_id)
                                    candidates.try_emplace(candidate, effect);
                            }
                        }
                        if (slash == std::wstring_view::npos) break;
                        begin = slash + 1;
                    }
                }
            }
            if (line_end == std::wstring_view::npos) break;
            line_start = line_end + 1;
        }
        if (candidates.empty()) continue;
        std::vector<recommendation::WikiSynergyLink> links;
        links.reserve(candidates.size());
        for (auto& [candidate, effect] : candidates)
            links.push_back({candidate, std::move(effect)});
        std::sort(links.begin(), links.end(), [](const auto& left, const auto& right) {
            return left.item_id < right.item_id;
        });
        wiki_synergy_pair_count_ += candidates.size();
        wiki_synergy_index_.emplace(source_id, std::move(links));
    }
    InvalidateRecommendationCache();
    return wiki_synergy_pair_count_;
}

void ItemLibraryController::ValidateRecommendationRules() {
    bool passed = std::none_of(
        recommendation_rule_diagnostics_.begin(),
        recommendation_rule_diagnostics_.end(),
        [](const std::wstring& message) {
            return message.find(L"字段数量") != std::wstring::npos ||
                   message.find(L"内容无效") != std::wstring::npos;
        });
    std::unordered_set<std::string> signatures;
    std::vector<SynergyRule> accepted;
    accepted.reserve(recommendation_rules_.size());
    const auto item_exists = [&](int item_id) {
        return item_id > 0 && (metadata_.contains(item_id) ||
            wiki_items_.contains(item_id) ||
            wiki_english_items_.contains(item_id));
    };
    const auto is_quest_item = [&](int item_id) {
        const auto metadata = metadata_.find(item_id);
        return metadata != metadata_.end() &&
            metadata->second.tag_tokens.contains(L"quest");
    };
    const auto reject = [&](const SynergyRule& rule,
                            const std::wstring& reason) {
        passed = false;
        recommendation_rule_diagnostics_.push_back(
            L"规则 " + RuleId(rule) + L"：" + reason + L"，已隔离。");
    };

    for (const auto& rule : recommendation_rules_) {
        if (rule.id.empty() || rule.reason.empty() || rule.source.empty()) {
            reject(rule, L"ID、理由或来源为空");
            continue;
        }
        if (rule.player_type < -1 || rule.player_type > 40 ||
            rule.min_stage < 0 || rule.min_stage > 13 ||
            rule.max_stage < 0 || rule.max_stage > 13 ||
            (rule.max_stage > 0 && rule.max_stage < rule.min_stage) ||
            rule.room_type < -1 || rule.room_type > 32) {
            reject(rule, L"角色、关卡或房间条件越界");
            continue;
        }
        if (!item_exists(rule.partner)) {
            reject(rule, L"目标道具 ID 不存在");
            continue;
        }
        if (rule.kind == recommendation::RecommendationRuleKind::synergy) {
            if (!item_exists(rule.trigger)) {
                reject(rule, L"触发道具 ID 不存在");
                continue;
            }
            if (rule.trigger == rule.partner) {
                reject(rule, L"触发道具与目标道具相同");
                continue;
            }
            if (is_quest_item(rule.trigger) || is_quest_item(rule.partner)) {
                reject(rule, L"协同候选包含任务道具");
                continue;
            }
            if (rule.score_modifier <= 0 ||
                rule.risk_level != recommendation::RiskLevel::none) {
                reject(rule, L"协同分数或风险字段语义不合法");
                continue;
            }
        } else {
            if (rule.trigger != 0 || rule.score_modifier != 0 ||
                rule.risk_level == recommendation::RiskLevel::none) {
                reject(rule, L"风险规则字段语义不合法");
                continue;
            }
        }
        if (!signatures.insert(RuleSignature(rule)).second) {
            reject(rule, L"规则条件和道具组合重复");
            continue;
        }
        accepted.push_back(rule);
    }
    recommendation_rules_ = std::move(accepted);

    for (const auto& synergy : recommendation_rules_) {
        if (synergy.kind != recommendation::RecommendationRuleKind::synergy ||
            synergy.score_modifier < 30) continue;
        for (const auto& risk : recommendation_rules_) {
            if (risk.kind != recommendation::RecommendationRuleKind::risk ||
                risk.risk_level != recommendation::RiskLevel::fatal ||
                (risk.partner != synergy.trigger &&
                 risk.partner != synergy.partner) ||
                !RuleScopesOverlap(synergy, risk)) continue;
            passed = false;
            recommendation_rule_diagnostics_.push_back(
                L"规则 " + RuleId(synergy) + L" 与致命风险规则 " +
                RuleId(risk) + L" 在相同上下文重叠；已保留两者并让致命风险优先。");
        }
    }
    recommendation_rule_self_check_passed_ = passed &&
        !recommendation_rules_.empty();
}

std::size_t ItemLibraryController::LoadManifest(
    const std::filesystem::path& source,
    const ItemLibraryViewContext& context) {
    const std::size_t count = database::LoadManifest(source, offline_database_);
    if (context.app != nullptr && context.app->data_text != nullptr) {
        if (offline_database_.loaded) {
            SetText(context.app->data_text,
                    L"资料 · 离线数据库 v" +
                    std::to_wstring(offline_database_.schema_version) + L" · " +
                    std::to_wstring(offline_database_.item_count) + L" 条 · 离线");
        } else {
            SetText(context.app->data_text, L"资料 · 离线数据库清单未载入");
        }
    }
    return count;
}

void ItemLibraryController::RebuildSearchIndex() {
    std::unordered_map<int, std::wstring> item_names;
    {
        std::lock_guard lock(names_mutex_);
        item_names = item_names_;
    }
    auto aliases = search_aliases_by_id_;
    std::unordered_map<int, std::wstring> official_names;
    official_names.reserve(rich_item_data_.size());
    for (const auto& [item_id, rich] : rich_item_data_) {
        if (rich.wiki_official_title_zh.empty()) continue;
        official_names.emplace(item_id, rich.wiki_official_title_zh);
        if (!rich.wiki_name_list.empty()) {
            std::wstring& words = aliases[item_id];
            if (!words.empty()) words.push_back(L'\n');
            words += rich.wiki_name_list;
        }
    }
    search::ApplyOfficialDisplayNames(item_names, aliases, official_names,
                                      wiki_items_);
    search::BuildIndex(item_names, wiki_english_items_, aliases,
                       search_index_, search_display_by_id_, &pool_labels_);
    ++search_index_generation_;
    last_search_signature_.clear();
}

void ItemLibraryController::SortItemIds(std::vector<int>& item_ids,
                                        int sort_mode) const {
    const search::SortDataView data{
        [this](int item_id) { return Quality(item_id); },
        [this](int item_id) { return SortName(item_id); },
        &recommendation_scores_,
    };
    search::SortItemIds(item_ids, sort_mode, data);
}

bool ItemLibraryController::RunSearchSortSelfCheck() const {
    std::vector<int> ids;
    ids.reserve(search_index_.size());
    for (const SearchEntry& entry : search_index_) ids.push_back(entry.id);
    if (ids.empty()) return false;
    SortItemIds(ids, 0);
    if (!std::is_sorted(ids.begin(), ids.end())) return false;
    SortItemIds(ids, 1);
    if (!std::is_sorted(ids.begin(), ids.end(), std::greater<int>())) return false;
    SortItemIds(ids, 2);
    for (std::size_t index = 1; index < ids.size(); ++index) {
        if (Quality(ids[index - 1]) < Quality(ids[index])) return false;
    }
    SortItemIds(ids, 4);
    for (std::size_t index = 1; index < ids.size(); ++index) {
        if (search::CompareNames(SortName(ids[index - 1]), SortName(ids[index])) > 0)
            return false;
    }
    return true;
}

bool ItemLibraryController::RunSearchIndexSelfCheck(
    std::wstring& failed_query) const {
    constexpr std::array<std::pair<const wchar_t*, int>, 11> checks{{
        {L"硫磺火", 118}, {L"Rock-Bottom", 562}, {L"619", 619},
        {L"liuhuanghuo", 118}, {L"sxyc", 1}, {L"妈刀", 114}, {L"cszm", 619},
        {L"狗头", 4}, {L"柯基猫的头", 4},
        {L"白猫头", 38}, {L"狗身", 224},
    }};
    for (const auto& [raw_query, expected_item_id] : checks) {
        const std::wstring query = Lowercase(raw_query);
        const std::wstring compact_query = CompactSearchKey(query);
        const bool found = std::any_of(search_index_.begin(), search_index_.end(),
            [&](const SearchEntry& entry) {
                return entry.id == expected_item_id &&
                    search::MatchesSearchEntry(entry, query, compact_query);
            });
        if (!found) {
            failed_query = raw_query;
            return false;
        }
    }
    failed_query.clear();
    return true;
}

bool ItemLibraryController::RunRecommendationContextSelfCheck() const {
    return recommendation::RunContextSelfCheck(
        metadata_, item_effects_, [this](int item_id) { return Tags(item_id); });
}

void ItemLibraryController::SetAbilityFilter(search::AbilityFilter filter) {
    const auto normalize = [](auto& tokens) {
        std::sort(tokens.begin(), tokens.end());
        tokens.erase(std::unique(tokens.begin(), tokens.end()), tokens.end());
    };
    normalize(filter.include);
    normalize(filter.exclude);
    ability_filter_ = std::move(filter);
    last_search_signature_.clear();
}

void ItemLibraryController::AdoptOfflineData(ItemLibraryController& staged) {
    if (this == &staged) return;
    std::scoped_lock lock(names_mutex_, staged.names_mutex_);
    item_names_ = std::move(staged.item_names_);
    item_descriptions_ = std::move(staged.item_descriptions_);
    wiki_items_ = std::move(staged.wiki_items_);
    wiki_english_items_ = std::move(staged.wiki_english_items_);
    metadata_ = std::move(staged.metadata_);
    search_aliases_by_id_ = std::move(staged.search_aliases_by_id_);
    pool_memberships_ = std::move(staged.pool_memberships_);
    pool_labels_ = std::move(staged.pool_labels_);
    wiki_synergy_index_ = std::move(staged.wiki_synergy_index_);
    wiki_synergy_pair_count_ = staged.wiki_synergy_pair_count_;
    item_effects_ = std::move(staged.item_effects_);
    item_effect_version_ = std::move(staged.item_effect_version_);
    item_effect_diagnostics_ = std::move(staged.item_effect_diagnostics_);
    recommendation_rules_ = std::move(staged.recommendation_rules_);
    recommendation_rule_version_ = std::move(staged.recommendation_rule_version_);
    recommendation_rule_diagnostics_ = std::move(staged.recommendation_rule_diagnostics_);
    recommendation_rule_self_check_passed_ = staged.recommendation_rule_self_check_passed_;
    search_index_ = std::move(staged.search_index_);
    search_display_by_id_ = std::move(staged.search_display_by_id_);
    ++search_index_generation_;
    rich_item_data_ = std::move(staged.rich_item_data_);
    rich_database_diagnostic_ = std::move(staged.rich_database_diagnostic_);
    wiki_fetched_at_ = std::move(staged.wiki_fetched_at_);
    chinese_wiki_count_ = staged.chinese_wiki_count_;
    local_description_count_ = staged.local_description_count_;
    offline_database_ = std::move(staged.offline_database_);
    offline_data_ready_ = staged.offline_data_ready_;
    offline_data_root_ = std::move(staged.offline_data_root_);
    offline_game_root_ = std::move(staged.offline_game_root_);
    search_result_ids_.clear(); last_search_signature_.clear();
    recommended_item_ids_.clear(); conflicting_item_ids_.clear();
    recommendation_scores_.clear(); recommendation_order_.clear();
    last_recommendation_signature_.clear(); recommendation_render_count_ = 0;
    owned_items_signature_.clear(); detail_chrome_initialized_ = false;
    detail_chrome_item_id_ = 0; detail_chrome_tab_ = DetailTab::effects;
}

recommendation::CandidateEvaluation ItemLibraryController::EvaluateCandidate(
    int item_id, const ItemLibraryViewContext& context) const {
    const std::vector<isaac_lens::CollectibleStack> empty;
    const auto& collectibles = context.collectibles != nullptr ? *context.collectibles : empty;
    const RecommendationGameContext game_context{
        context.inventory_active && context.game_context_available,
        context.stage, context.stage_type, context.room_type, context.difficulty};
    const auto range_display = context.range_display ? context.range_display
        : [](float value) { return static_cast<double>(value); };
    const RecommendationContext recommendation_context = recommendation::BuildContext(
        context.inventory_active ? context.player : nullptr, collectibles, metadata_,
        [this](int id) { return Tags(id); }, range_display, &game_context);
    const std::vector<SynergyRule> fallback = recommendation_rules_.empty()
        ? recommendation::BuiltInRules() : std::vector<SynergyRule>{};
    const auto& rules = recommendation_rules_.empty() ? fallback : recommendation_rules_;
    const recommendation::BuildInput input{
        collectibles, wiki_items_, wiki_synergy_index_, metadata_, item_effects_, rules,
        recommendation_context, 18u,
        [this](int id) { return DisplayName(id); },
        [this](int id) { return Quality(id); },
        [this](int id) { return Tags(id); }, AssessRiskMention};
    auto evaluation = recommendation::EvaluateCandidate(item_id, input,
        context.inventory_active && context.collectibles != nullptr && context.player != nullptr);
    if (evaluation.context_available && !evaluation.already_owned &&
        evaluation.qualifies_for_recommendation) {
        evaluation.not_recommended_reason = recommended_item_ids_.contains(item_id)
            ? L"已在当前显示的推荐列表中。"
            : L"符合现有候选规则，但未在当前显示列表中：排序、分组名额和最多 18 项的显示限制会隐藏候选；此处仍按同一规则完整评估。";
    }
    const ItemRichData* rich = RichData(item_id);
    if (evaluation.context_available && rich != nullptr) {
        for (const auto& conflict : rich->conflicts) {
            if (!std::any_of(collectibles.begin(), collectibles.end(), [&](const auto& owned) {
                return owned.count > 0 && owned.item_id == conflict.partner_id;
            })) continue;
            evaluation.evidence.push_back(L"离线冲突记录 · 与 " + DisplayName(conflict.partner_id) +
                L"：" + conflict.reason + (conflict.source.empty() ? L"" : L"（" + conflict.source + L"）"));
            evaluation.limitations.push_back(L"离线冲突记录仅作资料提示，未额外创造或改写现有推荐分数。");
        }
    }
    return evaluation;
}

void ItemLibraryController::RefreshSearchResults(
    const ItemLibraryViewContext& context) {
    if (context.app == nullptr || context.app->search_results == nullptr ||
        context.collectibles == nullptr) return;
    AppState& app = *context.app;
    const auto clear_empty_search_details = [&] {
        // The overview and library share their details control/selected ID.
        // Filtering a hidden library must never clear the overview selection.
        if (app.active_page == PageId::library && search_result_ids_.empty())
            ShowItemDetails(0, context);
    };
    const std::wstring query = Lowercase(ControlText(app.search_edit));
    const std::wstring compact_query = CompactSearchKey(query);
    search::FilterOptions filters = context.search_filters;
    filters.abilities = &ability_filter_;
    std::unordered_set<int> owned_item_ids;
    owned_item_ids.reserve(context.collectibles->size());
    for (const auto& stack : *context.collectibles) {
        if (stack.item_id > 0) owned_item_ids.insert(stack.item_id);
    }
    std::wstring signature = SearchSignature(
        query, compact_query, filters, context.search_sort_mode,
        search_index_generation_, owned_item_ids) +
        search::AbilityFilterSummary(ability_filter_) +
        (app.library_filters_expanded ? L"filters-expanded|" : L"filters-collapsed|") +
        L"fav:" + std::to_wstring(context.favorite_item_ids.size()) +
        L"|bsk:" + std::to_wstring(context.basket_item_ids.size());
    if (filters.quality_filter == 7 || filters.owned_filter == 3) {
        std::vector<int> favs(context.favorite_item_ids.begin(), context.favorite_item_ids.end());
        std::sort(favs.begin(), favs.end());
        for (int id : favs) signature += L"," + std::to_wstring(id);
    }
    if (filters.quality_filter == 8 || filters.owned_filter == 4) {
        std::vector<int> bsks(context.basket_item_ids.begin(), context.basket_item_ids.end());
        std::sort(bsks.begin(), bsks.end());
        for (int id : bsks) signature += L";" + std::to_wstring(id);
    }
    if (signature == last_search_signature_ &&
        SendMessageW(app.search_results, LB_GETCOUNT, 0, 0) ==
            static_cast<LRESULT>(search_result_ids_.size())) {
        // Also reconcile a return from the overview to an unchanged empty
        // search; the overview may have displayed another item in the meantime.
        clear_empty_search_details();
        return;
    }
    const search::FilterDataView filter_data{
        metadata_, *context.collectibles, &owned_item_ids,
        recommended_item_ids_, &pool_memberships_, &item_effects_,
        &context.favorite_item_ids, &context.basket_item_ids};
    std::vector<int> next_result_ids = search::FilterResults(
        search_index_, query, compact_query, filters, filter_data);
    SortItemIds(next_result_ids, context.search_sort_mode);

    const auto update_status = [&] {
        if (app.search_filter_status != nullptr) {
            std::vector<std::wstring> active_filters;
            if (context.search_filters.quality_filter != 0)
                active_filters.push_back(L"品质 " +
                    std::to_wstring(context.search_filters.quality_filter - 1));
            if (!context.search_filters.type_value.empty())
                active_filters.push_back(L"类型");
            if (!context.search_filters.tag_token.empty())
                active_filters.push_back(L"标签");
            if (!context.search_filters.dlc_value.empty())
                active_filters.push_back(L"版本");
            if (!context.search_filters.pool_value.empty())
                active_filters.push_back(L"道具池");
            if (context.search_filters.owned_filter != 0)
                active_filters.push_back(L"持有状态");
            if (context.search_filters.recommendation_filter != 0)
                active_filters.push_back(L"推荐状态");
            if (!ability_filter_.Empty()) active_filters.push_back(L"能力组合");
            std::wstring status = std::to_wstring(search_result_ids_.size()) + L" / " +
                std::to_wstring(search_index_.size());
            if (app.library_filters_expanded && !active_filters.empty()) {
                status += L" · " + std::to_wstring(active_filters.size()) + L" 项";
            }
            SetText(app.search_filter_status, status);
            if (app.library_filter_toggle != nullptr) {
                std::size_t drawer_count = 0;
                if (!context.search_filters.type_value.empty()) ++drawer_count;
                if (!context.search_filters.tag_token.empty()) ++drawer_count;
                if (!context.search_filters.dlc_value.empty()) ++drawer_count;
                if (!context.search_filters.pool_value.empty()) ++drawer_count;
                if (context.search_filters.owned_filter != 0) ++drawer_count;
                if (context.search_filters.recommendation_filter != 0) ++drawer_count;
                std::wstring toggle_label = app.library_filters_expanded
                    ? L"收起 ▴"
                    : (drawer_count > 0
                        ? L"筛选·" + std::to_wstring(drawer_count) + L" ▾"
                        : L"筛选 ▾");
                SetText(app.library_filter_toggle, toggle_label);
            }
        }
        const bool filtered = context.search_filters.quality_filter != 0 ||
            !context.search_filters.type_value.empty() ||
            !context.search_filters.tag_token.empty() ||
            !context.search_filters.dlc_value.empty() ||
            !context.search_filters.pool_value.empty() ||
            context.search_filters.owned_filter != 0 ||
            context.search_filters.recommendation_filter != 0 || !ability_filter_.Empty();
        if (app.search_filter_reset != nullptr)
            EnableWindow(app.search_filter_reset, filtered ? TRUE : FALSE);
    };

    const auto result = ui::ApplyVirtualListProjectionChecked(
        app.search_results, search_result_ids_, std::move(next_result_ids));
    if (result == ui::StableListUpdate::failed) {
        // Do not cache this query as rendered. The same query can retry after
        // a transient native allocation failure or an offline-data handoff.
        last_search_signature_.clear();
        SetText(app.search_filter_status, search_result_ids_.empty()
            ? L"结果刷新失败，请重新搜索。"
            : L"结果刷新失败，暂时保留上次列表；请重新搜索。");
        clear_empty_search_details();
        return;
    }
    last_search_signature_.swap(signature);
    update_status();
    clear_empty_search_details();
}

void ItemLibraryController::RefreshRecommendations(
    const ItemLibraryViewContext& context) {
    if (context.app == nullptr || context.app->recommendations == nullptr ||
        context.collectibles == nullptr) return;
    AppState& app = *context.app;
    const auto& collectibles = *context.collectibles;
    if (app.owned_items != nullptr && collectibles.empty() &&
        SendMessageW(app.owned_items, LB_GETCOUNT, 0, 0) == 0) {
        const wchar_t* message = L"连接代理后，这里会显示当前玩家持有的道具。";
        const LRESULT index = SendMessageW(app.owned_items, LB_ADDSTRING, 0,
                                           reinterpret_cast<LPARAM>(message));
        if (index != LB_ERR)
            SendMessageW(app.owned_items, LB_SETITEMDATA,
                         static_cast<WPARAM>(index), LB_ERR);
    }

    const std::wstring signature = RecommendationSignature(context);
    const LRESULT current_count = SendMessageW(app.recommendations, LB_GETCOUNT, 0, 0);
    if (signature == last_recommendation_signature_ && current_count >= 0 &&
        static_cast<std::size_t>(current_count) == recommendation_render_count_) {
        return;
    }

    const std::unordered_map<int, int> previous_scores = recommendation_scores_;
    const std::vector<int> previous_order = recommendation_order_;

    const auto range_display = context.range_display
        ? context.range_display : [](float value) { return static_cast<double>(value); };
    const RecommendationGameContext game_context{
        context.game_context_available,
        context.stage,
        context.stage_type,
        context.room_type,
        context.difficulty,
    };
    const RecommendationContext recommendation_context = recommendation::BuildContext(
        context.player, collectibles, metadata_,
        [this](int item_id) { return Tags(item_id); }, range_display, &game_context);
    const std::vector<SynergyRule> fallback_rules = recommendation_rules_.empty()
        ? recommendation::BuiltInRules() : std::vector<SynergyRule>{};
    const auto& rules = recommendation_rules_.empty()
        ? fallback_rules : recommendation_rules_;
    const recommendation::BuildInput input{
        collectibles,
        wiki_items_,
        wiki_synergy_index_,
        metadata_,
        item_effects_,
        rules,
        recommendation_context,
        24u,
        [this](int id) { return DisplayName(id); },
        [this](int id) { return Quality(id); },
        [this](int id) { return Tags(id); },
        AssessRiskMention,
    };
    std::vector<RecommendationEntry> selected = recommendation::BuildEntries(input);
    const std::size_t display_limit = 18u;
    StabilizeRecommendationOrder(
        selected, previous_order, previous_scores, display_limit);
    recommended_item_ids_.clear();
    conflicting_item_ids_.clear();
    recommendation_scores_.clear();
    recommendation_order_.clear();
    std::vector<RecommendationRow> rows;
    rows.reserve((std::max)(selected.size(), std::size_t{1}));
    for (const auto& entry : selected) {
        recommended_item_ids_.insert(entry.item_id);
        if (entry.risk) conflicting_item_ids_.insert(entry.item_id);
        recommendation_scores_[entry.item_id] = entry.score;
        recommendation_order_.push_back(entry.item_id);
        const std::wstring details = DisplayName(entry.item_id) + L" · " +
            JoinReasons(entry.reasons) + L" · 评分 " + std::to_wstring(entry.score) +
            L"（" + ScoreBreakdownText(entry.breakdown) + L"）";
        const std::wstring prefix = entry.risk
            ? std::wstring(recommendation::RiskLevelLabel(entry.risk_level)) + L" · "
            : L"推荐 · ";
        rows.push_back({entry.item_id, prefix + entry.effect + L"\t" + details});
    }
    if (collectibles.empty()) {
        rows.push_back({0,
            L"进入一局并连接代理后，将根据当前持有物生成离线搭配建议。"});
    }
    ApplyRecommendationRows(app.recommendations, rows);
    last_search_signature_.clear();
    last_recommendation_signature_ = signature;
    const LRESULT rendered_count = SendMessageW(app.recommendations, LB_GETCOUNT, 0, 0);
    recommendation_render_count_ = rendered_count >= 0
        ? static_cast<std::size_t>(rendered_count) : 0;
}

void ItemLibraryController::RefreshOwnedItems(
    const ItemLibraryViewContext& context) {
    if (context.app == nullptr || context.app->owned_items == nullptr ||
        context.collectibles == nullptr) return;
    AppState& app = *context.app;
    std::wstring signature = context.inventory_active ? L"active|" : L"inactive|";
    signature += context.collectibles_available ? L"current|" : L"unavailable|";
    std::vector<ui::StableListRow> rows;
    if (context.inventory_active && context.player != nullptr) {
        for (int id = 1; id <= kMaxSupportedTrinketId; ++id) {
            const std::wstring owned = trinket_inventory::Description(*context.player, id);
            if (owned.empty()) continue;
            const auto* entry = context.trinkets ? context.trinkets->Find(id) : nullptr;
            const std::wstring name = entry ? entry->name : L"饰品 T" + std::to_wstring(id);
            rows.push_back({name + L"\t" + owned, trinket_inventory::RowKey(id)});
            signature += L"T" + std::to_wstring(id) + L":" + name + L":" + owned + L";";
        }
        if ((context.player->flags & player_state_smelted_trinkets) == 0) {
            rows.push_back({L"已吞下饰品暂未回读", LB_ERR});
            signature += L"smelted-unavailable;";
        }
    }
    if (context.collectibles != nullptr) {
        signature.reserve(signature.size() + context.collectibles->size() * 16);
        for (const auto& stack : *context.collectibles) {
            signature += std::to_wstring(stack.item_id) + L":" +
                         std::to_wstring(stack.count) + L";";
        }
    }
    const std::size_t expected_rows = !context.inventory_active ? 1u :
        (std::max)(std::size_t{1}, rows.size() + context.collectibles->size() +
            (context.collectibles_available ? 0u : 1u));
    const LRESULT current_rows = SendMessageW(app.owned_items, LB_GETCOUNT, 0, 0);
    if (signature == owned_items_signature_ && current_rows >= 0 &&
        static_cast<std::size_t>(current_rows) == expected_rows) {
        return;
    }
    // Keep the original collectible list first. Adding trinkets must not
    // displace owned items below the viewport or make the list look replaced.
    std::vector<ui::StableListRow> collectible_rows;
    collectible_rows.reserve(expected_rows);
    if (context.inventory_active) for (const auto& stack : *context.collectibles) {
        std::wstring display = DisplayName(stack.item_id);
        if (stack.count > 1) display += L"  x" + std::to_wstring(stack.count);
        collectible_rows.push_back({std::move(display), static_cast<LPARAM>(stack.item_id)});
    }
    if (context.inventory_active && !context.collectibles_available)
        collectible_rows.push_back({context.collectibles->empty()
            ? L"道具暂未回读，等待更新"
            : L"道具回读暂未更新 · 以上为上次记录", LB_ERR});
    for (auto& row : rows) collectible_rows.push_back(std::move(row));
    rows = std::move(collectible_rows);
    if (!context.inventory_active) {
        rows.push_back({L"当前不在游戏局内", LB_ERR});
    } else if (rows.empty()) {
        rows.push_back({L"尚未检测到持有道具或饰品", LB_ERR});
    }
    if (ui::ApplyStableListRowsChecked(app.owned_items, rows) != ui::StableListUpdate::failed)
        owned_items_signature_ = std::move(signature);
}

void ItemLibraryController::ShowItemDetails(
    int item_id, const ItemLibraryViewContext& context) {
    if (context.app == nullptr || context.selected_item_id == nullptr) return;
    AppState& app = *context.app;
    const bool has_selection = item_id > 0 || trinket_inventory::RowId(item_id) != 0;
    if (app.detail_has_selection != has_selection) {
        app.detail_has_selection = has_selection;
        if (context.detail_presence_changed) context.detail_presence_changed();
    }
    if (const int trinket_id = trinket_inventory::RowId(item_id); trinket_id != 0) {
        const bool changed = *context.selected_item_id != item_id || detail_chrome_tab_ != context.detail_tab;
        *context.selected_item_id = item_id;
        const auto* entry = context.trinkets ? context.trinkets->Find(trinket_id) : nullptr;
        std::wstring body = context.trinkets ? context.trinkets->Details(trinket_id, static_cast<int>(context.detail_tab)) : L"饰品资料尚未读取。";
        if (context.player != nullptr) {
            const auto owned = trinket_inventory::Description(*context.player, trinket_id);
            body = (owned.empty() ? L"当前角色已不持有该饰品。" : owned) + L"\r\n\r\n" + body;
            if ((context.player->flags & player_state_smelted_exact) == 0 && context.player->smelted_trinkets[trinket_id] > 0)
                body += L"\r\n\r\n效果份数：普通计 1，金色计 2；不代表件数或所有效果都能翻倍。当前游戏接口无法拆分已吞下的普通与金色数量。";
        }
        const std::wstring query = Lowercase(TrimDetailText(ControlText(app.detail_search)));
        if (!query.empty()) {
            std::wstring filtered;
            const std::wstring_view body_view(body);
            std::size_t line_start = 0;
            while (line_start <= body_view.size()) {
                const std::size_t line_end = body_view.find(L'\n', line_start);
                const std::wstring_view raw_line = line_end == std::wstring_view::npos
                    ? body_view.substr(line_start)
                    : body_view.substr(line_start, line_end - line_start);
                const std::wstring_view trimmed_line = (!raw_line.empty() && raw_line.back() == L'\r')
                    ? raw_line.substr(0, raw_line.size() - 1) : raw_line;
                if (Lowercase(std::wstring(trimmed_line)).find(query) != std::wstring::npos) {
                    filtered.append(trimmed_line);
                    filtered += L"\r\n";
                }
                if (line_end == std::wstring_view::npos) break;
                line_start = line_end + 1;
            }
            body = filtered.empty() ? L"此页没有匹配内容；清空关键词可查看完整资料。" : std::move(filtered);
        }
        detail::RenderItem(app.item_details, context.rich_edit_module, body, context.detail_tab,
                           context.field_color, context.text_color);
        const bool source = entry && !entry->wiki_url.empty();
        ui::SetControlEnabled(app.source_copy, source);
        SetText(app.source_copy, source ? L"复制地址" : L"暂无地址");
        SetText(app.detail_filter_status, L"饰品资料");
        ui::SetControlEnabled(app.detail_clear, !query.empty());
        if (changed) {
            InvalidateRect(app.item_header, nullptr, FALSE);
            for (HWND tab : app.detail_tabs) InvalidateRect(tab, nullptr, FALSE);
        }
        detail_chrome_tab_ = context.detail_tab;
        detail_chrome_initialized_ = false;
        return;
    }
    const bool first_detail = !detail_chrome_initialized_;
    const bool item_changed = first_detail || detail_chrome_item_id_ != item_id;
    const bool tab_changed = first_detail || detail_chrome_tab_ != context.detail_tab;
    const DetailTab previous_tab = detail_chrome_tab_;
    *context.selected_item_id = item_id;

    const auto update_source_button = [&] {
        if (app.source_copy == nullptr) return;
        const auto wiki = wiki_items_.find(*context.selected_item_id);
        const ItemRichData* rich = RichData(*context.selected_item_id);
        const bool available = *context.selected_item_id > 0 &&
            ((wiki != wiki_items_.end() && !wiki->second.url.empty()) ||
             !PreferredRichSourceUrl(rich).empty());
        ui::SetControlEnabled(app.source_copy, available);
        SetText(app.source_copy, available ? L"复制地址" : L"暂无地址");
    };
    const auto detail_search_terms = [&] {
        const std::wstring query = Lowercase(TrimDetailText(ControlText(app.detail_search)));
        if (query.empty()) return std::vector<std::wstring>{};
        std::vector<std::wstring> terms{query};
        const auto add_term = [&](const std::wstring& candidate) {
            const std::wstring normalized = Lowercase(TrimDetailText(candidate));
            if (!normalized.empty() &&
                std::find(terms.begin(), terms.end(), normalized) == terms.end())
                terms.push_back(normalized);
        };
        for (const auto& [id, english] : wiki_english_items_) {
            const std::wstring english_title = Lowercase(TrimDetailText(english.title));
            const bool id_match = query == std::to_wstring(id);
            const bool exact_name = query == english_title;
            const bool prefix_name = query.size() >= 3 && english_title.rfind(query, 0) == 0;
            if (!id_match && !exact_name && !prefix_name) continue;
            add_term(english.title);
            const auto chinese = wiki_items_.find(id);
            if (chinese != wiki_items_.end()) add_term(chinese->second.title);
            std::lock_guard lock(names_mutex_);
            const auto local = item_names_.find(id);
            if (local != item_names_.end()) add_term(local->second);
        }
        return terms;
    };
    const auto query_matches_identity = [&] {
        if (item_id <= 0) return false;
        const std::wstring query = Lowercase(TrimDetailText(ControlText(app.detail_search)));
        if (query.empty()) return false;
        if (query == std::to_wstring(item_id)) return true;
        const auto matches = [&](const std::wstring& value) {
            const std::wstring normalized = Lowercase(TrimDetailText(value));
            return !normalized.empty() &&
                (query == normalized || (query.size() >= 2 &&
                 normalized.find(query) != std::wstring::npos));
        };
        if (matches(DisplayName(item_id))) return true;
        const auto chinese = wiki_items_.find(item_id);
        if (chinese != wiki_items_.end() && matches(chinese->second.title)) return true;
        const auto english = wiki_english_items_.find(item_id);
        return english != wiki_english_items_.end() && matches(english->second.title);
    };
    const auto filter_detail = [&](const std::wstring& source) {
        if (query_matches_identity())
            return detail::FilterText(source, std::vector<std::wstring>{});
        return detail::FilterText(source, detail_search_terms(),
                                  TrimDetailText(ControlText(app.detail_search)));
    };
    const auto update_filter_status = [&](const detail::FilterResult& result,
                                          bool has_item) {
        if (app.detail_filter_status == nullptr) return;
        const bool filtering = !TrimDetailText(ControlText(app.detail_search)).empty();
        if (!has_item) SetText(app.detail_filter_status, L"等待选择");
        else if (filtering) {
            SetText(app.detail_filter_status,
                    L"匹配 " + std::to_wstring(result.matched) + L" / " +
                    std::to_wstring(result.total) + L" 行");
        } else {
            SetText(app.detail_filter_status,
                    L"共 " + std::to_wstring(result.total) + L" 行");
        }
        if (app.detail_clear != nullptr)
            ui::SetControlEnabled(app.detail_clear, filtering);
    };
    const auto render = [&](const std::wstring& text_value) {
        detail::RenderItem(app.item_details, context.rich_edit_module, text_value,
                           context.detail_tab, context.field_color, context.text_color);
    };

    update_source_button();
    if (item_changed && app.item_header != nullptr)
        InvalidateRect(app.item_header, nullptr, FALSE);
    if (first_detail) {
        for (HWND tab : app.detail_tabs)
            if (tab != nullptr) InvalidateRect(tab, nullptr, FALSE);
    } else if (tab_changed) {
        const auto invalidate_tab = [&](DetailTab tab) {
            const std::size_t index = static_cast<std::size_t>(tab);
            if (index < app.detail_tabs.size() && app.detail_tabs[index] != nullptr)
                InvalidateRect(app.detail_tabs[index], nullptr, FALSE);
        };
        invalidate_tab(previous_tab);
        invalidate_tab(context.detail_tab);
    }
    detail_chrome_initialized_ = true;
    detail_chrome_item_id_ = item_id;
    detail_chrome_tab_ = context.detail_tab;
    if (item_id <= 0) {
        if (app.active_page == PageId::library && search_result_ids_.empty()) {
            const bool data_missing = search_index_.empty();
            SetText(app.detail_filter_status,
                    data_missing ? L"暂无资料" : L"没有匹配结果");
            ui::SetControlEnabled(app.detail_clear,
                                  !TrimDetailText(ControlText(app.detail_search)).empty());
            // An old in-detail keyword must not hide the recovery instructions.
            render(data_missing
                ? L"暂无道具资料\r\n\r\n请检查完整发布包内的资料文件，并点击“刷新游戏”重新读取。"
                : L"没有匹配的道具\r\n\r\n试试更短的名称或别名，或清空搜索词并重置筛选。");
            return;
        }
        // One recovery message, not a header, a status label and a document
        // all repeating the same instruction. Old detail keywords cannot hide it.
        render(L"选择一个条目\r\n\r\n从列表选择道具或饰品，即可查看完整资料。离线浏览无需连接游戏。");
        return;
    }

    SetText(app.item_id_edit, std::to_wstring(item_id));
    std::wstring details;
    std::vector<detail::ItemLink> related_links;
    const auto wiki = wiki_items_.find(item_id);
    const ItemRichData* rich = RichData(item_id);
    const ItemMetadata* metadata = FindMetadata(item_id);
    const auto section_text = [&](const std::wstring& source,
                                  const wchar_t* section,
                                  const wchar_t* next_section = nullptr) {
        if (source.empty()) return std::wstring{};
        return WikiDescriptionSection(NormalizeRichText(source), section,
                                      next_section == nullptr ? L"" : next_section);
    };
    std::wstring primary_effect;
    std::wstring primary_notes;
    if (wiki != wiki_items_.end() && wiki->second.chinese) {
        primary_effect = section_text(wiki->second.description, L"[效果]",
                                      L"[注意 · 覆盖/不叠加]");
        primary_notes = section_text(wiki->second.description,
                                     L"[注意 · 覆盖/不叠加]");
    }
    if (rich != nullptr) {
        if (primary_effect.empty())
            primary_effect = section_text(rich->effective_description_zh, L"[效果]",
                                          L"[注意 · 覆盖/不叠加]");
        if (primary_notes.empty())
            primary_notes = section_text(rich->effective_description_zh,
                                         L"[注意 · 覆盖/不叠加]");
        if (primary_effect.empty())
            primary_effect = section_text(rich->runtime_description_zh, L"[效果]",
                                          L"[注意 · 覆盖/不叠加]");
        if (primary_notes.empty())
            primary_notes = section_text(rich->runtime_description_zh,
                                         L"[注意 · 覆盖/不叠加]");
        if (primary_effect.empty()) primary_effect = NormalizeRichText(rich->wiki_desc_zh);
        if (primary_effect.empty()) primary_effect = NormalizeRichText(rich->wiki_effect);
        if (primary_effect.empty()) primary_effect = NormalizeRichText(rich->effect_summary);
    }
    if (primary_effect.empty()) {
        const std::wstring local = NormalizeRichText(Description(item_id));
        primary_effect = section_text(local, L"[效果]", L"[注意 · 覆盖/不叠加]");
        if (primary_effect.empty()) primary_effect = local;
        if (primary_notes.empty())
            primary_notes = section_text(local, L"[注意 · 覆盖/不叠加]");
    }
    if (context.detail_tab == DetailTab::effects) {
        std::wstring version_notice;
        const int max_id = game_build::MaxCollectibleIdForFamily(active_game_family_);
        if (max_id > 0 && item_id > max_id) {
            version_notice = L"⚠ 版本提示：当前目标游戏为「" +
                std::wstring(game_build::FamilyLabel(active_game_family_)) +
                L"」（道具上限 #" + std::to_wstring(max_id) +
                L"），此道具属于后续版本新增内容，在当前版本局内不可添加。\r\n\r\n";
        }
        details = version_notice + L"✦ 核心效果\r\n\r\n" +
            (primary_effect.empty() ? L"暂未收录更详细的效果。" : primary_effect);
        if (rich != nullptr) {
            details += RichGameplayText(*rich, active_game_family_);
            details += RichPoolText(*rich);
        }
    } else if (context.detail_tab == DetailTab::notes) {
        details = L"⚠ 注意 · 覆盖 / 不叠加\r\n\r\n" +
            (primary_notes.empty() ? L"✓ 当前资料没有记录额外的覆盖或不叠加警告。"
                                   : primary_notes);
    } else if (context.detail_tab == DetailTab::synergies) {
        std::wstring synergies = rich == nullptr ? L"" : RichSynergyText(*rich,
            [this](int id) { return DisplayName(id); }, related_links);
        if (synergies.empty() && wiki != wiki_items_.end() && wiki->second.chinese)
            synergies = NormalizeRichText(wiki->second.synergies);
        details = L"◈ 协同组合\r\n\r\n" +
            (synergies.empty() ? L"当前离线资料没有记录协同组合。" : synergies);
    } else {
        std::wstring main_url;
        std::wstring main_label;
        std::wstring main_license;
        std::wstring main_date;
        std::uint64_t main_revision = 0;
        if (wiki != wiki_items_.end() && wiki->second.chinese && !wiki->second.url.empty()) {
            main_url = wiki->second.url;
            main_label = L"以撒中文维基";
            main_license = wiki->second.license;
            main_date = wiki_fetched_at_;
            main_revision = wiki->second.revision;
        }
        if (rich != nullptr) {
            const ItemSourceRecord* selected_source = nullptr;
            for (const ItemSourceRecord& source : rich->sources) {
                if ((!main_url.empty() && source.url == main_url) ||
                    (main_url.empty() && source.locale == L"zh-CN" && !source.url.empty())) {
                    selected_source = &source;
                    break;
                }
            }
            if (selected_source == nullptr && main_url.empty()) {
                for (const ItemSourceRecord& source : rich->sources) {
                    if (!source.url.empty()) {
                        selected_source = &source;
                        break;
                    }
                }
            }
            if (selected_source != nullptr) {
                if (main_url.empty()) main_url = selected_source->url;
                if (main_label.empty()) main_label = LocalizeSource(selected_source->label);
                if (main_license.empty()) main_license = selected_source->license;
                if (main_date.empty()) main_date = FormatSourceTime(selected_source->fetched_at);
                if (main_revision == 0) main_revision = selected_source->revision;
            }
        }

        details = L"↗ 资料来源\r\n\r\n";
        if (main_url.empty()) {
            details += L"当前道具只有本地资料，尚未收录可复制的来源地址。";
        } else {
            details += (main_label.empty() ? L"主要资料来源" : main_label) + L"\r\n";
            details += L"页面地址      已收录，可使用上方“复制地址”\r\n";
            if (main_revision != 0)
                details += L"页面修订      #" + std::to_wstring(main_revision) + L"\r\n";
            if (!main_date.empty())
                details += L"缓存日期      " + FormatSourceTime(main_date) + L"\r\n";
            details += L"运行方式      完全离线\r\n";
            if (!main_license.empty())
                details += L"使用许可      " + LocalizeLicense(main_license) + L"\r\n";
        }
        if (rich != nullptr) {
            details += RichExtensionText(*rich, metadata, primary_effect, primary_notes);
            details += RichReviewText(*rich);
            details += RichSourceText(*rich, main_url);
        }
    }
    const detail::FilterResult filtered = filter_detail(details);
    update_filter_status(filtered, true);
    detail::RenderItem(app.item_details, context.rich_edit_module, filtered.text,
                       context.detail_tab, context.field_color, context.text_color,
                       related_links);
}

void ItemLibraryController::CopySelectedSourceUrl(
    const ItemLibraryViewContext& context) {
    if (context.app == nullptr || context.selected_item_id == nullptr) return;
    const int selected_item_id = *context.selected_item_id;
    const int trinket_id = trinket_inventory::RowId(selected_item_id);
    const auto* trinket = trinket_id && context.trinkets ? context.trinkets->Find(trinket_id) : nullptr;
    const auto wiki = wiki_items_.find(selected_item_id);
    std::wstring source_url = wiki != wiki_items_.end() ? wiki->second.url : L"";
    if (trinket) source_url = trinket->wiki_url;
    else if (source_url.empty()) source_url = PreferredRichSourceUrl(RichData(selected_item_id));
    if ((selected_item_id <= 0 && !trinket) || source_url.empty()) {
        if (context.post_log)
            context.post_log(L"复制来源失败：当前道具没有可用的离线来源地址。");
        SetText(context.app->detail_filter_status, L"暂无来源地址");
        return;
    }
    std::wstring error;
    if (!context.copy_to_clipboard ||
        !context.copy_to_clipboard(source_url, error)) {
        if (context.post_log) context.post_log(L"复制来源失败：" + error);
        SetText(context.app->detail_filter_status, L"复制失败");
        return;
    }
    if (context.post_log) {
        context.post_log(L"已复制 " + (trinket ? trinket->name : DisplayName(selected_item_id)) +
                         L" 的来源地址（未打开浏览器）。");
    }
    SetText(context.app->detail_filter_status, L"来源地址已复制");
}

int ItemLibraryController::SearchResultIdAt(std::size_t index) const noexcept {
    return index < search_result_ids_.size() ? search_result_ids_[index] : 0;
}

} // namespace isaac_lens::controller
