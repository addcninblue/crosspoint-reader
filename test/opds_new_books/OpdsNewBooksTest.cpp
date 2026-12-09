#include <HalStorage.h>
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "OpdsNewBooks.h"

namespace {
using PageResult = OpdsNewBooks::PageResult;

constexpr const char* QUEUE = "/.crosspoint/opds_new.tmp";
constexpr const char* PAGE = "http://host/opds/list";

OpdsEntry book(const std::string& title) {
  OpdsEntry entry;
  entry.type = OpdsEntryType::BOOK;
  entry.title = title;
  entry.author = "A";
  entry.href = "/get/" + title + ".epub";
  return entry;
}

std::string path(const OpdsEntry& entry) { return "/Books/" + entry.title + ".epub"; }

std::vector<std::string> titles(const OpdsNewBooks& books) {
  std::vector<std::string> out;
  for (size_t i = 0; i < books.size(); ++i) {
    OpdsEntry entry;
    EXPECT_TRUE(books.read(i, entry));
    out.push_back(entry.title);
  }
  return out;
}
using Titles = std::vector<std::string>;

class OpdsNewBooksTest : public ::testing::Test {
 protected:
  void SetUp() override { fake::reset(); }
};

TEST_F(OpdsNewBooksTest, QueuesUpToTheFirstBookOnTheCardOldestFirst) {
  fake::add("/Books/c.epub");
  OpdsNewBooks books;
  ASSERT_TRUE(books.begin());
  OpdsEntry nav;
  nav.title = "More";
  nav.href = "/more";
  EXPECT_EQ(books.addPage({book("e"), nav, book("d"), book("c"), book("b")}, PAGE, path), PageResult::Found);
  ASSERT_TRUE(books.finish());
  EXPECT_EQ(titles(books), (Titles{"d", "e"}));

  OpdsEntry first;
  ASSERT_TRUE(books.read(0, first));
  EXPECT_EQ(first.author, "A");
  EXPECT_EQ(first.href, "http://host/get/d.epub");
  EXPECT_FALSE(books.read(2, first));
}

TEST_F(OpdsNewBooksTest, FollowsPagesUntilTheBookOnTheCard) {
  fake::add("/Books/b.epub");
  OpdsNewBooks books;
  ASSERT_TRUE(books.begin());
  EXPECT_EQ(books.addPage({book("d"), book("c")}, PAGE, path), PageResult::NextPage);
  EXPECT_EQ(books.addPage({book("b"), book("a")}, PAGE, path), PageResult::Found);
  ASSERT_TRUE(books.finish());
  EXPECT_EQ(titles(books), (Titles{"c", "d"}));
}

TEST_F(OpdsNewBooksTest, NewestBookOnTheCardQueuesNothing) {
  fake::add("/Books/b.epub");
  OpdsNewBooks books;
  ASSERT_TRUE(books.begin());
  EXPECT_EQ(books.addPage({book("b"), book("a")}, PAGE, path), PageResult::Found);
  EXPECT_EQ(books.size(), 0u);
}

TEST_F(OpdsNewBooksTest, BackupOfAnInterruptedReplacementCountsAsOnTheCard) {
  fake::add("/Books/b.epub.bak");
  OpdsNewBooks books;
  ASSERT_TRUE(books.begin());
  EXPECT_EQ(books.addPage({book("c"), book("b")}, PAGE, path), PageResult::Found);
  EXPECT_EQ(books.size(), 1u);
  EXPECT_TRUE(opdsBookOnCard("/Books/b.epub"));
  EXPECT_FALSE(opdsBookOnCard("/Books/c.epub"));
}

// Another folder or file name format gives other paths, so nothing matches.
TEST_F(OpdsNewBooksTest, NoBookOnTheCardNeverFindsAStart) {
  fake::add("/Other/b.epub");
  OpdsNewBooks books;
  ASSERT_TRUE(books.begin());
  EXPECT_EQ(books.addPage({book("c"), book("b")}, PAGE, path), PageResult::NextPage);
}

TEST_F(OpdsNewBooksTest, StopsWhenTheListIsFull) {
  std::vector<OpdsEntry> page;
  for (size_t i = 0; i <= OpdsNewBooks::MAX_BOOKS; ++i) page.push_back(book("n" + std::to_string(i)));
  OpdsNewBooks books;
  ASSERT_TRUE(books.begin());
  EXPECT_EQ(books.addPage(page, PAGE, path), PageResult::TooMany);
  EXPECT_EQ(books.size(), OpdsNewBooks::MAX_BOOKS);
}

TEST_F(OpdsNewBooksTest, SkipsBooksThatNeedAnotherStep) {
  fake::add("/Books/a.epub");
  OpdsEntry buy = book("buy");
  buy.purchase = true;
  OpdsEntry lcp = book("lcp");
  lcp.lcpLicense = true;
  OpdsNewBooks books;
  ASSERT_TRUE(books.begin());
  EXPECT_EQ(books.addPage({buy, book("b"), lcp, book("a")}, PAGE, path), PageResult::Found);
  ASSERT_TRUE(books.finish());
  EXPECT_EQ(titles(books), (Titles{"b"}));
  EXPECT_TRUE(books.skippedUnsupported());
}

TEST_F(OpdsNewBooksTest, ReportsWriteFailureAndRemovesTheListFile) {
  {
    OpdsNewBooks books;
    ASSERT_TRUE(books.begin());
    fake::failWrite = 0;
    EXPECT_EQ(books.addPage({book("b")}, PAGE, path), PageResult::StorageError);
    EXPECT_TRUE(Storage.exists(QUEUE));
  }
  EXPECT_FALSE(Storage.exists(QUEUE));
}

TEST_F(OpdsNewBooksTest, ReportsReadFailure) {
  fake::add("/Books/a.epub");
  OpdsNewBooks books;
  ASSERT_TRUE(books.begin());
  EXPECT_EQ(books.addPage({book("b"), book("a")}, PAGE, path), PageResult::Found);
  ASSERT_TRUE(books.finish());
  fake::failRead = 0;
  OpdsEntry entry;
  EXPECT_FALSE(books.read(0, entry));
}
}  // namespace
