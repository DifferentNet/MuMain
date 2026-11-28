"""Crashes crash_report_probe each supported way and checks the report it leaves in CrashReports,
then checks the crash dialog's upload of the report against a fake server on 127.0.0.1.

Usage: test_crash_report.py <crash_report_probe.exe>
"""
import dataclasses
import http.server
import os
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time

CASES = {
    # kind: (text the report must contain, whether a dump is required)
    "access-violation": ("access violation", True),
    "stack-overflow": ("stack overflow", True),
    "cpp-exception": ("runtime_error", True),
    "abort": ("abort() was called", True),
    "pure-call": ("pure virtual function call", True),
    "terminate": ("std::terminate() was called", True),
    "heap-corruption": ("heap corruption", True),
    "thread-exception": ("std::terminate() on another thread", True),
    "folder-gone": ("access violation", True),
    "gpu-lost": ("GPU device lost: test", True),
    # The dump would wait for the heap lock the crashed thread holds: the text report is enough.
    "heap-locked": ("access violation", False),
}
DUMP_SIGNATURE = b"MDMP"
EXCEPTION_STREAM = 6  # MINIDUMP_STREAM_TYPE ExceptionStream
UPLOAD_PATH = "/crash-report"
USER_AGENT = "MuSkynet-CrashReport/1"
DUMP_LIMIT = 16 * 1024 * 1024
SENT_ID = "r-test-1"
SENT_BODY = b'{"ok": true, "id": "%s"}' % SENT_ID.encode()
NOTICE_VARIABLES = ("MU_CRASH_REPORT_NO_DIALOG", "MU_CONTROL_SOCKET", "MU_CRASH_REPORT_NOTICE_ANSWER",
                    "MU_CRASH_REPORT_URL", "MU_CRASH_REPORT_NOTICE_LOG")


def has_exception_stream(data):
    """The dump helper reads the crash through pointers into the crashed process: check it got them."""
    count, rva = int.from_bytes(data[8:12], "little"), int.from_bytes(data[12:16], "little")
    return any(int.from_bytes(data[rva + 12 * i:rva + 12 * i + 4], "little") == EXCEPTION_STREAM for i in range(count))


def reports_folder(probe):
    """Where the probe, like the game, writes its reports; the dialog sends nothing from elsewhere."""
    return os.path.join(os.path.dirname(probe), "CrashReports")


def run(probe, kind):
    folder = reports_folder(probe)
    shutil.rmtree(folder, ignore_errors=True)
    env = dict(os.environ, MU_CRASH_REPORT_NO_DIALOG="1")
    result = subprocess.run([probe, kind], env=env, timeout=120, capture_output=True)
    if result.returncode == 0:
        return f"{kind}: the probe did not crash"
    texts = sorted(n for n in os.listdir(folder) if n.endswith(".txt")) if os.path.isdir(folder) else []
    if len(texts) != 1:
        return f"{kind}: expected one report, found {texts}"
    with open(os.path.join(folder, texts[0]), encoding="utf-8") as f:
        text = f.read()
    expected, dump_expected = CASES[kind]
    if expected not in text or "crash_report_probe.exe+0x" not in text:
        return f"{kind}: report lacks {expected!r} or a probe address:\n{text}"
    dump = os.path.join(folder, texts[0][:-4] + ".dmp")
    if dump_expected:
        if not os.path.isfile(dump):
            return f"{kind}: no dump next to the report:\n{text}"
        if "Dump: written by a second copy of the game" not in text:
            return f"{kind}: the dump was not written by the helper copy:\n{text}"
        with open(dump, "rb") as f:
            data = f.read()
            if data[:4] != DUMP_SIGNATURE:
                return f"{kind}: the dump is not a minidump"
            if not has_exception_stream(data):
                return f"{kind}: the dump has no exception stream"
    elif os.path.isfile(dump):
        return f"{kind}: a half-written dump was left next to the text-only report"
    return None


def notice_environment(log, extra=None):
    """The dialog wanted, written to `log` instead of shown (MU_CRASH_REPORT_NOTICE_LOG)."""
    env = {k: v for k, v in os.environ.items() if k not in NOTICE_VARIABLES}
    env["MU_CRASH_REPORT_NOTICE_LOG"] = log
    env.update(extra or {})
    return env


