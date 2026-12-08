#include "OpdsIssue.h"

#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <OpdsEntry.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "UrlUtils.h"

namespace {
constexpr const char* CHECKPOINT_DIR = "/.crosspoint/opds_issues";
constexpr size_t DATE_LEN = 10;  // YYYY-MM-DD

// On-disk header, followed by the series bytes and then keyCount 64-bit keys (little-endian).
struct CheckpointHeader {
  char magic[4];
  uint32_t date;
  uint64_t source;
  uint16_t keyCount;
  uint16_t seriesLen;
  uint32_t reserved;
};
static_assert(sizeof(CheckpointHeader) == 24);
constexpr char MAGIC[4] = {'O', 'P', 'I', '1'};

constexpr uint64_t FNV_SEED = 14695981039346656037ULL;
uint64_t fnv64(const void* data, const size_t len, uint64_t hash = FNV_SEED) {
  const auto* bytes = static_cast<const uint8_t*>(data);
  for (size_t i = 0; i < len; ++i) hash = (hash ^ bytes[i]) * 1099511628211ULL;
  return hash;
}

// YYYYMMDD, or 0 when the text does not start with a real date.
uint32_t parseDate(const char* text) {
  uint32_t parts[3] = {0, 0, 0};
  int part = 0;
  for (size_t i = 0; i < DATE_LEN; ++i) {
    if (i == 4 || i == 7) {
      if (text[i] != '-') return 0;
      ++part;
    } else {
      if (text[i] < '0' || text[i] > '9') return 0;
      parts[part] = parts[part] * 10 + static_cast<uint32_t>(text[i] - '0');
    }
  }
  const uint32_t year = parts[0], month = parts[1], day = parts[2];
  if (year < 1900 || year > 2199 || month < 1 || month > 12) return 0;
  static constexpr uint8_t DAYS[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const bool leapDay = month == 2 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
  if (day < 1 || day > DAYS[month - 1] + (leapDay ? 1u : 0u)) return 0;
  return year * 10000 + month * 100 + day;
}

std::string checkpointPath(const uint64_t source, const std::string& series) {
  const uint64_t hash = fnv64(series.data(), series.size(), fnv64(&source, sizeof(source)));
  char path[64];
  // newlib-nano has no 64-bit printf.
  snprintf(path, sizeof(path), "%s/%08lx%08lx.bin", CHECKPOINT_DIR, static_cast<unsigned long>(hash >> 32),
           static_cast<unsigned long>(hash & 0xFFFFFFFFu));
  return path;
}

bool readExact(HalFile& file, void* out, const size_t len) {
  return len == 0 || file.read(out, len) == static_cast<int>(len);
}
bool writeExact(HalFile& file, const void* data, const size_t len) { return len == 0 || file.write(data, len) == len; }

bool readCheckpoint(HalFile& file, const uint64_t source, const std::string& series, OpdsCheckpoint& out) {
  CheckpointHeader header;
  char savedSeries[OpdsLimits::MAX_TITLE_CHARS];
  if (!readExact(file, &header, sizeof(header)) || memcmp(header.magic, MAGIC, sizeof(MAGIC)) != 0 ||
      header.source != source || header.seriesLen != series.size() || header.seriesLen > sizeof(savedSeries) ||
      header.keyCount == 0 || header.keyCount > OpdsCheckpoint::MAX_KEYS ||
      file.fileSize() != sizeof(header) + header.seriesLen + header.keyCount * sizeof(uint64_t) ||
      !readExact(file, savedSeries, header.seriesLen) || memcmp(savedSeries, series.data(), header.seriesLen) != 0 ||
      !readExact(file, out.keys, header.keyCount * sizeof(uint64_t))) {
    return false;
  }
  out.date = header.date;
  out.keyCount = header.keyCount;
  return true;
}

bool saveCheckpoint(const uint64_t source, const std::string& series, const OpdsCheckpoint& checkpoint) {
  if (!Storage.exists(CHECKPOINT_DIR) && !Storage.mkdir(CHECKPOINT_DIR)) return false;
  const std::string path = checkpointPath(source, series);
  const std::string tmp = path + ".tmp";
  CheckpointHeader header{};
  memcpy(header.magic, MAGIC, sizeof(MAGIC));
  header.date = checkpoint.date;
  header.source = source;
  header.keyCount = checkpoint.keyCount;
  header.seriesLen = static_cast<uint16_t>(series.size());

  HalFile file;
  if (!Storage.openFileForWrite("OPDS", tmp.c_str(), file)) return false;
  const bool written = writeExact(file, &header, sizeof(header)) && writeExact(file, series.data(), series.size()) &&
                       writeExact(file, checkpoint.keys, checkpoint.keyCount * sizeof(uint64_t));
  const bool closed = file.close();
  if (written && closed && Storage.replaceFile(tmp.c_str(), path.c_str())) return true;
  Storage.remove(tmp.c_str());
  return false;
}
}  // namespace

bool parseOpdsIssue(const std::string& title, OpdsIssue& issue) {
  for (size_t pos = title.find(" - "); pos != std::string::npos; pos = title.find(" - ", pos + 1)) {
    const size_t dateStart = pos + 3;
    const size_t dateEnd = dateStart + DATE_LEN;
    if (title.size() < dateEnd) return false;
    if (title.size() > dateEnd && title[dateEnd] != ' ') continue;
    const uint32_t date = parseDate(title.c_str() + dateStart);
    if (date == 0) continue;
    const size_t first = title.find_first_not_of(' ');
    if (first >= pos) return false;
    const size_t last = title.find_last_not_of(' ', pos);
    const size_t len = last - first + 1;
    if (len > OpdsLimits::MAX_TITLE_CHARS) return false;
    issue.series.assign(title, first, len);
    issue.date = date;
    return true;
  }
  return false;
}

uint64_t opdsIssueKey(const std::string& id, const std::string& title) {
  // The feed parser cuts long ids, so one at the limit may not be unique.
  const bool useId = !id.empty() && id.size() < OpdsLimits::MAX_ID_CHARS;
  const std::string& text = useId ? id : title;
  return fnv64(text.data(), text.size(), fnv64(useId ? "i" : "t", 1));
}

uint64_t opdsSourceKey(const std::string& serverUrl, const std::string& username) {
  std::string key = UrlUtils::ensureProtocol(serverUrl);
  while (!key.empty() && key.back() == '/') key.pop_back();
  key += '\x1f';
  key += username;
  return fnv64(key.data(), key.size());
}

bool OpdsCheckpoint::contains(const uint64_t key) const {
  return std::find(keys, keys + keyCount, key) != keys + keyCount;
}

OpdsCheckpointLoad loadOpdsCheckpoint(const uint64_t source, const std::string& series, OpdsCheckpoint& out) {
  std::string path = checkpointPath(source, series);
  if (!Storage.exists(path.c_str())) {
    // Where replaceFile() leaves the checkpoint if power is lost while it runs.
    path += ".bak";
    if (!Storage.exists(path.c_str())) return OpdsCheckpointLoad::Missing;
  }
  HalFile file;
  if (!Storage.openFileForRead("OPDS", path.c_str(), file) || !readCheckpoint(file, source, series, out)) {
    LOG_ERR("OPDS", "Unreadable issue checkpoint %s", path.c_str());
    return OpdsCheckpointLoad::Error;
  }
  return OpdsCheckpointLoad::Ok;
}

bool recordOpdsIssue(const uint64_t source, const OpdsIssue& issue, const uint64_t key) {
  auto checkpoint = makeUniqueNoThrow<OpdsCheckpoint>();
  if (!checkpoint) {
    LOG_ERR("OPDS", "OOM: %u byte issue checkpoint", static_cast<unsigned>(sizeof(OpdsCheckpoint)));
    return false;
  }
  const bool loaded = loadOpdsCheckpoint(source, issue.series, *checkpoint) == OpdsCheckpointLoad::Ok;
  if (loaded && !checkpoint->isNew(issue.date, key)) return true;
  if (!loaded || issue.date != checkpoint->date) {
    checkpoint->date = issue.date;
    checkpoint->keyCount = 0;
  }
  if (checkpoint->keyCount < OpdsCheckpoint::MAX_KEYS) {
    checkpoint->keys[checkpoint->keyCount++] = key;
    if (saveCheckpoint(source, issue.series, *checkpoint)) return true;
  }
  LOG_ERR("OPDS", "Cannot save issue checkpoint");
  return false;
}
