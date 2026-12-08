#include <HalStorage.h>
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "OpdsIssue.h"
#include "OpdsNewIssues.h"

namespace {
using PageResult = OpdsNewIssues::PageResult;

constexpr const char* QUEUE = "/.crosspoint/opds_new.tmp";
constexpr const char* PAGE = "http://host/opds/list";
const uint64_t SOURCE = opdsSourceKey("http://host/opds", "me");

OpdsEntry book(const std::string& title, const std::string& id) {
  OpdsEntry entry;
  entry.type = OpdsEntryType::BOOK;
  entry.title = title;
  entry.id = id;
  entry.href = "/get/" + id + ".epub";
  return entry;
}

bool download(const OpdsEntry& entry, const uint64_t source = SOURCE) {
  OpdsIssue issue;
  return parseOpdsIssue(entry.title, issue) && recordOpdsIssue(source, issue, opdsIssueKey(entry.id, entry.title));
}

std::string checkpointFile() {
  for (const auto& [path, node] : fake::files) {
    if (path.ends_with(".bin")) return path;
  }
  return {};
}

struct Scan {
  OpdsNewIssues issues;
  explicit Scan(const std::vector<std::vector<OpdsEntry>>& pages, const uint64_t source = SOURCE) : issues(source) {
    EXPECT_TRUE(issues.begin());
    for (const auto& page : pages) EXPECT_EQ(issues.addPage(page, false, PAGE), PageResult::Ok);
    EXPECT_TRUE(issues.finishScan());
  }
  std::vector<std::string> ids() const {
    std::vector<std::string> out;
    for (size_t i = 0; i < issues.size(); ++i) {
      OpdsEntry entry;
      EXPECT_TRUE(issues.read(i, entry));
      out.push_back(entry.id);
    }
    return out;
  }
};
using Ids = std::vector<std::string>;

class OpdsNewIssuesTest : public ::testing::Test {
 protected:
  void SetUp() override { fake::reset(); }
};

TEST(OpdsIssueTitle, ReadsSeriesAndDate) {
  OpdsIssue issue;
  ASSERT_TRUE(parseOpdsIssue("Matt Levine - 2026-11-05 Money Stuff", issue));
  EXPECT_EQ(issue.series, "Matt Levine");
  EXPECT_EQ(issue.date, 20261105u);
  ASSERT_TRUE(parseOpdsIssue("  A - B  - 2024-02-29", issue));
  EXPECT_EQ(issue.series, "A - B");
  EXPECT_EQ(issue.date, 20240229u);
  ASSERT_TRUE(parseOpdsIssue("A - 2026-01-02 recap - 2025-01-01 x", issue));
  EXPECT_EQ(issue.date, 20260102u);
}

TEST(OpdsIssueTitle, RejectsAnythingElse) {
  OpdsIssue issue;
  for (const char* title :
       {"", " - ", "A Book", "A - B", "A - 2026-11-05x", "A - 2026-13-01 x", "A - 2025-02-29 x", "A - 1900-02-29 x",
        "A - 2026-00-10 x", "A - 2026-11-00 x", "A - 2026-11-31 x", "A - 2026/11/05 x", "A - 2026-11-5 x",
        "A - 0000-01-01 x", " - 2026-11-05 x", "    - 2026-11-05 x", "2026-11-05 x", "A-2026-11-05 x", "A - 2026-11"}) {
    EXPECT_FALSE(parseOpdsIssue(title, issue)) << title;
  }
  EXPECT_FALSE(parseOpdsIssue(std::string(500, 'a') + " - 2026-11-05 x", issue));
}

TEST(OpdsIssueKeys, IdWinsUnlessMissingOrCut) {
  EXPECT_EQ(opdsIssueKey("id", "a"), opdsIssueKey("id", "b"));
  EXPECT_NE(opdsIssueKey("", "a"), opdsIssueKey("", "b"));
  EXPECT_NE(opdsIssueKey("a", ""), opdsIssueKey("", "a"));
  const std::string cut(OpdsLimits::MAX_ID_CHARS, 'x');
  EXPECT_NE(opdsIssueKey(cut, "a"), opdsIssueKey(cut, "b"));
}

TEST(OpdsIssueKeys, SourceIsServerAndAccount) {
  EXPECT_EQ(opdsSourceKey("host/opds/", "me"), opdsSourceKey("http://host/opds", "me"));
  EXPECT_NE(opdsSourceKey("http://host/opds", "me"), opdsSourceKey("http://host/opds", "you"));
  EXPECT_NE(opdsSourceKey("http://host/opds", "me"), opdsSourceKey("http://other/opds", "me"));
}

TEST_F(OpdsNewIssuesTest, NeverBackfillsAnUnseededSeries) {
  Scan scan({{book("A - 2026-11-05 x", "1"), book("A - 2026-11-06 x", "2"), book("Novel", "3")}});
  EXPECT_EQ(scan.issues.size(), 0u);
  EXPECT_TRUE(scan.issues.skippedUnseeded());
}

TEST_F(OpdsNewIssuesTest, BookFilesWithoutProvenanceAreNotABaseline) {
  fake::add("/A - 2026-11-05 x.epub");
  Scan scan({{book("A - 2026-11-06 x", "2")}});
  EXPECT_EQ(scan.issues.size(), 0u);
}

TEST_F(OpdsNewIssuesTest, TakesOnlyNewerIssuesOldestFirstFromUnsortedPages) {
  ASSERT_TRUE(download(book("A - 2026-11-05 x", "5")));
  Scan scan({{book("A - 2026-11-08 x", "8"), book("A - 2026-11-01 x", "1"), book("A - 2026-11-05 x", "5")},
             {book("A - 2026-11-06 x", "6"), book("B - 2026-12-01 x", "b")},
             {book("A - 2026-11-07 x", "7"), book("A - 2026-11-06 x", "6")}});
  EXPECT_EQ(scan.ids(), (Ids{"6", "7", "8"}));
  EXPECT_TRUE(scan.issues.skippedUnseeded());
  OpdsEntry entry;
  ASSERT_TRUE(scan.issues.read(0, entry));
  EXPECT_EQ(entry.href, "http://host/get/6.epub");
  EXPECT_EQ(entry.title, "A - 2026-11-06 x");
  EXPECT_FALSE(scan.issues.read(3, entry));
}

TEST_F(OpdsNewIssuesTest, SameDateIssuesAreToldApartById) {
  ASSERT_TRUE(download(book("A - 2026-11-05 x", "1")));
  const std::vector<OpdsEntry> page = {book("A - 2026-11-05 renamed", "1"), book("A - 2026-11-05 y", "2")};
  EXPECT_EQ(Scan({page}).ids(), Ids{"2"});
  ASSERT_TRUE(download(page[1]));
  EXPECT_EQ(Scan({page}).ids(), Ids{});
}

TEST_F(OpdsNewIssuesTest, ReusedIdsOnDifferentDatesOrSeriesAreKept) {
  ASSERT_TRUE(download(book("A - 2026-11-05 x", "same")));
  ASSERT_TRUE(download(book("B - 2026-11-05 x", "same")));
  Scan scan({{book("A - 2026-11-06 x", "same"), book("A - 2026-11-07 x", "same"), book("B - 2026-11-07 x", "same")}});
  EXPECT_EQ(scan.issues.size(), 3u);
}

TEST_F(OpdsNewIssuesTest, OlderManualDownloadKeepsTheCutoff) {
  ASSERT_TRUE(download(book("A - 2026-11-05 x", "5")));
  ASSERT_TRUE(download(book("A - 2026-10-01 x", "0")));
  EXPECT_EQ(Scan({{book("A - 2026-11-04 x", "4"), book("A - 2026-11-05 x", "5")}}).ids(), Ids{});
}

TEST_F(OpdsNewIssuesTest, SourcesDoNotShareCheckpoints) {
  ASSERT_TRUE(download(book("A - 2026-11-05 x", "5")));
  Scan other({{book("A - 2026-11-06 x", "6")}}, opdsSourceKey("http://host/opds", "you"));
  EXPECT_EQ(other.issues.size(), 0u);
}

TEST_F(OpdsNewIssuesTest, FailedIssueStaysRetryable) {
  const std::vector<OpdsEntry> page = {book("A - 2026-11-08 x", "8"), book("A - 2026-11-06 x", "6"),
                                       book("A - 2026-11-07 x", "7")};
  ASSERT_TRUE(download(book("A - 2026-11-05 x", "5")));
  ASSERT_EQ(Scan({page}).ids(), (Ids{"6", "7", "8"}));
  ASSERT_TRUE(download(page[1]));  // "6" saved, "7" failed, run stopped
  EXPECT_EQ(Scan({page}).ids(), (Ids{"7", "8"}));
}

TEST_F(OpdsNewIssuesTest, PurchasesAndLoansAreSkipped) {
  ASSERT_TRUE(download(book("A - 2026-11-05 x", "5")));
  std::vector<OpdsEntry> page(4, book("A - 2026-11-06 x", "6"));
  page[0].purchase = true;
  page[1].indirect = true;
  page[2].lcpLicense = true;
  page[3].href.clear();
  Scan scan({page});
  EXPECT_EQ(scan.issues.size(), 0u);
  EXPECT_TRUE(scan.issues.skippedUnsupported());
}

TEST_F(OpdsNewIssuesTest, IncompletePagesAreRefused) {
  OpdsNewIssues issues(SOURCE);
  ASSERT_TRUE(issues.begin());
  EXPECT_EQ(issues.addPage({}, true, PAGE), PageResult::Incomplete);
  OpdsEntry seeAll;
  seeAll.id = OPDS_SEE_ALL_ID;
  EXPECT_EQ(issues.addPage({seeAll}, false, PAGE), PageResult::Incomplete);
  auto grouped = book("A - 2026-11-06 x", "6");
  grouped.heading = "Latest";
  EXPECT_EQ(issues.addPage({grouped}, false, PAGE), PageResult::Incomplete);
}

TEST_F(OpdsNewIssuesTest, PaginationLoopsAndLimitStopTheScan) {
  OpdsNewIssues issues(SOURCE);
  EXPECT_TRUE(issues.visitPage("http://host/0"));
  EXPECT_FALSE(issues.visitPage("http://host/0"));
  for (size_t i = 1; i < OpdsNewIssues::MAX_PAGES; ++i)
    EXPECT_TRUE(issues.visitPage("http://host/" + std::to_string(i)));
  EXPECT_FALSE(issues.visitPage("http://host/more"));
}

TEST_F(OpdsNewIssuesTest, OverflowKeepsTheOldest) {
  ASSERT_TRUE(download(book("A - 2000-01-01 x", "seed")));
  std::vector<OpdsEntry> page;
  const int total = static_cast<int>(OpdsNewIssues::MAX_ISSUES) + 10;
  for (int i = total - 1; i >= 0; --i) {  // newest first
    char title[32];
    snprintf(title, sizeof(title), "A - 20%02d-%02d-01 x", 1 + i / 12, 1 + i % 12);
    page.push_back(book(title, std::to_string(i)));
  }
  Scan scan({page});
  const auto ids = scan.ids();
  ASSERT_EQ(ids.size(), OpdsNewIssues::MAX_ISSUES);
  EXPECT_TRUE(scan.issues.hasMore());
  for (size_t i = 0; i < ids.size(); ++i) EXPECT_EQ(ids[i], std::to_string(i));
}

TEST_F(OpdsNewIssuesTest, QueueFileIsAlwaysRemoved) {
  {
    Scan scan({});
    EXPECT_TRUE(fake::files.count(QUEUE));
  }
  EXPECT_FALSE(fake::files.count(QUEUE));
  fake::add(QUEUE);
  OpdsNewIssues::removeLeftover();
  EXPECT_FALSE(fake::files.count(QUEUE));
}

TEST_F(OpdsNewIssuesTest, QueueWriteFailureIsReported) {
  ASSERT_TRUE(download(book("A - 2026-11-05 x", "5")));
  OpdsNewIssues issues(SOURCE);
  ASSERT_TRUE(issues.begin());
  fake::failWritePath = QUEUE;
  EXPECT_EQ(issues.addPage({book("A - 2026-11-06 x", "6")}, false, PAGE), PageResult::StorageError);
  fake::failClosePath = QUEUE;
  EXPECT_FALSE(issues.finishScan());
}

TEST_F(OpdsNewIssuesTest, FailedCheckpointSaveKeepsThePreviousOne) {
  ASSERT_TRUE(download(book("A - 2026-11-05 x", "5")));
  const auto next = book("A - 2026-11-06 x", "6");
  fake::failRename = 0;
  EXPECT_FALSE(download(next));
  fake::failWritePath = checkpointFile() + ".tmp";
  EXPECT_FALSE(download(next));
  fake::failClosePath = checkpointFile() + ".tmp";
  EXPECT_FALSE(download(next));
  fake::failAlloc = 0;
  EXPECT_FALSE(download(next));
  EXPECT_EQ(fake::files.count(checkpointFile() + ".tmp"), 0u);
  EXPECT_EQ(Scan({{next}}).ids(), Ids{"6"});
}

TEST_F(OpdsNewIssuesTest, DamagedCheckpointStopsTheRunUntilAManualDownload) {
  ASSERT_TRUE(download(book("A - 2026-11-05 x", "5")));
  const auto original = fake::files[checkpointFile()]->bytes;
  const auto damage = [&](const std::vector<uint8_t>& bytes) {
    fake::files[checkpointFile()]->bytes = bytes;
    OpdsNewIssues issues(SOURCE);
    ASSERT_TRUE(issues.begin());
    EXPECT_EQ(issues.addPage({book("A - 2026-11-06 x", "6")}, false, PAGE), PageResult::StorageError);
  };
  for (size_t len = 0; len < original.size(); ++len) damage({original.begin(), original.begin() + len});
  auto bytes = original;
  bytes.push_back(0);
  damage(bytes);
  bytes = original;
  bytes[16] = bytes[17] = 0xFF;  // key count
  damage(bytes);

  ASSERT_TRUE(download(book("A - 2026-11-06 x", "6")));
  EXPECT_EQ(Scan({{book("A - 2026-11-06 x", "6"), book("A - 2026-11-07 x", "7")}}).ids(), Ids{"7"});
}

TEST_F(OpdsNewIssuesTest, InterruptedCheckpointSaveUsesTheBackup) {
  const std::vector<OpdsEntry> page = {book("A - 2026-11-04 x", "4"), book("A - 2026-11-05 x", "5"),
                                       book("A - 2026-11-05 y", "5b"), book("A - 2026-11-06 x", "6")};
  ASSERT_TRUE(download(page[1]));
  const std::string path = checkpointFile();
  ASSERT_TRUE(Storage.rename(path.c_str(), (path + ".bak").c_str()));
  EXPECT_EQ(Scan({page}).ids(), (Ids{"5b", "6"}));

  // The next save keeps the id from the backup.
  ASSERT_TRUE(download(page[2]));
  ASSERT_TRUE(fake::files.count(path));
  Storage.remove((path + ".bak").c_str());
  EXPECT_EQ(Scan({page}).ids(), Ids{"6"});
}

TEST_F(OpdsNewIssuesTest, DamagedBackupIsAnErrorNotAnUnseededSeries) {
  ASSERT_TRUE(download(book("A - 2026-11-05 x", "5")));
  const std::string path = checkpointFile();
  ASSERT_TRUE(Storage.rename(path.c_str(), (path + ".bak").c_str()));
  fake::files[path + ".bak"]->bytes.pop_back();
  OpdsNewIssues issues(SOURCE);
  ASSERT_TRUE(issues.begin());
  EXPECT_EQ(issues.addPage({book("A - 2026-11-06 x", "6")}, false, PAGE), PageResult::StorageError);
  EXPECT_FALSE(issues.skippedUnseeded());
}

TEST_F(OpdsNewIssuesTest, BackupDoesNotReplaceADamagedCheckpoint) {
  ASSERT_TRUE(download(book("A - 2026-11-05 x", "5")));
  const std::string path = checkpointFile();
  fake::add(path + ".bak");
  fake::files[path + ".bak"]->bytes = fake::files[path]->bytes;
  fake::files[path]->bytes.pop_back();
  OpdsNewIssues issues(SOURCE);
  ASSERT_TRUE(issues.begin());
  EXPECT_EQ(issues.addPage({book("A - 2026-11-06 x", "6")}, false, PAGE), PageResult::StorageError);
}

TEST_F(OpdsNewIssuesTest, SameDateLimitFailsInsteadOfForgetting) {
  for (size_t i = 0; i < OpdsCheckpoint::MAX_KEYS; ++i) {
    ASSERT_TRUE(download(book("A - 2026-11-05 x", std::to_string(i))));
  }
  EXPECT_FALSE(download(book("A - 2026-11-05 x", "over")));
  EXPECT_TRUE(download(book("A - 2026-11-05 x", "0")));
  EXPECT_TRUE(download(book("A - 2026-11-06 x", "next")));
}

TEST_F(OpdsNewIssuesTest, ExistingFilesAreNeverReused) {
  EXPECT_EQ(unusedOpdsBookPath("/a/b.epub"), "/a/b.epub");
  fake::add("/a/b.epub");
  EXPECT_EQ(unusedOpdsBookPath("/a/b.epub"), "/a/b (2).epub");
  for (int n = 2; n < 100; ++n) fake::add("/a/b (" + std::to_string(n) + ").epub");
  EXPECT_EQ(unusedOpdsBookPath("/a/b.epub"), "");
}

TEST_F(OpdsNewIssuesTest, BooksLeftAsBackupsAreNeverReused) {
  fake::add("/a/b.epub.bak", "original");
  EXPECT_EQ(unusedOpdsBookPath("/a/b.epub"), "/a/b (2).epub");
  fake::add("/a/b (2).epub.bak", "second");
  EXPECT_EQ(unusedOpdsBookPath("/a/b.epub"), "/a/b (3).epub");
  EXPECT_EQ(fake::files.at("/a/b.epub.bak")->bytes.size(), 8u);
  EXPECT_EQ(fake::files.at("/a/b (2).epub.bak")->bytes.size(), 6u);
}
}  // namespace
