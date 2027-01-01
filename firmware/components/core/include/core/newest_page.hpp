// One page of a folder, newest first, selected in a single pass over entries in any order.
// Memory is fixed by the page size: a timelapse folder can hold thousands of files, and sorting
// them all would not fit. The next page starts from a cursor, so it is another pass.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace core {

struct DirEntry {
  uint32_t modified;  // FAT date << 16 | FAT time, which sorts by time
  uint32_t size;
  bool dir;
  uint8_t name_length;
  char name[255];  // the longest FAT name
  std::string_view view() const { return {name, name_length}; }
};

class NewestPage {
 public:
  static constexpr size_t kMaxEntries = 100;

  // `slots` is caller-owned (PSRAM on the device); at most kMaxEntries are used. `cursor` is empty
  // for the first page, otherwise next_cursor() of the previous one.
  NewestPage(std::span<DirEntry> slots, std::string_view cursor);

  bool valid() const { return valid_; }  // false if the cursor is malformed
  void add(std::string_view name, bool dir, uint32_t size, uint32_t modified);

  size_t size() const { return count_; }
  const DirEntry& operator[](size_t i) const { return slots_[order_[i]]; }
  std::string next_cursor() const;  // empty when nothing is left after this page

 private:
  struct Key {
    bool dir;
    uint32_t modified;
    std::string_view name;
  };
  static bool comes_before(const Key& a, const Key& b);  // folders first, then newest first
  Key key(size_t i) const { return {(*this)[i].dir, (*this)[i].modified, (*this)[i].view()}; }

  std::span<DirEntry> slots_;
  std::array<uint8_t, kMaxEntries> order_{};  // slots stay put, only indices move
  size_t count_ = 0;
  bool more_ = false;
  bool valid_ = true;
  std::string cursor_name_;
  std::optional<Key> after_;
};

// "2027-01-01 20:11", empty if the file was written before the clock was set.
std::string fat_time_string(uint32_t modified);

}  // namespace core