def wait_for_log(log, seconds):
    """The dialog writes its log once, at the end (beside it, then renamed): seen means complete."""
    deadline = time.monotonic() + seconds
    while not os.path.isfile(log) and time.monotonic() < deadline:
        time.sleep(0.2)
    if not os.path.isfile(log):
        return None
    with open(log, "rb") as f:
        notice = f.read().decode("utf-16-le")
    os.remove(log)
    return notice


def crash_with_notice(probe, kind, extra_env=None):
    """A crash with the dialog wanted starts a second probe with --crash-notice; it writes the
    dialogs' texts and what it did to the log instead of showing them.
    Returns (problem, the log's text, the report's .txt path)."""
    folder = reports_folder(probe)
    shutil.rmtree(folder, ignore_errors=True)
    log = os.path.join(os.path.dirname(probe), "crash-notice.log")
    if os.path.exists(log):
        os.remove(log)
    started = time.monotonic()
    result = subprocess.run([probe, kind], env=notice_environment(log, extra_env), timeout=120, capture_output=True)
    if result.returncode == 0:
        return f"notice {kind}: the probe did not crash", "", None
    if time.monotonic() - started > 15:
        return f"notice {kind}: the crashed probe waited instead of closing", "", None
    notice = wait_for_log(log, 30)
    if notice is None:
        return f"notice {kind}: no --crash-notice process wrote its text", "", None
    texts = sorted(n for n in os.listdir(folder) if n.endswith(".txt")) if os.path.isdir(folder) else []
    if len(texts) != 1 or texts[0] not in notice or texts[0][:-4] + ".dmp" not in notice or "private" not in notice:
        return f"notice {kind}: the dialog text does not name the report {texts}:\n{notice}", notice, None
    return None, notice, os.path.join(folder, texts[0])


def check_notice(probe, kind="access-violation", gpu_hint=False):
    """With no answer given the dialog closes (Cancel) and does nothing else. A lost GPU also asks
    the player to update the graphics driver; other crashes don't."""
    problem, notice, _ = crash_with_notice(probe, kind)
    if problem:
        return problem
    if ("graphics card" in notice) != gpu_hint:
        return f"notice {kind}: the graphics driver hint is {'missing' if gpu_hint else 'there'}:\n{notice}"
    if "[answer]\ncancel" not in notice or "[upload]" in notice or "[open folder]" in notice:
        return f"notice {kind}: Cancel did more than close the dialog:\n{notice}"
    return None


class FakeReportServer:
    """The website's POST /crash-report on 127.0.0.1: keeps every request (any method), answers
    `status`, `body` and `headers`."""

    def __init__(self, status=200, body=SENT_BODY, headers=None):
        self.status, self.body, self.headers, self.requests = status, body, headers or {}, []
        outer = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def answer(self):
                length = self.headers.get("Content-Length")
                data = self.rfile.read(int(length)) if length else b""
                outer.requests.append({"method": self.command, "path": self.path, "headers": self.headers,
                                       "body": data})
                self.send_response(outer.status)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(outer.body)))
                for name, value in outer.headers.items():
                    self.send_header(name, value)
                self.end_headers()
                self.wfile.write(outer.body)

            do_POST = do_GET = do_PUT = answer

            def log_message(self, *args):
                pass

        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.port = self.server.server_address[1]
        self.url = f"http://127.0.0.1:{self.port}{UPLOAD_PATH}"
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)

    def __enter__(self):
        self.thread.start()
        return self

    def __exit__(self, *args):
        self.server.shutdown()
        self.server.server_close()


def closed_port_url():
    """An address on this computer where nothing listens."""
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    return f"http://127.0.0.1:{port}{UPLOAD_PATH}"


def multipart_parts(content_type, body):
    """{field: (file name, data)} of a multipart/form-data body, or None when it is not one."""
    match = re.search(r'boundary="?([^";]+)"?', content_type or "")
    if not (content_type or "").startswith("multipart/form-data") or not match:
        return None
    parts = {}
    for chunk in body.split(b"--" + match.group(1).encode())[1:]:
        if chunk.startswith(b"--"):
            break
        head, _, data = chunk.removeprefix(b"\r\n").partition(b"\r\n\r\n")
        name = re.search(rb'name="([^"]+)"', head)
        filename = re.search(rb'filename="([^"]+)"', head)
        if name:
            parts[name.group(1).decode()] = (filename.group(1).decode() if filename else None,
                                             data.removesuffix(b"\r\n"))
    return parts


