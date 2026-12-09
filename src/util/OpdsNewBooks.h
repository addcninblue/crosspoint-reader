#pragma once
#include <HalStorage.h>
#include <OpdsEntry.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// The work list of one "Download all new" run. The feed must list the newest book first: its books
// are queued up to the first one whose file is already on the SD card. Queued books wait in a
// temporary SD file and only their offsets stay in RAM. The file is removed with the object.
class OpdsNewBooks {
 public:
  static constexpr size_t MAX_BOOKS = 50;
  static constexpr size_t MAX_PAGES = 10;
  // SD path a book is saved to.
  using Destination = std::function<std::string(const OpdsEntry&)>;

  // Found: a book of the page is on the card, so the list is complete.
  enum class PageResult { NextPage, Found, TooMany, StorageError };

  OpdsNewBooks() = default;
  ~OpdsNewBooks();
  OpdsNewBooks(const OpdsNewBooks&) = delete;
  OpdsNewBooks& operator=(const OpdsNewBooks&) = delete;

  bool begin();
  PageResult addPage(const std::vector<OpdsEntry>& entries, const std::string& pageUrl, const Destination& destination);
  // Ends the scan; books can be read afterwards.
  bool finish() { return file.close(); }

  size_t size() const { return count; }
  // Oldest first. Fills title, author, and an absolute href.
  bool read(size_t index, OpdsEntry& out) const;
  // Purchases, loans, and LCP books need a step this run cannot do.
  bool skippedUnsupported() const { return unsupported; }

 private:
  HalFile file;
  uint32_t offsets[MAX_BOOKS] = {};
  size_t count = 0;
  bool unsupported = false;
};

// True when `path` or its ".bak" exists. The ".bak" is a book whose replacement was interrupted.
bool opdsBookOnCard(const std::string& path);
