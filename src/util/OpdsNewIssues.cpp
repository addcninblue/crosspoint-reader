#include "OpdsNewIssues.h"

#include <Logging.h>
#include <Serialization.h>

#include <algorithm>

#include "UrlUtils.h"

namespace {
constexpr const char* QUEUE_PATH = "/.crosspoint/opds_new.tmp";
constexpr size_t MAX_FIELD = 4096;

// A lone ".bak" is a book whose replacement was interrupted; saving under its name would lose it.
bool bookPathTaken(const std::string& path) {
  return Storage.exists(path.c_str()) || Storage.exists((path + ".bak").c_str());
}
}  // namespace

void OpdsNewIssues::removeLeftover() {
  if (Storage.exists(QUEUE_PATH)) Storage.remove(QUEUE_PATH);
}

bool OpdsNewIssues::begin() { return Storage.openFileForWrite("OPDS", QUEUE_PATH, file); }

void OpdsNewIssues::close() {
  if (file.isOpen()) file.close();
  removeLeftover();
}

bool OpdsNewIssues::visitPage(const std::string& url) {
  const uint64_t key = opdsIssueKey({}, url);
  if (pageCount >= MAX_PAGES || std::find(pages, pages + pageCount, key) != pages + pageCount) {
    LOG_ERR("OPDS", "Pagination stopped after %u pages", static_cast<unsigned>(pageCount));
    return false;
  }
  pages[pageCount++] = key;
  return true;
}

OpdsNewIssues::PageResult OpdsNewIssues::addPage(const std::vector<OpdsEntry>& entries, const bool truncated,
                                                 const std::string& pageUrl) {
  // A grouped feed only previews each group.
  const bool grouped = std::any_of(entries.begin(), entries.end(), [](const OpdsEntry& entry) {
    return entry.id == OPDS_SEE_ALL_ID || (entry.type == OpdsEntryType::BOOK && !entry.heading.empty());
  });
  if (truncated || grouped) return PageResult::Incomplete;

  for (const OpdsEntry& entry : entries) {
    OpdsIssue issue;
    if (entry.type != OpdsEntryType::BOOK || !parseOpdsIssue(entry.title, issue)) continue;
    if (issue.series != checkpointSeries) {
      checkpointSeries = issue.series;
      checkpointState = loadOpdsCheckpoint(source, issue.series, checkpoint);
    }
    if (checkpointState == OpdsCheckpointLoad::Error) {
      checkpointSeries.clear();
      return PageResult::StorageError;
    }
    if (checkpointState == OpdsCheckpointLoad::Missing) {
      unseeded = true;
    } else if (checkpoint.isNew(issue.date, opdsIssueKey(entry.id, entry.title))) {
      if (entry.purchase || entry.indirect || entry.lcpLicense || entry.href.empty()) {
        unsupported = true;
      } else if (!add(entry, issue, pageUrl)) {
        return PageResult::StorageError;
      }
    }
  }
  return PageResult::Ok;
}

bool OpdsNewIssues::add(const OpdsEntry& entry, const OpdsIssue& issue, const std::string& pageUrl) {
  // Same id in two series is two issues, as in the checkpoints.
  const uint64_t key = opdsIssueKey({}, issue.series) ^ opdsIssueKey(entry.id, entry.title);
  const auto known = [&](const Slot& slot) { return slot.key == key && slot.date == issue.date; };
  if (std::any_of(slots, slots + count, known)) return true;

  Slot* slot = slots + count;
  if (count == MAX_ISSUES) {
    // Keep the oldest, so checkpoints never pass an issue that was left out.
    more = true;
    slot = std::max_element(slots, slots + count, [](const Slot& a, const Slot& b) { return a.date < b.date; });
    if (issue.date >= slot->date) return true;
  }
  const std::string url = UrlUtils::buildUrl(pageUrl, entry.href);
  // MAX_PAGES full pages of MAX_FIELD records stay far below 4 GB.
  const auto offset = static_cast<uint32_t>(file.position());
  using serialization::tryWriteString;
  if (url.size() > MAX_FIELD || !tryWriteString(file, entry.title) || !tryWriteString(file, entry.author) ||
      !tryWriteString(file, entry.id) || !tryWriteString(file, url)) {
    LOG_ERR("OPDS", "Cannot write the download list");
    return false;
  }
  *slot = {key, issue.date, offset};
  if (count < MAX_ISSUES) ++count;
  return true;
}

bool OpdsNewIssues::finishScan() {
  std::sort(slots, slots + count,
            [](const Slot& a, const Slot& b) { return a.date != b.date ? a.date < b.date : a.offset < b.offset; });
  return file.close();
}

bool OpdsNewIssues::read(const size_t index, OpdsEntry& out) const {
  using serialization::tryReadString;
  HalFile in;
  out = {};
  out.type = OpdsEntryType::BOOK;
  return index < count && Storage.openFileForRead("OPDS", QUEUE_PATH, in) && in.seekSet(slots[index].offset) &&
         tryReadString(in, out.title, MAX_FIELD) && tryReadString(in, out.author, MAX_FIELD) &&
         tryReadString(in, out.id, MAX_FIELD) && tryReadString(in, out.href, MAX_FIELD);
}

std::string unusedOpdsBookPath(const std::string& path) {
  if (!bookPathTaken(path)) return path;
  const size_t dot = path.rfind('.');
  for (int n = 2; n < 100; ++n) {
    const std::string candidate = path.substr(0, dot) + " (" + std::to_string(n) + ")" + path.substr(dot);
    if (!bookPathTaken(candidate)) return candidate;
  }
  LOG_ERR("OPDS", "No free file name");
  return {};
}