def request_problem(request, text_path, dump_path):
    """What is wrong with one upload against the contract: a POST to the path, a plain Content-Length
    body, the User-Agent, no cookie, the parts txt and (when dump_path) dmp as the files on disk."""
    headers, body = request["headers"], request["body"]
    if request["method"] != "POST" or request["path"] != UPLOAD_PATH:
        return f"{request['method']} to {request['path']}"
    if headers.get("Content-Length") != str(len(body)) or headers.get("Transfer-Encoding"):
        return f"no plain Content-Length body: {dict(headers)}"
    if headers.get("User-Agent") != USER_AGENT or headers.get("Cookie") or headers.get("Expect"):
        return f"wrong User-Agent, a cookie or Expect: {dict(headers)}"
    parts = multipart_parts(headers.get("Content-Type"), body)
    if parts is None:
        return f"not multipart/form-data: {headers.get('Content-Type')}"
    expected = {"txt": text_path} if dump_path is None else {"txt": text_path, "dmp": dump_path}
    if sorted(parts) != sorted(expected):
        return f"parts {sorted(parts)}, expected {sorted(expected)}"
    for field, path in expected.items():
        with open(path, "rb") as f:
            if parts[field] != (os.path.basename(path), f.read()):
                return f"part {field} is not {os.path.basename(path)} as on disk"
    return None


def check_upload_after_crash(probe):
    """Yes after a real crash: the dialog copy posts both files over libcurl's Schannel and thanks
    with the server's id. Returns (problem, the report's .txt path) for the checks after it."""
    with FakeReportServer() as server:
        problem, notice, text_path = crash_with_notice(
            probe, "access-violation", {"MU_CRASH_REPORT_NOTICE_ANSWER": "yes", "MU_CRASH_REPORT_URL": server.url})
    if problem:
        return problem, None
    if len(server.requests) != 1:
        return f"upload: {len(server.requests)} requests reached the server:\n{notice}", None
    problem = request_problem(server.requests[0], text_path, text_path[:-4] + ".dmp")
    if problem:
        return f"upload: {problem}", None
    if "Отчёт отправлен" not in notice or "has been sent" not in notice or SENT_ID not in notice:
        return f"upload: no thanks with the report's id:\n{notice}", None
    if "[open folder]" in notice:
        return f"upload: the folder opened after a sent report:\n{notice}", None
    if "Schannel" not in notice:
        return f"upload: libcurl does not use Windows' Schannel for TLS:\n{notice}", None
    return None, text_path


def run_dialog(probe, text_path, dump_path, answer, url, extra_env=None):
    """Runs the dialog copy on its own on a report, answering for the player. Returns its log."""
    log = os.path.join(os.path.dirname(probe), "crash-notice-direct.log")
    if os.path.exists(log):
        os.remove(log)
    env = notice_environment(log, {"MU_CRASH_REPORT_NOTICE_ANSWER": answer, "MU_CRASH_REPORT_URL": url,
                                   **(extra_env or {})})
    subprocess.run([probe, "--crash-notice", text_path, dump_path], env=env, timeout=120, capture_output=True)
    return wait_for_log(log, 5) or ""


@dataclasses.dataclass
class DialogCase:
    answer: str
    status: int | None             # the server's answer; None: nothing listens
    body: bytes
    needed: tuple                  # texts the log must have
    opens_folder: bool
    requests: int                  # requests that reach the server
    headers: dict = dataclasses.field(default_factory=dict)
    big_dump: bool = False         # send a dump over the server's limit instead


DIALOG_CASES = {
    "rate-limited": DialogCase("yes", 429, b'{"ok": false, "error": "limit"}',
                               ("Не удалось отправить", "сервер сейчас занят", "server is busy"), True, 1),
    "storage-full": DialogCase("yes", 503, b'{"ok": false, "error": "full"}',
                               ("Не удалось отправить", "место для отчётов", "no room for more reports"), True, 1),
    "reception-off": DialogCase("yes", 503, b'{"ok": false, "error": "off"}',
                                ("приём отчётов на сервере сейчас выключен", "not taking reports"), True, 1),
    "too-large": DialogCase("yes", 413, b'{"ok": false, "error": "too_large"}', ("слишком большой", "too large"),
                            True, 1),
    "bad-request": DialogCase("yes", 400, b'{"ok": false, "error": "bad"}', ("код 400", "code 400"), True, 1),
    # Not followed: the report goes nowhere else.
    "redirect": DialogCase("yes", 302, b"", ("сервер отклонил отчёт (код 302)", "code 302"), True, 1,
                           headers={"Location": "/elsewhere"}),
    # A 200 that isn't the server's own answer (a portal, a proxy's page) has not kept the report.
    "ok-missing": DialogCase("yes", 200, b'{"id": "r-1"}', ("сервер отклонил отчёт (код 200)",), True, 1),
    "id-missing": DialogCase("yes", 200, b'{"ok": true}', ("сервер отклонил отчёт (код 200)",), True, 1),
    "not-json": DialogCase("yes", 200, b"<html>ok</html>", ("сервер отклонил отчёт (код 200)",), True, 1),
    "unreachable": DialogCase("yes", None, b"", ("Не удалось отправить", "нет связи с сервером", "could not be sent"),
                              True, 0),
    "big-dump": DialogCase("yes", 200, b'{"ok": true, "id": "r-big"}',
                           ("Отчёт отправлен", "r-big", "больше 16 МБ", "larger than 16 MB"), False, 1, big_dump=True),
    "no": DialogCase("no", 200, b"", ("[answer]\nno",), True, 0),
    "cancel": DialogCase("cancel", 200, b"", ("[answer]\ncancel",), False, 0),
}


