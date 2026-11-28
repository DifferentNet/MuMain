"""Crashes crash_report_probe each supported way and checks the report it leaves in CrashReports,
then checks the crash dialog's upload of the report against a fake server on 127.0.0.1 and the
dialog's language (config.ini next to the probe, Windows' languages from the environment) and,
on a desktop of the probe's own that is never shown, the real question box's buttons.

Usage: test_crash_report.py <crash_report_probe.exe>
"""
import dataclasses
import http.server
import os
import re
import shutil
import socket
import struct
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
LANGUAGES_VARIABLE = "MU_CRASH_REPORT_NOTICE_LANGUAGES"
NOTICE_VARIABLES = ("MU_CRASH_REPORT_NO_DIALOG", "MU_CONTROL_SOCKET", "MU_CRASH_REPORT_NOTICE_ANSWER",
                    "MU_CRASH_REPORT_URL", "MU_CRASH_REPORT_NOTICE_LOG", LANGUAGES_VARIABLE)
# Windows' languages for the dialog unless a check names others: the checks read its Russian texts.
DEFAULT_WINDOWS_LANGUAGES = "ru-RU"
CONFIG_NAME = "config.ini"
CONFIG_ASIDE_NAME = "config.ini.before-crash-test"
BUTTON_SEPARATOR = " | "
LOG_LABELS = ("language", "window", "buttons", "answer", "sending", "upload", "open folder")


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
    env[LANGUAGES_VARIABLE] = DEFAULT_WINDOWS_LANGUAGES
    env.update(extra or {})
    return env


def config_path(probe):
    """The game's config.ini: next to the probe, as next to Main.exe."""
    return os.path.join(os.path.dirname(probe), CONFIG_NAME)


def write_config(probe, locale):
    """config.ini with [UI] Locale=`locale` as the game writes it; None: no config.ini."""
    path = config_path(probe)
    if os.path.exists(path):
        os.remove(path)
    if locale is not None:
        with open(path, "w", encoding="ascii", newline="\r\n") as f:
            f.write(f"[Window]\nWidth=1024\n[UI]\nLocale={locale}\nFontSize=12\n")


class ConfigAside:
    """A config.ini found next to the probe waits under another name until the checks end."""

    def __init__(self, probe):
        self.path, self.aside = config_path(probe), os.path.join(os.path.dirname(probe), CONFIG_ASIDE_NAME)

    def __enter__(self):
        if os.path.exists(self.aside):
            raise RuntimeError(f"{self.aside} is left from an earlier run: put it back as {CONFIG_NAME} or remove it")
        if os.path.exists(self.path):
            os.rename(self.path, self.aside)
        return self

    def __exit__(self, *args):
        if os.path.exists(self.path):
            os.remove(self.path)
        if os.path.exists(self.aside):
            os.rename(self.aside, self.path)


def log_entries(notice):
    """[(label, value)] of the dialog's log, in order."""
    labels = "|".join(re.escape(label) for label in LOG_LABELS)
    parts = re.split(rf"^\[({labels})\]\n", notice, flags=re.M)
    return [(parts[i], parts[i + 1].removesuffix("\n")) for i in range(1, len(parts) - 1, 2)]


def log_values(notice, label):
    return [value for name, value in log_entries(notice) if name == label]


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
    if (len(texts) != 1 or texts[0] not in notice or texts[0][:-4] + ".dmp" not in notice or
            "личные сообщения" not in notice):
        return f"notice {kind}: the dialog text does not name the report {texts}:\n{notice}", notice, None
    return None, notice, os.path.join(folder, texts[0])


def check_notice(probe, kind="access-violation", gpu_hint=False):
    """With no answer given the dialog closes (Cancel) and does nothing else. A lost GPU also asks
    the player to update the graphics driver; other crashes don't."""
    problem, notice, _ = crash_with_notice(probe, kind)
    if problem:
        return problem
    if ("Видеокарта перестала отвечать" in notice) != gpu_hint:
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


