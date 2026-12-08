#pragma once
#include <HalStorage.h>
#include <OpdsEntry.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "OpdsIssue.h"

// The work list of one "Download all new" run: feed pages go in, the issues newer than each
// series' checkpoint come out oldest first. Entries wait in a temporary SD file, so only a fixed
// index stays in RAM during the downloads. The file goes away with the object.
class OpdsNewIssues {
 public:
  static constexpr size_t MAX_ISSUES = 128;
  static constexpr size_t MAX_PAGES = 100;

  // Incomplete: the page does not list everything, so a checkpoint could pass an unseen issue.
  enum class PageResult { Ok, Incomplete, StorageError };

  explicit OpdsNewIssues(const uint64_t source) : source(source) {}
  ~OpdsNewIssues() { close(); }
  OpdsNewIssues(const OpdsNewIssues&) = delete;
  OpdsNewIssues& operator=(const OpdsNewIssues&) = delete;

  // Deletes a work list that a power loss left behind.
  static void removeLeftover();

  bool begin();
  // False on a page already scanned (a pagination loop) or past MAX_PAGES.
  bool visitPage(const std::string& url);
  PageResult addPage(const std::vector<OpdsEntry>& entries, bool truncated, const std::string& pageUrl);
  // Ends the scan; issues can be read afterwards.
  bool finishScan();

  size_t size() const { return count; }
  // Fills title, author, id, and an absolute href.
  bool read(size_t index, OpdsEntry& out) const;

  bool skippedUnseeded() const { return unseeded; }        // series with no downloaded issue yet
  bool skippedUnsupported() const { return unsupported; }  // purchases, loans, DRM licenses
  bool hasMore() const { return more; }                    // over MAX_ISSUES; the newest ones were left out

 private:
  struct Slot {
    uint64_t key;
    uint32_t date;
    uint32_t offset;
  };

  bool add(const OpdsEntry& entry, const OpdsIssue& issue, const std::string& pageUrl);
  void close();

  uint64_t source;
  HalFile file;
  Slot slots[MAX_ISSUES];
  uint64_t pages[MAX_PAGES];
  OpdsCheckpoint checkpoint;
  std::string checkpointSeries;  // series in `checkpoint`
  OpdsCheckpointLoad checkpointState = OpdsCheckpointLoad::Missing;
  size_t count = 0;
  size_t pageCount = 0;
  bool unseeded = false;
  bool unsupported = false;
  bool more = false;
};

// `path`, or "name (2).epub" and so on when taken. Empty when no name is free.
std::string unusedOpdsBookPath(const std::string& path);