def check_dialog(probe, text_path, name):
    case = DIALOG_CASES[name]
    dump_path = text_path[:-4] + ".dmp"
    if case.big_dump:
        dump_path = os.path.join(os.path.dirname(text_path), "crash-big.dmp")
        with open(dump_path, "wb") as f:
            f.write(DUMP_SIGNATURE + b"\0" * (DUMP_LIMIT + 1 - len(DUMP_SIGNATURE)))
    requests = []
    if case.status is None:
        notice = run_dialog(probe, text_path, dump_path, case.answer, closed_port_url())
    else:
        with FakeReportServer(case.status, case.body, case.headers) as server:
            notice = run_dialog(probe, text_path, dump_path, case.answer, server.url)
        requests = server.requests
    missing = [text for text in case.needed if text not in notice]
    if missing:
        return f"dialog {name}: the log lacks {missing}:\n{notice}"
    if (f"[open folder]\n{text_path}" in notice) != case.opens_folder:
        return f"dialog {name}: the folder {'did not open' if case.opens_folder else 'opened'}:\n{notice}"
    if len(requests) != case.requests:
        return f"dialog {name}: {len(requests)} requests reached the server, expected {case.requests}"
    if requests:
        problem = request_problem(requests[0], text_path, None if case.big_dump else dump_path)
        if problem:
            return f"dialog {name}: {problem}"
    return None


# MU_CRASH_REPORT_URL, {port}: the server's port, {other}: a second server's. Taken only as https to
# anywhere or as plain http to 127.0.0.1, never with a user name or password.
ADDRESS_CASES = {
    "user-before-host": ("http://127.0.0.1:{port}@localhost:{other}/crash-report", False),
    "user-on-https": ("https://user:secret@127.0.0.1:{port}/crash-report", False),
    "plain-http-elsewhere": ("http://192.0.2.1/crash-report", False),
    "localhost-by-name": ("http://localhost:{port}/crash-report", False),
    "lookalike-host": ("http://127.0.0.1.example.invalid:{port}/crash-report", False),
    "upper-case-scheme": ("HTTP://127.0.0.1:{port}/crash-report", True),
}


def check_address(probe, text_path, name):
    template, taken = ADDRESS_CASES[name]
    with FakeReportServer() as server, FakeReportServer() as other:
        url = template.format(port=server.port, other=other.port)
        notice = run_dialog(probe, text_path, text_path[:-4] + ".dmp", "yes", url)
    reached = len(server.requests) + len(other.requests)
    if taken:
        if "[upload]\nsent" not in notice or len(server.requests) != 1 or other.requests:
            return f"address {name}: {url} was not sent to:\n{notice}"
        return None
    if "[upload]\nbad-address" not in notice or "MU_CRASH_REPORT_URL" not in notice or reached:
        return f"address {name}: {url} was not refused before connecting ({reached} requests):\n{notice}"
    if "[open folder]" not in notice:
        return f"address {name}: the folder did not open:\n{notice}"
    return None


def copy_into(path, folder, name=None):
    """`path` copied into `folder` (as `name`); returns the copy's path."""
    os.makedirs(folder, exist_ok=True)
    copy = os.path.join(folder, name or os.path.basename(path))
    shutil.copy(path, copy)
    return copy


# Each place returns (the .txt to name, the .dmp to name, extra environment, files it made outside
# `scratch`) for the report at `text` and an empty folder `scratch`.
def in_local_app_data(text, scratch):
    folder = os.path.join(scratch, "MuSkynet", "CrashReports")
    return copy_into(text, folder), copy_into(text[:-4] + ".dmp", folder), {"LOCALAPPDATA": scratch}, []