HEAD_END = b"\r\n\r\n"
RECEIVE_BYTES = 64 * 1024
# How long the raw server waits for a connection or for bytes before it gives up on the dialog copy.
RAW_SOCKET_TIMEOUT = 30
ACCEPT_POLL = 0.2
# The cut answer stays this long before the reset: the dialog copy reads what came by then, since a
# reset throws away what it has not read yet. Its loop reads within milliseconds.
RESET_DELAY = 0.5
# Winsock's struct linger is two u_short: on, 0 seconds, so close() resets the connection.
LINGER_RESET = struct.pack("HH", 1, 0)


def read_head(connection):
    """(request line and headers, the body's first bytes) of one request, read up to the blank line."""
    data = b""
    while HEAD_END not in data:
        chunk = connection.recv(RECEIVE_BYTES)
        if not chunk:
            break
        data += chunk
    head, _, rest = data.partition(HEAD_END)
    return head, rest


def content_length(head):
    match = re.search(rb"^content-length:\s*(\d+)", head, flags=re.I | re.M)
    return int(match.group(1)) if match else 0


def answer_head(status, length):
    return (f"HTTP/1.1 {status} {http.HTTPStatus(status).phrase}\r\nContent-Type: application/json\r\n"
            f"Content-Length: {length}\r\n\r\n").encode()


class RawReportServer:
    """The website as it refuses a large report on 127.0.0.1, without http.server: it reads the
    request's head and answers `status` with `body` before the body has arrived. `cut` None: the
    whole answer, then it stops writing and reads the rest to the end (the website's soft close). `cut` n:
    the head and n bytes of the body, then a pause and a reset. `reads_body`: the whole request is
    read before it answers. Keeps each request's head and how many body bytes came."""

    def __init__(self, status, body, cut, reads_body=False):
        self.status, self.body, self.cut, self.reads_body = status, body, cut, reads_body
        self.requests, self.stopped = [], threading.Event()
        self.listener = socket.create_server(("127.0.0.1", 0))
        self.listener.settimeout(ACCEPT_POLL)
        self.port = self.listener.getsockname()[1]
        self.url = f"http://127.0.0.1:{self.port}{UPLOAD_PATH}"
        self.thread = threading.Thread(target=self.serve, daemon=True)

    def serve(self):
        while not self.stopped.is_set():
            try:
                connection, _ = self.listener.accept()
            except TimeoutError:
                continue
            with connection:
                connection.settimeout(RAW_SOCKET_TIMEOUT)
                try:
                    self.answer(connection)
                except OSError:
                    pass  # the dialog copy hung up first: the request is kept as far as it came

    def answer(self, connection):
        head, rest = read_head(connection)
        request = {"head": head, "received": len(rest)}
        self.requests.append(request)
        while self.reads_body and request["received"] < content_length(head):
            chunk = connection.recv(RECEIVE_BYTES)
            if not chunk:
                break
            request["received"] += len(chunk)
        if self.cut is None:
            connection.sendall(answer_head(self.status, len(self.body)) + self.body)
            connection.shutdown(socket.SHUT_WR)
            while chunk := connection.recv(RECEIVE_BYTES):
                request["received"] += len(chunk)
            return
        connection.sendall(answer_head(self.status, len(self.body)) + self.body[:self.cut])
        time.sleep(RESET_DELAY)
        connection.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, LINGER_RESET)

    def __enter__(self):
        self.thread.start()
        return self

    def __exit__(self, *args):
        self.stopped.set()
        self.thread.join()
        self.listener.close()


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
    if "Отчёт отправлен" not in notice or SENT_ID not in notice:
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
                               ("Не удалось отправить", "сервер сейчас занят"), True, 1),
    "storage-full": DialogCase("yes", 503, b'{"ok": false, "error": "full"}',
                               ("Не удалось отправить", "место для отчётов"), True, 1),
    "reception-off": DialogCase("yes", 503, b'{"ok": false, "error": "off"}',
                                ("приём отчётов на сервере сейчас выключен",), True, 1),
    "too-large": DialogCase("yes", 413, b'{"ok": false, "error": "too_large"}', ("слишком большой",), True, 1),
    "bad-request": DialogCase("yes", 400, b'{"ok": false, "error": "bad"}', ("код 400",), True, 1),
    # Not followed: the report goes nowhere else.
    "redirect": DialogCase("yes", 302, b"", ("сервер отклонил отчёт (код 302)",), True, 1,
                           headers={"Location": "/elsewhere"}),
    # A 200 that isn't the server's own answer (a portal, a proxy's page) has not kept the report.
    "ok-missing": DialogCase("yes", 200, b'{"id": "r-1"}', ("сервер отклонил отчёт (код 200)",), True, 1),
    "id-missing": DialogCase("yes", 200, b'{"ok": true}', ("сервер отклонил отчёт (код 200)",), True, 1),
    "not-json": DialogCase("yes", 200, b"<html>ok</html>", ("сервер отклонил отчёт (код 200)",), True, 1),
    "unreachable": DialogCase("yes", None, b"", ("Не удалось отправить", "нет связи с сервером"), True, 0),
    "big-dump": DialogCase("yes", 200, b'{"ok": true, "id": "r-big"}', ("Отчёт отправлен", "r-big", "больше 16 МБ"),
                           False, 1, big_dump=True),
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


