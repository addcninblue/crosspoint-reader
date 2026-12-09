# OPDS: Download all new

A list that contains a title such as `Matt Levine - 2026-11-05 Money Stuff` gets a **Download all new** row at the top.
It downloads the issues that are newer than the last one downloaded from that catalog. Selecting the row starts the run;
Back cancels it.

## Behavior

- The text before ` - YYYY-MM-DD` is the series. Other titles are ignored.
- **Start a series by downloading one of its issues yourself.** Until then the series is skipped, and the result screen
  says so. Books already on the card do not count: a file name does not show which catalog it came from.
- The cutoff is the newest downloaded issue of the series. Issues with the same date are told apart by their catalog id.
  Deleting or moving a book does not change the cutoff.
- All pages of the list are read first, from its first page. If a page fails, repeats, or cannot be read completely,
  nothing is downloaded. Links to other lists are not followed.
- Downloads run oldest first and stop at the first failure, so the next run retries that issue and all later ones. One
  issue that always fails holds back later issues of every series; download a newer issue yourself to move past it.
- Purchases, indirect loans, and LCP licenses are skipped.
- Existing files are never replaced; a taken name becomes `name (2).epub`.

## Limits

- A list may have at most 100 pages. A longer one stops the run before any download; choose a shorter list.
- One run downloads at most 128 issues, the oldest first. Run it again for the rest.
- A series can have at most 64 downloaded issues with the same date. The next one stops the run. To move on, download an
  issue with a newer date yourself; the remaining issues with the old date are then skipped.
- A cutoff belongs to server URL + username + exact series name, not to one list. Changing the URL starts over.
  Use the most complete list: a short list can move the cutoff past issues that it does not show.
- A title with a wrong future date moves the cutoff to that date. To reset all cutoffs, delete
  `/.crosspoint/opds_issues/`.
- The feed parser does not report a `borrow` or `subscribe` link to a plain EPUB as a loan, so that one is downloaded.
- A power loss between saving a book and its cutoff makes the next run save that book again as `name (2).epub`.

## Data on the SD card

`/.crosspoint/opds_issues/<hash>.bin`, one per source and series, written to a `.tmp` file and then moved into place
(`src/util/OpdsIssue.cpp`). Little-endian:

| Bytes | Field |
| --- | --- |
| 4 | `OPI1` |
| 4 | date of the newest issue, as the number YYYYMMDD |
| 8 | hash of server URL and username |
| 2 | number of ids `n` (1-64) |
| 2 | series length `s` |
| 4 | reserved, 0 |
| `s` | series, UTF-8 |
| 8 × `n` | hashes of the ids downloaded with that date |

If power is lost during that move, the previous cutoff is read from `<hash>.bin.bak`. A damaged file stops the run; downloading an issue of that series yourself replaces it.

`/.crosspoint/opds_new.tmp` holds the titles and links of the current run. `OpdsNewIssues` removes it when the run ends,
and opening the OPDS browser removes one left by a power loss.

## Memory

The feed entries are released before the scan, and each page is freed before the next request. During downloads only
`OpdsNewIssues` (about 3.5 KB of heap, fixed size) stays allocated. Nothing stays after the run.

## Tests

- `test/opds_new_issues/OpdsNewIssuesTest.cpp`: titles, cutoffs, planning, and SD failures.
- `test/opds_new_issues/simulator_smoke.py`: the screens, against a local test catalog.
