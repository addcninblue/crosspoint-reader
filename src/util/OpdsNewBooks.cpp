#include "OpdsNewBooks.h"

#include <Logging.h>
#include <Serialization.h>

#include "UrlUtils.h"

namespace {
constexpr const char* QUEUE_PATH = "/.crosspoint/opds_new.tmp";
constexpr size_t MAX_FIELD = 4096;
}  // namespace

bool opdsBookOnCard(const std::string& path) {
  return Storage.exists(path.c_str()) || Storage.exists((path + ".bak").c_str());
}

OpdsNewBooks::~OpdsNewBooks() {
  if (file.isOpen()) file.close();
  if (Storage.exists(QUEUE_PATH)) Storage.remove(QUEUE_PATH);
}

bool OpdsNewBooks::begin() { return Storage.openFileForWrite("OPDS", QUEUE_PATH, file); }

OpdsNewBooks::PageResult OpdsNewBooks::addPage(const std::vector<OpdsEntry>& entries, const std::string& pageUrl,
                                               const Destination& destination) {
  for (const OpdsEntry& entry : entries) {
    if (entry.type != OpdsEntryType::BOOK) continue;
    if (opdsBookOnCard(destination(entry))) return PageResult::Found;
    if (entry.purchase || entry.indirect || entry.lcpLicense || entry.href.empty()) {
      unsupported = true;
      continue;
    }
    if (count == MAX_BOOKS) return PageResult::TooMany;
    const std::string url = UrlUtils::buildUrl(pageUrl, entry.href);
    // MAX_PAGES pages of MAX_BOOKS records of MAX_FIELD bytes stay far below 4 GB.
    const auto offset = static_cast<uint32_t>(file.position());
    using serialization::tryWriteString;
    if (url.size() > MAX_FIELD || !tryWriteString(file, entry.title) || !tryWriteString(file, entry.author) ||
        !tryWriteString(file, url)) {
      LOG_ERR("OPDS", "Cannot write the download list");
      return PageResult::StorageError;
    }
    offsets[count++] = offset;
  }
  return PageResult::NextPage;
}

bool OpdsNewBooks::read(const size_t index, OpdsEntry& out) const {
  using serialization::tryReadString;
  HalFile in;
  out = {};
  out.type = OpdsEntryType::BOOK;
  return index < count && Storage.openFileForRead("OPDS", QUEUE_PATH, in) && in.seekSet(offsets[count - 1 - index]) &&
         tryReadString(in, out.title, MAX_FIELD) && tryReadString(in, out.author, MAX_FIELD) &&
         tryReadString(in, out.href, MAX_FIELD);
}