@dataclasses.dataclass
class RefusalCase:
    status: int
    body: bytes
    cut: int | None                # None: the whole answer, then the server reads to the end; n: n bytes, a reset
    outcome: str                   # the [upload] outcome
    needed: tuple                  # texts the log must have
    reads_body: bool = False       # the server reads the whole request first


# A dump of several MiB under the server's limit, more than the connection holds on its way: the
# server answers while the dialog copy is still sending it.
REFUSAL_DUMP_BYTES = 8 * 1024 * 1024
NETWORK_ERROR = "ошибка сети"
FULL_BODY = b'{"ok": false, "error": "full"}'

# The server refuses a large report before its dump has arrived. The player sees the server's reason, also
# when the connection breaks after the refusal's head; a 200 cut short is no proof the report was kept.
REFUSAL_CASES = {
    "rate-limited-early": RefusalCase(429, b'{"ok": false, "error": "limit"}', None, "rate-limited",
                                      ("Не удалось отправить", "сервер сейчас занят")),
    "reception-off-early": RefusalCase(503, b'{"ok": false, "error": "off"}', None, "reception-off",
                                       ("приём отчётов на сервере сейчас выключен",)),
    "rate-limited-reset": RefusalCase(429, b'{"ok": false, "error": "limit"}', 10, "rate-limited",
                                      ("Не удалось отправить", "сервер сейчас занят")),
    "storage-full-reset": RefusalCase(503, FULL_BODY, len(FULL_BODY) - 1, "storage-full", ("место для отчётов",)),
    # All but the last brace: the id came, yet the report counts as not sent.
    "sent-reset": RefusalCase(200, SENT_BODY, len(SENT_BODY) - 1, "network-error",
                              ("Не удалось отправить", NETWORK_ERROR), reads_body=True),
}


def write_refusal_dump(text_path):
    """A crash-*.dmp of REFUSAL_DUMP_BYTES next to the report, so the dialog takes it."""
    dump_path = os.path.join(os.path.dirname(text_path), "crash-refusal.dmp")
    with open(dump_path, "wb") as f:
        f.write(DUMP_SIGNATURE + b"\0" * (REFUSAL_DUMP_BYTES - len(DUMP_SIGNATURE)))
    return dump_path


