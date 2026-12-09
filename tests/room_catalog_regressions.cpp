#include "room_catalog_regressions.h"
#include "room_catalog.h"
#include "item_icon_rules.h"

#include <sstream>
#include <stdexcept>
#include <streambuf>

namespace isaac_lens::controller::tests {
namespace {
void Require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
constexpr char row[] = "13\t0\t5\t0\t0\t1\t15\t9\t1\t???（变种）\tData:Rooms/test.json\t1,1,5;14,8,9100";
// Reproduces a late I/O error after one valid line without touching a file.
class InterruptedBuffer final : public std::streambuf {
    std::string prefix_;
    std::size_t offset_ = 0;
    char current_ = 0;
protected:
    int_type underflow() override {
        if (offset_ == prefix_.size()) throw std::runtime_error("isolated I/O failure");
        current_ = prefix_[offset_++];
        setg(&current_, &current_, &current_ + 1);
        return traits_type::to_int_type(current_);
    }
public:
    explicit InterruptedBuffer(std::string prefix) : prefix_(std::move(prefix)) {}
};
}
void RunRoomCatalogRegressions() {
    using namespace room_catalog;
    Record record;
    Require(Parse(row, record) && record.file == 13 && record.variant == 0 &&
        record.enemies == L"???（变种）" && record.points.size() == 2 &&
        record.points.back() == Point{14, 8, 9100}, "Valid Hush layout or preview changed");
    const auto previous = record;
    for (const char* invalid : {
        "13x\t0\t5\t0\t0\t1\t15\t9\t1\t\ts\t",
        "13\t2\t5\t0\t0\t1\t15\t9\t1\t\ts\t",
        "13\t0\t5\t2147483648\t0\t1\t15\t9\t1\t\ts\t",
        "13\t0\t5\t0\t-1\t1\t15\t9\t1\t\ts\t",
        "13\t0\t5\t0\t0\t0\t15\t9\t1\t\ts\t",
        "13\t0\t5\t0\t0\t13\t15\t9\t1\t\ts\t",
        "13\t0\t5\t0\t0\t1\t0\t9\t1\t\ts\t",
        "13\t0\t5\t0\t0\t1\t15\t9\t1\t\ts\t15,1,5",
        "13\t0\t5\t0\t0\t1\t15\t9\t1\t\ts\t1,9,5",
        "13\t0\t5\t0\t0\t1\t15\t9\t1\t\ts\t1,1,5junk",
        "13\t0\t5\t0\t0\t1\t15\t9\t1\t\ts\t1,1,5;",
        "13\t0\t5\t0\t0\t1\t15\t9\t1\t\ts\t1,1,5\textra",
        "13\t0\t5\t0\t0\t1\t15\t9\t1\t\xC0\x80\ts\t"}) {
        Require(!Parse(invalid, record), "Malformed catalog row accepted");
        Require(record.file == previous.file && record.enemies == previous.enemies &&
            record.points == previous.points, "Failed parse replaced previous preview");
    }
    Require(Parse("36\t1\t29\t200000\t2147483647\t12\t100\t100\t2147483647\t\ts\t", record),
        "Read-only ascent/greed records or non-routing fields over-restricted");
    Require(Parse("0\t0\t25\t1\t0\t1\t15\t9\t0\t\ts", record) && record.points.empty(),
        "Legacy eleven-field/read-only room row rejected");
    std::istringstream valid(std::string("\xEF\xBB\xBF# header\r\n") + row + "\r\ninvalid\n" + row);
    const auto loaded = Read(valid);
    Require(loaded.CanCommit() && loaded.records.size() == 2 && loaded.rejected == 1,
        "BOM/CRLF/final unterminated line or rejected count incorrect");
    std::istringstream empty("# header\n");
    const auto empty_result = Read(empty);
    Require(empty_result.complete && !empty_result.CanCommit(), "Empty file replaced a known-good catalog");
    std::istringstream oversized(std::string(row) + "\n" + std::string(kMaxLineBytes + 1, 'a') + "\n");
    const auto large = Read(oversized);
    Require(!large.CanCommit() && large.error == Error::line_limit && large.records.size() == 1,
        "Oversized tail committed a partial catalog");
    InterruptedBuffer broken(std::string(row) + "\n");
    std::istream interrupted(&broken);
    const auto partial = Read(interrupted);
    Require(!partial.CanCommit() && partial.error == Error::io && partial.records.size() == 1,
        "Late I/O failure committed a partial catalog");
    Require(ui::FallbackItemIconId(59) == 34 && ui::FallbackItemIconId(656) == 577,
        "Same-item form icon mapping incorrect");
    for (int id : {0, 4, 34, 577, 626, 648, 9999})
        Require(ui::FallbackItemIconId(id) == 0, "Unrelated item received a guessed texture");
}
}