def back_in_through_dot_dot(text, scratch):
    folder = os.path.dirname(text)
    return os.path.join(folder, "..", "CrashReports", os.path.basename(text)), text[:-4] + ".dmp", {}, []


def in_another_crash_reports(text, scratch):
    folder = os.path.join(scratch, "CrashReports")
    return copy_into(text, folder), copy_into(text[:-4] + ".dmp", folder), {}, []


def not_a_crash_name(text, scratch):
    notes = copy_into(text, os.path.dirname(text), "notes.txt")
    return notes, text[:-4] + ".dmp", {}, [notes]


def dump_elsewhere(text, scratch):
    return text, copy_into(text[:-4] + ".dmp", scratch), {}, []


def out_through_dot_dot(text, scratch):
    folder = os.path.dirname(text)
    outside = copy_into(text, os.path.dirname(folder))  # next to the probe, beside CrashReports
    return os.path.join(folder, "..", os.path.basename(text)), text[:-4] + ".dmp", {}, [outside]


def stream_name(text, scratch):
    return text + ":hidden", text[:-4] + ".dmp", {}, []


# name: (place, whether the dialog takes the files). It takes only crash-*.txt / crash-*.dmp in the
# CrashReports folder next to the game or in %LOCALAPPDATA%\MuSkynet\CrashReports.
LOCATION_CASES = {
    "local-app-data": (in_local_app_data, True),
    "back-in-through-dot-dot": (back_in_through_dot_dot, True),
    "another-crash-reports": (in_another_crash_reports, False),
    "not-a-crash-name": (not_a_crash_name, False),
    "dump-elsewhere": (dump_elsewhere, False),
    "out-through-dot-dot": (out_through_dot_dot, False),
    "stream-name": (stream_name, False),
}


def check_location(probe, text_path, name):
    place, taken = LOCATION_CASES[name]
    scratch = tempfile.mkdtemp(prefix="crash-place-")
    made = []
    try:
        text_arg, dump_arg, env, made = place(text_path, scratch)
        with FakeReportServer() as server:
            notice = run_dialog(probe, text_arg, dump_arg, "yes", server.url, env)
        if taken:
            if "Отчёт отправлен" not in notice or len(server.requests) != 1:
                return f"location {name}: {text_arg} was not sent:\n{notice}"
            problem = request_problem(server.requests[0], text_arg, dump_arg)
            return f"location {name}: {problem}" if problem else None
        if "Отчёт не найден" not in notice or "not found" not in notice or server.requests:
            return f"location {name}: {text_arg} was not refused ({len(server.requests)} requests):\n{notice}"
        if any(label in notice for label in ("[answer]", "[upload]", "[open folder]")):
            return f"location {name}: the dialog did more than say the report is not found:\n{notice}"
        return None
    finally:
        shutil.rmtree(scratch, ignore_errors=True)
        for path in made:
            if os.path.exists(path):
                os.remove(path)


UPLOAD_CHECKS = 1 + len(DIALOG_CASES) + len(ADDRESS_CASES) + len(LOCATION_CASES)


def check_uploads(probe):
    problem, text_path = check_upload_after_crash(probe)
    if problem:
        return [problem] + ["not run"] * (UPLOAD_CHECKS - 1)
    problems = [check_dialog(probe, text_path, name) for name in DIALOG_CASES]
    problems += [check_address(probe, text_path, name) for name in ADDRESS_CASES]
    problems += [check_location(probe, text_path, name) for name in LOCATION_CASES]
    return [p for p in problems if p]


def main():
    sys.stdout.reconfigure(errors="backslashreplace")  # the logs are Russian and English, the console may be neither
    probe = sys.argv[1]
    if subprocess.run([probe, "none"], timeout=60).returncode != 0:
        print("the probe failed without crashing")
        return 1
    failures = [problem for problem in (run(probe, kind) for kind in CASES) if problem]
    for notice_problem in (check_notice(probe), check_notice(probe, "gpu-lost", gpu_hint=True)):
        if notice_problem:
            failures.append(notice_problem)
    failures += check_uploads(probe)
    shutil.rmtree(reports_folder(probe), ignore_errors=True)
    for problem in failures:
        print(problem)
    total = len(CASES) + 2 + UPLOAD_CHECKS
    print(f"{total - len(failures)} of {total} checks passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