def check_refusal(probe, text_path, name):
    case = REFUSAL_CASES[name]
    dump_path = write_refusal_dump(text_path)
    try:
        with RawReportServer(case.status, case.body, case.cut, case.reads_body) as server:
            notice = run_dialog(probe, text_path, dump_path, "yes", server.url)
    finally:
        os.remove(dump_path)
    upload = (log_values(notice, "upload") or [""])[0]
    if not upload.startswith(f"{case.outcome}, HTTP {case.status}, id , dump included"):
        return f"refusal {name}: upload {upload!r}, expected {case.outcome} with the dump:\n{notice}"
    missing = [text for text in case.needed if text not in notice]
    if missing or (NETWORK_ERROR in notice) != (case.outcome == "network-error"):
        return f"refusal {name}: the log lacks {missing} or says {NETWORK_ERROR!r} wrongly:\n{notice}"
    if f"[open folder]\n{text_path}" not in notice:
        return f"refusal {name}: the folder did not open:\n{notice}"
    if len(server.requests) != 1 or not server.requests[0]["head"].startswith(f"POST {UPLOAD_PATH} ".encode()):
        return f"refusal {name}: {len(server.requests)} requests, expected one POST to {UPLOAD_PATH}"
    length, received = content_length(server.requests[0]["head"]), server.requests[0]["received"]
    if length <= REFUSAL_DUMP_BYTES:
        return f"refusal {name}: the request is smaller than the dump"
    # The answer came before the connection could hold the dump: libcurl stopped sending at the refusal.
    if case.cut is None and received >= length:
        return f"refusal {name}: the dump went on after the refusal ({received} of {length} bytes)"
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
        if "Отчёт не найден" not in notice or server.requests:
            return f"location {name}: {text_arg} was not refused ({len(server.requests)} requests):\n{notice}"
        if any(label in notice for label in ("[answer]", "[upload]", "[open folder]")):
            return f"location {name}: the dialog did more than say the report is not found:\n{notice}"
        return None
    finally:
        shutil.rmtree(scratch, ignore_errors=True)
        for path in made:
            if os.path.exists(path):
                os.remove(path)


@dataclasses.dataclass
class LanguageCase:
    config: str | None             # [UI] Locale of config.ini; None: no config.ini
    windows: str                   # Windows' display languages, most wanted first, ';' between
    language: str                  # the dialog's language
    buttons: str                   # its buttons' labels, Yes | No | Cancel
    needed: tuple                  # texts the log must have
    answer: str = "cancel"
    status: int = 200              # the server's answer to a sent report
    body: bytes = SENT_BODY


RUSSIAN_BUTTONS = "Отправить | Открыть папку | Закрыть"
ROMANIAN_BUTTONS = "Trimite | Deschide folderul | Închide"
ENGLISH_BUTTONS = "Send | Open folder | Close"

# The dialog speaks config.ini's language when the game has texts in it and it is not English (the
# game ships with English there, so English means not chosen), else the first of Windows' languages
# the dialog has, else English. Romanian and Moldovan (ro, mo) count as Romanian.
LANGUAGE_CASES = {
    "config-ru": LanguageCase("ru", "en-US", "ru", RUSSIAN_BUTTONS, (
        "MU Skynet закрылась из-за ошибки.", "Отправить: отправить отчёт.",
        "Открыть папку: открыть папку с отчётом", "Закрыть: закрыть окно.")),
    "config-en-windows-ro-md": LanguageCase("en", "ro-MD;ru-RU", "ro", ROMANIAN_BUTTONS, (
        "MU Skynet s-a închis din cauza unei erori.", "Trimite: trimite raportul.",
        "Deschide folderul: deschide folderul cu raportul", "Închide: închide fereastra.")),
    "no-config-windows-fr": LanguageCase(None, "fr-FR", "en", ENGLISH_BUTTONS, (
        "MU Skynet closed because of an error.", "Send: send the report.",
        "Open folder: open the folder with the report", "Close: close this window.")),
    "config-de": LanguageCase("de", "ru-RU", "de", "Senden | Ordner öffnen | Schließen", (
        "MU Skynet wurde wegen eines Fehlers beendet.",)),
    "config-zh-tw": LanguageCase("zh-TW", "ru-RU", "zh-TW", "傳送 | 開啟資料夾 | 關閉", ("MU Skynet 因發生錯誤而關閉。",)),
    "windows-mo": LanguageCase(None, "mo-MD", "ro", ROMANIAN_BUTTONS, ("MU Skynet s-a închis din cauza unei erori.",)),
    "config-unknown-windows-uk": LanguageCase("fr", "fr-FR;uk-UA", "uk", "Надіслати | Відкрити теку | Закрити", (
        "MU Skynet закрилася через помилку.",)),
    "windows-en-before-ru": LanguageCase(None, "en-US;ru-RU", "en", ENGLISH_BUTTONS, (
        "MU Skynet closed because of an error.",)),
    "sent-ro": LanguageCase("ro", "en-US", "ro", ROMANIAN_BUTTONS, (
        "[sending]\nTrimitem raportul dezvoltatorilor…",
        f"Raportul a fost trimis, mulțumim! Numărul raportului: {SENT_ID}."), answer="yes"),
    "not-sent-en": LanguageCase(None, "en-GB", "en", ENGLISH_BUTTONS, (
        "[sending]\nSending the report to the developers…",
        "The report could not be sent: the server is busy right now"), answer="yes", status=429,
        body=b'{"ok": false, "error": "limit"}'),
}


