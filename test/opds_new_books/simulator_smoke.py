#!/usr/bin/env python3
"""Drive "Download all new" in the desktop simulator against a synthetic OPDS catalog.

    pio run -e simulator_x3
    python3 test/opds_new_books/simulator_smoke.py .pio/build/simulator_x3/program [screenshot-folder]

Manual check, not part of CTest: it needs a simulator build. The catalog runs on localhost and
the SD card is a temporary folder.
"""
import json
import os
import subprocess
import sys
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

LIST = (
    "0:WAIT:Entering activity: Home;400:DOWN;700:DOWN;1000:ENTER;1000:WAIT:Entering activity: "
    "WifiSelection;800:ENTER;800:WAIT:SCREEN:.*Download all new;"
)
RUN = LIST + "500:SHOT:{shots}/list.bmp;700:ENTER"
# Newest first, as the feature requires.
PAGES = {
    "/opds": (["10", "09", "08"], "/opds/more"),
    "/opds/more": (["07", "06", "05"], None),
    "/search": (["30"], None),
}


class Catalog(BaseHTTPRequestHandler):
    broken = set()
    delay = 0
    requests = []

    def do_GET(self):
        self.requests.append(self.path)
        page = self.path.partition("?")[0]
        if page in PAGES:
            days, following = PAGES[page]
            entries = "".join(
                f'<entry><title>Issue {n}</title><id>urn:{i}</id><link rel="http://opds-spec.org/acquisition"'
                f' type="application/epub+zip" href="/get/{n}.epub"/></entry>'
                for i, n in enumerate(days)
            )
            link = f'<link rel="next" href="{following}"/>' if following else ""
            link += '<link rel="search" type="application/atom+xml" href="/search?q={searchTerms}"/>'
            body = f'<feed xmlns="http://www.w3.org/2005/Atom"><title>Test</title>{link}{entries}</feed>'.encode()
            status = 503 if self.path in self.broken else 200
        else:
            time.sleep(self.delay)
            status = 503 if self.path in self.broken else 200
            body = b"PK\x03\x04" + self.path.encode()
        self.send_response(status)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):
        pass


