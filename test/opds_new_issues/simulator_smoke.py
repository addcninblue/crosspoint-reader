#!/usr/bin/env python3
"""Drive "Download all new" in the desktop simulator against a synthetic OPDS catalog.

    pio run -e simulator_x3
    python3 test/opds_new_issues/simulator_smoke.py .pio/build/simulator_x3/program [screenshot-folder]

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

OPEN = (
    "0:WAIT:Entering activity: Home;400:DOWN;700:DOWN;1000:ENTER;"
    "1000:WAIT:Entering activity: WifiSelection;800:ENTER;800:WAIT:SCREEN:.*Alpha - "
)
RUN = OPEN + ";500:SHOT:{shots}/list.bmp;700:ENTER"
# Deliberately unsorted, with an issue repeated on both pages.
PAGES = {
    "/opds": (["08", "05", "02"], "/opds/more"),
    "/opds/more": (["10", "07", "06", "08"], None),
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
            titles = [(f"Alpha - 2026-11-{day} Issue", day) for day in days]
            if self.path == "/opds":
                titles += [("Beta - 2026-11-09 Issue", "beta"), ("A Novel", "novel")]
            entries = "".join(
                f'<entry><title>{title}</title><id>urn:{name}</id><link rel="http://opds-spec.org/acquisition"'
                f' type="application/epub+zip" href="/get/{name}.epub"/></entry>'
                for title, name in titles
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

        def issue(day):
            return f"Alpha - 2026-11-{day} Issue.epub"

        run("unseeded", RUN + ";700:WAIT:SCREEN:.*No new issues.*Some series were skipped", [])
        assert not any(path.startswith("/get/") for path in Catalog.requests)

        # Row 1 is the action, 2 is 11-08, 3 is 11-05. The side buttons (UP, DOWN) turn feed pages.
        run("seed", OPEN + ";500:RIGHT;900:RIGHT;1300:ENTER;1300:WAIT:Entering activity: Details;700:ENTER;"
            "700:WAIT:SCREEN:.*Download all new", [issue("05")])

        Catalog.broken = {"/opds/more"}
        run("page-failure", RUN + ";700:WAIT:SCREEN:.*Failed to parse feed", [issue("05")])

        # A file that this feature did not save must survive under its own name.
        foreign = sd / "Books" / issue("06")
        foreign.write_text("mine")
        Catalog.broken = {"/get/07.epub"}
        stopped = [issue("05"), issue("06"), "Alpha - 2026-11-06 Issue (2).epub"]
        run("issue-failure", RUN + ";700:WAIT:SCREEN:.*Download failed .2/4: Alpha - 2026-11-07", stopped)
        assert foreign.read_text() == "mine"
        assert "/get/08.epub" not in Catalog.requests

        # The simulator reads input only between transfers, so this cancel lands before the third issue.
        Catalog.broken = set()
        Catalog.delay = 2
        cancelled = stopped + [issue("07"), issue("08")]
        run("cancel", RUN + ";700:WAIT:SCREEN:.*1/3: ;300:BACK:1;300:WAIT:SCREEN:.*Download all new", cancelled)
        assert "/get/10.epub" not in Catalog.requests

        Catalog.delay = 0
        everything = cancelled + [issue("10")]
        run("resume", RUN + ";700:WAIT:SCREEN:.*New issues downloaded: 1", everything)
        assert [p for p in Catalog.requests if p.startswith("/get/")] == ["/get/10.epub"]

        # Deleting a book does not bring it back.
        (sd / "Books" / issue("10")).unlink()
        everything.remove(issue("10"))
        # Started from the second page, also after going Back, the scan still begins at the first.
        turn = "500:DOWN;500:WAIT:SCREEN:.*2026-11-07;"
        back = "500:BACK;500:WAIT:SCREEN:.*2026-11-05;"
        second = RUN.replace("Alpha - ;", f"Alpha - ;{turn}{back}{turn}", 1)
        run("nothing-new", second + ";700:WAIT:SCREEN:.*No new issues", everything)
        assert Catalog.requests == ["/opds", "/opds/more"] * 3, Catalog.requests

        # Search from the second page, then Back: the run scans the catalog list, not the results.
        # Keyboard: type the first key, then wrap to OK at the end of the last row.
        search = (
            f"{turn}500:LEFT;500:WAIT:Entering activity: Keyboard;500:ENTER;900:UP;1300:LEFT;1700:ENTER;"
            "1700:WAIT:SCREEN:.*2026-11-30;500:SHOT:{shots}/search.bmp;700:BACK;700:WAIT:SCREEN:.*Test.*2026-11-07;"
        )
        run("search-back", RUN.replace("Alpha - ;", f"Alpha - ;{search}", 1) + ";700:WAIT:SCREEN:.*No new issues", everything)
        found = Catalog.requests[2]
        assert found.startswith("/search?q="), Catalog.requests
        lists = ["/opds", "/opds/more"]
        assert Catalog.requests == lists + [found, "/opds/more"] + lists, Catalog.requests


main()
