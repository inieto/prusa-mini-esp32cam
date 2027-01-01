#include "core/newest_page.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <vector>

using namespace core;

namespace {
constexpr uint32_t fat(unsigned y, unsigned mo, unsigned d, unsigned h, unsigned mi) {
  return (y - 1980) << 25 | mo << 21 | d << 16 | h << 11 | mi << 5;
}

std::vector<std::string> names(const NewestPage& page) {
  std::vector<std::string> out;
  for (size_t i = 0; i < page.size(); ++i) out.emplace_back(page[i].view());
  return out;
}
}  // namespace

TEST(NewestPage, FoldersFirstThenNewestFirst) {
  std::vector<DirEntry> slots(10);
  NewestPage page(slots, "");
  page.add("old.log", false, 1, fat(2026, 12, 31, 23, 0));
  page.add("new.log", false, 2, fat(2027, 1, 1, 20, 0));
  page.add("a", true, 0, fat(2025, 1, 1, 0, 0));
  page.add("tie_1.jpg", false, 3, fat(2026, 6, 1, 0, 0));
  page.add("tie_2.jpg", false, 3, fat(2026, 6, 1, 0, 0));
  EXPECT_EQ(names(page), (std::vector<std::string>{"a", "new.log", "old.log", "tie_2.jpg", "tie_1.jpg"}));
  EXPECT_EQ(page[1].size, 2u);
  EXPECT_TRUE(page.next_cursor().empty());
}

TEST(NewestPage, PagesCoverABigFolderOnceInAnyDiskOrder) {
  for (int step : {1, 7, 249}) {  // ascending, shuffled, descending (all coprime with 250)
    std::vector<std::string> seen;
    std::string cursor;
    int pages = 0;
    do {
      std::vector<DirEntry> slots(NewestPage::kMaxEntries);
      NewestPage page(slots, cursor);
      ASSERT_TRUE(page.valid());
      for (int i = 0; i < 250; ++i) {
        const int n = i * step % 250;
        // Names with dots, and runs of equal dates across the page boundaries.
        page.add("p." + std::to_string(1000 + n), false, 1, fat(2027, 1, 1, 0, 0) + n / 30);
      }
      for (const auto& name : names(page)) seen.push_back(name);
      cursor = page.next_cursor();
    } while (!cursor.empty() && ++pages < 10);
    ASSERT_EQ(seen.size(), 250u);
    EXPECT_EQ(seen.front(), "p.1249");
    EXPECT_TRUE(std::is_sorted(seen.rbegin(), seen.rend()));
  }
}

TEST(NewestPage, RejectsMalformedCursors) {
  std::vector<DirEntry> slots(2);
  for (const char* bad : {"x", "2.1.a", "0.", "0.abc.n", "0.12", "0.99999999999.n"}) {
    EXPECT_FALSE(NewestPage(slots, bad).valid()) << bad;
  }
}

TEST(NewestPage, FatTime) {
  EXPECT_EQ(fat_time_string(fat(2027, 1, 1, 20, 11)), "2027-01-01 20:11");
  EXPECT_EQ(fat_time_string(fat(1980, 1, 1, 0, 0)), "");
}