def check_language(probe, text_path, name):
    case = LANGUAGE_CASES[name]
    write_config(probe, case.config)
    try:
        with FakeReportServer(case.status, case.body) as server:
            notice = run_dialog(probe, text_path, text_path[:-4] + ".dmp", case.answer, server.url,
                                {LANGUAGES_VARIABLE: case.windows})
    finally:
        write_config(probe, None)
    if log_values(notice, "language") != [case.language]:
        return f"language {name}: {log_values(notice, 'language')}, expected {case.language}:\n{notice}"
    if log_values(notice, "buttons") != [case.buttons]:
        return f"language {name}: buttons {log_values(notice, 'buttons')}, expected {case.buttons}"
    missing = [text for text in case.needed if text not in notice]
    if missing:
        return f"language {name}: the log lacks {missing}:\n{notice}"
    return None


# The dialog's languages: the game's own (Options -> Language) and Romanian.
LANGUAGE_CODES = ("en", "de", "es", "id", "ja", "pl", "pt", "ru", "tl", "uk", "zh-TW", "ro")
LABEL_COLONS = ":："


def language_problems(code, question, labels, sent, not_sent, text_path):
    """What is wrong with one language's question (cancelled), report sent and report refused."""
    text_name, dump_name = os.path.basename(text_path), os.path.basename(text_path)[:-4] + ".dmp"
    problems = []
    if len(labels) != 3 or len(set(labels)) != 3 or not all(label.strip() for label in labels):
        problems.append(f"labels {labels}")
    for label in labels:
        if not re.search(rf"^{re.escape(label)}[{LABEL_COLONS}]", question, flags=re.M):
            problems.append(f"no line of the question starts with {label!r} and a colon")
    if text_name not in question or dump_name not in question:
        problems.append("the question does not name the report's files")
    if SENT_ID not in sent:
        problems.append("the thanks lacks the report's number")
    if "400" not in not_sent or text_name not in not_sent or dump_name not in not_sent:
        problems.append("the refusal lacks the code or the files")
    for text in (question, sent, not_sent):
        if "{" in text or "}" in text:
            problems.append(f"a placeholder is left: {text!r}")
    return [f"language {code}: {problem}" for problem in problems]


def run_in_language(probe, text_path, code, answer, status, body):
    write_config(probe, code)
    try:
        with FakeReportServer(status, body) as server:
            return run_dialog(probe, text_path, text_path[:-4] + ".dmp", answer, server.url,
                              {LANGUAGES_VARIABLE: "fr-FR"})  # the dialog has no French: config.ini decides
    finally:
        write_config(probe, None)


def check_every_language(probe, text_path):
    """Each language picked by config.ini: its question names each button with the button's own label,
    no placeholder is left in any window, and no two languages share a question."""
    problems, questions = [], {}
    for code in LANGUAGE_CODES:
        asked = run_in_language(probe, text_path, code, "cancel", 200, SENT_BODY)
        sent = run_in_language(probe, text_path, code, "yes", 200, SENT_BODY)
        refused = run_in_language(probe, text_path, code, "yes", 400, b'{"ok": false, "error": "bad"}')
        languages = [log_values(log, "language") for log in (asked, sent, refused)]
        if languages != [[code]] * 3:
            problems.append(f"language {code}: the dialog spoke {languages}:\n{asked}")
            continue
        question = (log_values(asked, "window") or [""])[0]
        labels = (log_values(asked, "buttons") or [""])[0].split(BUTTON_SEPARATOR)
        sending = log_values(sent, "sending")
        if len(sending) != 1 or not sending[0].strip() or "{" in sending[0]:
            problems.append(f"language {code}: the sending window's text is {sending}")
        sent_window = (log_values(sent, "window") or ["", ""])[-1]
        refused_window = (log_values(refused, "window") or ["", ""])[-1]
        problems += language_problems(code, question, labels, sent_window, refused_window, text_path)
        if question in questions.values():
            problems.append(f"language {code}: the same question as another language")
        questions[code] = question
    return problems


