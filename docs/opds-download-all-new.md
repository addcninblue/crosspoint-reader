# OPDS: Download all new

A list of books gets a **Download all new** row at the top. It downloads the books that the list shows above the newest
one already on the SD card. Selecting the row starts the run; Back cancels it.

## How it works

- The list must show the newest book first. The run reads it from its first page, in order, and stops at the first book
  whose file is already on the SD card. Only the books above that one are downloaded. Later pages are not read.
- "On the SD card" means the file name that a manual download would use, in the configured download folder and file
  name format. A `.bak` file with that name counts too.
- **Start by downloading one book of the list yourself.** If no existing book is found within 10 pages, or before more than 50 new books would
  need downloading, nothing is downloaded and the screen says so.
- Downloads run oldest first and stop at the first failure or at Cancel. The next run stops at the newest book saved so
  far, so it retries the rest.
- Existing files are never replaced. When two books of the list have the same file name, the run stops at the second.
- Purchases, indirect loans, and LCP books are skipped, and the result screen says so.
- Links to other lists and grouped lists (several sections) are not supported.

## Limits

- The run trusts the list order. In a list that is not sorted newest first, it can download the wrong books or stop
  early.
- Only file names are compared. Changing the download folder or the file name format, or deleting or renaming the
  newest book, changes where the run stops. Two different books with the same file name look like the same book.
- A page too large to read completely, before the book on the card, stops the run with the same message as a list with
  no book on the card.

## Memory

The feed entries are released before the run, and each page is freed before the next request. The books to download
wait in `/.crosspoint/opds_new.tmp`; only their offsets (200 bytes) stay in RAM during the downloads. The file is
removed when the run ends.

## Tests

- `test/opds_new_books/OpdsNewBooksTest.cpp`: the download list.
- `test/opds_new_books/simulator_smoke.py`: the screens, against a local test catalog.