def main():
    program = Path(sys.argv[1]).resolve()
    server = ThreadingHTTPServer(("127.0.0.1", 0), Catalog)
    threading.Thread(target=server.serve_forever, daemon=True).start()

    with tempfile.TemporaryDirectory(prefix="crosspoint-opds-sd-") as temp:
        sd = Path(temp)
        shots = Path(sys.argv[2]).resolve() if len(sys.argv) > 2 else sd / "shots"
        shots.mkdir(parents=True, exist_ok=True)
        config = sd / ".crosspoint"
        config.mkdir()
        (sd / "Books").mkdir()
        (config / "settings.json").write_text(
            json.dumps({"pluginsEnabled": 0, "opdsDownloadFolder": "/Books", "opdsFilenameFormat": 2})
        )
        (config / "opds.json").write_text(
            json.dumps({"servers": [{"name": "Test", "url": f"http://127.0.0.1:{server.server_port}/opds"}]})
        )

        def run(name, script, expected):
            """Runs one simulator session, then compares the book files on the card."""
            for path in (config / "wifi.json", config / "state.json"):
                path.unlink(missing_ok=True)
            Catalog.requests.clear()
            script = (script + f";900:SHOT:{{shots}}/{name}.bmp;1200:QUIT").replace("{shots}", str(shots))
            env = os.environ | {
                "SDL_VIDEODRIVER": "dummy",
                "CROSSPOINT_SIM_SD": str(sd),
                "CROSSPOINT_SIM_SCREEN_TEXT": "1",
                "CROSSPOINT_SIM_INPUT_SCRIPT": script,
            }
            result = subprocess.run([program], env=env, capture_output=True, text=True, errors="replace", timeout=180)
            books = sorted(path.name for path in (sd / "Books").iterdir())
            ok = result.returncode == 0 and books == sorted(expected) and not (config / "opds_new.tmp").exists()
            print(f"{'PASS' if ok else 'FAIL'} {name}")
            if not ok:
                print(f"exit {result.returncode}, books {books}, requests {Catalog.requests}")
                print("\n".join((result.stdout + result.stderr).splitlines()[-60:]))
                sys.exit(1)

        def issue(n):
            return f"Issue {n}.epub"

        def downloads():
            return [p for p in Catalog.requests if p.startswith("/get/")]

        nothing = ";700:WAIT:SCREEN:.*No new books to download"
        no_start = ";700:WAIT:SCREEN:.*No book near the"

        # No book of the list on the card: every page is read, nothing is downloaded.
        run("no-start", RUN + no_start, [])
        assert Catalog.requests == ["/opds", "/opds", "/opds/more"], Catalog.requests

        # Row 1 is the action, 2 is Issue 07, 3 is Issue 06. The side buttons (UP, DOWN) turn feed pages.
        turn = "500:DOWN;500:WAIT:SCREEN:.*Issue 07;"
        seed = turn + "500:RIGHT;900:RIGHT;1300:ENTER;1300:WAIT:Entering activity: Details;700:ENTER;"
        run("seed", LIST + seed + "700:WAIT:SCREEN:.*Download all new", [issue("06")])

        Catalog.broken = {"/opds/more"}
        run("page-failure", RUN + ";700:WAIT:SCREEN:.*Failed to parse feed", [issue("06")])
        assert downloads() == []

        # Oldest first; the first failure stops the run.
        Catalog.broken = {"/get/08.epub"}
        stopped = [issue("06"), issue("07")]
        run("issue-failure", RUN + ";700:WAIT:SCREEN:.*Download failed .2/4: Issue 08", stopped)
        assert downloads() == ["/get/07.epub", "/get/08.epub"], Catalog.requests

        # The simulator reads input only between transfers, so this cancel lands before the third book.
        Catalog.broken = set()
        Catalog.delay = 2
        cancelled = stopped + [issue("08"), issue("09")]
        run("cancel", RUN + ";700:WAIT:SCREEN:.*1/3: ;300:BACK:1;300:WAIT:SCREEN:.*Download all new", cancelled)
        assert "/get/10.epub" not in Catalog.requests

        # Retry stops at Issue 09 on the first page; the second page is not read.
        Catalog.delay = 0
        everything = cancelled + [issue("10")]
        run("resume", RUN + ";700:WAIT:SCREEN:.*New books downloaded: 1", everything)
        assert Catalog.requests == ["/opds", "/opds", "/get/10.epub"], Catalog.requests

        # Started from the second page, also after going Back, the scan still begins at the first.
        back = "500:BACK;500:WAIT:SCREEN:.*Issue 10;"
        run("nothing-new", LIST + turn + back + turn + "700:ENTER" + nothing, everything)
        assert Catalog.requests == ["/opds", "/opds/more"] * 2 + ["/opds"], Catalog.requests

        # Search from the second page, then Back: the run scans the catalog list, not the results.
        # Keyboard: type the first key, then wrap to OK at the end of the last row.
        search = (
            f"{turn}500:LEFT;500:WAIT:Entering activity: Keyboard;500:ENTER;900:UP;1300:LEFT;1700:ENTER;"
            "1700:WAIT:SCREEN:.*Issue 30;500:SHOT:{shots}/search.bmp;700:BACK;700:WAIT:SCREEN:.*Test.*Issue 07;"
        )
        run("search-back", LIST + search + "700:ENTER" + nothing, everything)
        found = Catalog.requests[2]
        assert found.startswith("/search?q="), Catalog.requests
        assert Catalog.requests == ["/opds", "/opds/more", found, "/opds/more", "/opds"], Catalog.requests

        # Two books with one file name: the second is not saved over the first.
        PAGES["/opds"] = (["11", "11", "10"], "/opds/more")
        everything.append(issue("11"))
        run("same-name", RUN + ";700:WAIT:SCREEN:.*A file with this name.*2/2: Issue 11", everything)
        assert downloads() == ["/get/11.epub"], Catalog.requests

        # A backup left by an interrupted replacement counts as the book and stays as it is.
        PAGES["/opds"] = (["12", "11"], "/opds/more")
        backup = sd / "Books" / (issue("12") + ".bak")
        backup.write_text("mine")
        run("backup", RUN + nothing, everything + [backup.name])
        assert backup.read_text() == "mine" and downloads() == []

        # Another download folder has none of the books: nothing is downloaded.
        (sd / "Other").mkdir()
        (config / "settings.json").write_text(
            json.dumps({"pluginsEnabled": 0, "opdsDownloadFolder": "/Other", "opdsFilenameFormat": 2})
        )
        run("other-folder", RUN + no_start, everything + [backup.name])
        assert downloads() == [] and not any((sd / "Other").iterdir())

main()