def check_self_test(probe):
    """The probe's own checks of the language rule and the buttons' layout."""
    result = subprocess.run([probe, "notice-self-test"], timeout=60, capture_output=True, text=True)
    if result.returncode != 0:
        return f"notice self-test failed:\n{result.stdout}{result.stderr}"
    return None


HOOK_TEST_SKIPPED = 2  # the probe's exit code when it has no desktop of its own for the boxes
HOOK_TEST_TIMEOUT = 180  # the probe itself gives up after 120 s on a box that never closes


def check_hook_test(probe):
    """The real question box in every language on a desktop that is never shown: (problem, why it was skipped)."""
    result = subprocess.run([probe, "notice-hook-test"], timeout=HOOK_TEST_TIMEOUT, capture_output=True, text=True)
    output = f"{result.stdout}{result.stderr}"
    if result.returncode == HOOK_TEST_SKIPPED and output.startswith("skipped:"):
        return None, f"notice hook test {output.strip()}"
    if result.returncode != 0:
        return f"notice hook test failed:\n{output}", None
    return None, None


UPLOAD_CHECKS = (1 + len(DIALOG_CASES) + len(REFUSAL_CASES) + len(ADDRESS_CASES) + len(LOCATION_CASES) +
                 len(LANGUAGE_CASES) + len(LANGUAGE_CODES))


def check_uploads(probe):
    problem, text_path = check_upload_after_crash(probe)
    if problem:
        return [problem] + ["not run"] * (UPLOAD_CHECKS - 1)
    problems = [check_dialog(probe, text_path, name) for name in DIALOG_CASES]
    problems += [check_refusal(probe, text_path, name) for name in REFUSAL_CASES]
    problems += [check_address(probe, text_path, name) for name in ADDRESS_CASES]
    problems += [check_location(probe, text_path, name) for name in LOCATION_CASES]
    problems += [check_language(probe, text_path, name) for name in LANGUAGE_CASES]
    problems = [p for p in problems if p]
    # One failed check per language at most.
    by_language = {}
    for language_problem in check_every_language(probe, text_path):
        by_language.setdefault(language_problem.split(":")[0], []).append(language_problem)
    problems += ["\n".join(found) for found in by_language.values()]
    return problems


def main():
    sys.stdout.reconfigure(errors="backslashreplace")  # the logs are Russian and English, the console may be neither
    probe = os.path.abspath(sys.argv[1])  # with forward slashes too: the dialog opens the folder by its Windows path
    if subprocess.run([probe, "none"], timeout=60).returncode != 0:
        print("the probe failed without crashing")
        return 1
    failures = [problem for problem in (run(probe, kind) for kind in CASES) if problem]
    with ConfigAside(probe):
        for notice_problem in (check_notice(probe), check_notice(probe, "gpu-lost", gpu_hint=True),
                               check_self_test(probe)):
            if notice_problem:
                failures.append(notice_problem)
        failures += check_uploads(probe)
    shutil.rmtree(reports_folder(probe), ignore_errors=True)
    hook_problem, hook_skipped = check_hook_test(probe)
    if hook_problem:
        failures.append(hook_problem)
    skipped = [hook_skipped] if hook_skipped else []
    for problem in failures + skipped:
        print(problem)
    total = len(CASES) + 4 + UPLOAD_CHECKS
    summary = f"{total - len(failures) - len(skipped)} of {total} checks passed"
    print(summary + (f", {len(skipped)} skipped" if skipped else ""))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
