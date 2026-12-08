#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

// A dated catalog entry titled "Series - YYYY-MM-DD Title".
struct OpdsIssue {
  std::string series;
  uint32_t date = 0;  // YYYYMMDD
};

// False when the title carries no valid date after " - ". The series is everything before that
// separator, so a series name may itself contain " - ".
bool parseOpdsIssue(const std::string& title, OpdsIssue& issue);

// Identifies an issue among those of the same series and date.
uint64_t opdsIssueKey(const std::string& id, const std::string& title);

// Identifies a catalog account. A hash, so a secret in the URL is not copied to another file.
uint64_t opdsSourceKey(const std::string& serverUrl, const std::string& username);

// The newest issue downloaded for one series of one catalog account. Kept on SD, one file per
// series, so it survives deleting or moving the book.
struct OpdsCheckpoint {
  static constexpr size_t MAX_KEYS = 64;
  uint32_t date = 0;
  uint16_t keyCount = 0;
  uint64_t keys[MAX_KEYS];  // issues already downloaded with this date

  bool contains(uint64_t key) const;
  bool isNew(uint32_t issueDate, uint64_t key) const {
    return issueDate > date || (issueDate == date && !contains(key));
  }
};

enum class OpdsCheckpointLoad { Ok, Missing, Error };
OpdsCheckpointLoad loadOpdsCheckpoint(uint64_t source, const std::string& series, OpdsCheckpoint& out);

// Notes a finished download. An issue older than the checkpoint leaves it unchanged; an unreadable
// checkpoint is replaced. False when the checkpoint could not be saved.
bool recordOpdsIssue(uint64_t source, const OpdsIssue& issue, uint64_t key);
