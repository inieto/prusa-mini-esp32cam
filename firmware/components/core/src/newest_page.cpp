#include "core/newest_page.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>

namespace core {

NewestPage::NewestPage(std::span<DirEntry> slots, std::string_view cursor)
    : slots_(slots.first(std::min(slots.size(), kMaxEntries))) {
  if (cursor.empty()) return;
  // "<0|1>.<modified>.<name>"
  valid_ = false;
  if (cursor.size() < 2 || (cursor[0] != '0' && cursor[0] != '1') || cursor[1] != '.') return;
  const std::string_view rest = cursor.substr(2);
  uint32_t modified = 0;
  const auto [end, error] = std::from_chars(rest.data(), rest.data() + rest.size(), modified);
  const size_t used = static_cast<size_t>(end - rest.data());
  if (error != std::errc{} || used >= rest.size() || rest[used] != '.') return;
  cursor_name_ = rest.substr(used + 1);
  after_ = Key{cursor[0] == '1', modified, cursor_name_};
  valid_ = true;
}

bool NewestPage::comes_before(const Key& a, const Key& b) {
  if (a.dir != b.dir) return a.dir;
  if (a.modified != b.modified) return a.modified > b.modified;
  return a.name > b.name;  // same two seconds: names usually carry the time or a counter
}

void NewestPage::add(std::string_view name, bool dir, uint32_t size, uint32_t modified) {
  if (slots_.empty() || name.size() > sizeof(DirEntry::name)) return;
  const Key k{dir, modified, name};
  if (after_ && !comes_before(*after_, k)) return;  // on an earlier page

  size_t slot = count_;
  if (count_ == slots_.size()) {
    more_ = true;
    if (!comes_before(k, key(count_ - 1))) return;
    slot = order_[--count_];  // the oldest one makes room
  }
  size_t lo = 0, hi = count_;
  while (lo < hi) {
    const size_t mid = (lo + hi) / 2;
    if (comes_before(k, key(mid))) hi = mid;
    else lo = mid + 1;
  }
  std::copy_backward(order_.begin() + lo, order_.begin() + count_, order_.begin() + count_ + 1);
  order_[lo] = static_cast<uint8_t>(slot);
  ++count_;

  DirEntry& e = slots_[slot];
  e.modified = modified;
  e.size = size;
  e.dir = dir;
  e.name_length = static_cast<uint8_t>(name.size());
  std::copy(name.begin(), name.end(), e.name);
}

std::string NewestPage::next_cursor() const {
  if (!more_ || count_ == 0) return {};
  const DirEntry& last = (*this)[count_ - 1];
  return std::string(last.dir ? "1." : "0.") + std::to_string(last.modified) + "." +
         std::string(last.view());
}

std::string fat_time_string(uint32_t modified) {
  const unsigned year = 1980 + (modified >> 25);
  if (year < 2024) return {};  // FAT's epoch: no wall time when it was written
  char out[40];
  std::snprintf(out, sizeof out, "%04u-%02u-%02u %02u:%02u", year,
                static_cast<unsigned>(modified >> 21 & 15), static_cast<unsigned>(modified >> 16 & 31),
                static_cast<unsigned>(modified >> 11 & 31), static_cast<unsigned>(modified >> 5 & 63));
  return out;
}

}  // namespace core
