"""Receives problems and ideas from the public page. It never gives anything back. See README.md."""
import hashlib
import ipaddress
import json
import os
import re
import secrets
import shutil
import smtplib
import sys
import threading
import time
from collections import defaultdict
from email.message import EmailMessage
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

MB = 1 << 20
ORIGIN = os.environ.get('FEEDBACK_ORIGIN', 'https://siposcsaba89.github.io')
FOLDER = Path(os.environ['STATE_DIRECTORY'])
PORT = int(os.environ.get('FEEDBACK_PORT', '8377'))
KEEP_DAYS = 30
MOST_FILES = 5
LARGEST_FILE = int(os.environ.get('FEEDBACK_FILE_MB', '200')) * MB
MOST_STORED = int(os.environ.get('FEEDBACK_STORED_MB', '20000')) * MB
LEFT_FREE = 5000 * MB
LARGEST_TEXT = 40000
REPORTS_AN_HOUR = 5
REPORTS_A_DAY = 200
MOST_UPLOADS = 4
UPLOAD_SECONDS = 1800
TEXT_SECONDS = 30
KINDS = ('problem', 'camera', 'idea')
FIELDS = {'text': 10000, 'version': 100, 'computer': 300, 'camera': 200, 'language': 2}
ENDINGS = set('cr2 cr3 nef nrw arw srf sr2 raf orf ori rw2 rwl raw pef dng jpg jpeg png webp tif tiff zip json'.split())


class Refused(Exception):
    def __init__(self, status, reason):
        super().__init__(reason)
        self.status = status
        self.reason = reason


class Limits:
    def __init__(self):
        self.lock = threading.Lock()
        self.times = defaultdict(list)  # by a hash of the address, which nobody can calculate without the salt
        self.salt = secrets.token_bytes(16)
        self.today = []
        self.reserved = 0
        self.uploads = threading.BoundedSemaphore(MOST_UPLOADS)

    def count(self, address):
        now = time.monotonic()
        if ':' in address:
            address = str(ipaddress.ip_network(address + '/64', strict=False))
        address = hashlib.blake2b(address.encode(), key=self.salt).digest()
        with self.lock:
            self.forget(now)
            if len(self.times.get(address, ())) >= REPORTS_AN_HOUR or len(self.today) >= REPORTS_A_DAY:
                raise Refused(429, 'too many')
            self.times[address].append(now)
            self.today.append(now)

    def forget(self, now):
        self.today = [t for t in self.today if now - t < 86400]
        for key in list(self.times):
            self.times[key] = [t for t in self.times[key] if now - t < 3600]
            if not self.times[key]:
                del self.times[key]

    def reserve(self, size):
        with self.lock:
            stored = sum(f.stat().st_size for f in FOLDER.glob('*/*') if not f.name.endswith('.part'))
            if stored + self.reserved + size > MOST_STORED or shutil.disk_usage(FOLDER).free - self.reserved - size < LEFT_FREE:
                raise Refused(507, 'full')
            self.reserved += size

    def release(self, size):
        with self.lock:
            self.reserved -= size


limits = Limits()
open_reports = {}  # the secret of a report that still takes files: its folder and how far it is
open_lock = threading.Lock()


def cleaned(value, longest):
    if not isinstance(value, str) or len(value) > longest:
        raise Refused(400, 'field')
    return ''.join(c for c in value if c in '\n\t' or c.isprintable()).strip()


def safe_name(name):
    name = re.sub(r'[^A-Za-z0-9._-]+', '_', name.replace('\\', '/').rsplit('/', 1)[-1]).lstrip('.')[-100:]
    if '.' not in name or name.rsplit('.', 1)[-1].lower() not in ENDINGS:
        raise Refused(415, 'type')
    return name


def write_private(path, data):
    with open(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), 'wb') as file:
        file.write(data)


def add_report(data, address):
    if not isinstance(data, dict) or data.get('kind') not in KINDS:
        raise Refused(400, 'kind')
    report = {name: cleaned(data.get(name, ''), longest) for name, longest in FIELDS.items()}
    if not report['text']:
        raise Refused(400, 'text')
    limits.count(address)
    limits.reserve(LARGEST_TEXT)
    number = secrets.token_hex(3)
    try:
        name = time.strftime('%Y-%m-%d_%H-%M-%S_') + data['kind'] + '_' + number
        folder = FOLDER / name
        folder.mkdir(mode=0o700)
        write_private(folder / 'report.json', json.dumps({'kind': data['kind'], **report}, ensure_ascii=False, indent=2).encode())
    finally:
        limits.release(LARGEST_TEXT)
    key = secrets.token_urlsafe(24)
    now = time.monotonic()
    with open_lock:
        for old in [k for k, r in open_reports.items() if not r['busy'] and now - r['time'] > UPLOAD_SECONDS]:
            del open_reports[old]
        open_reports[key] = {'folder': folder, 'time': now, 'tried': 0, 'stored': 0, 'busy': False}
    try:
        threading.Thread(target=tell, args=(name,), daemon=True).start()
    except RuntimeError:
        print('No mail was sent: too many tasks', file=sys.stderr)
    return key, number


def blocks(body, size, seconds):
    end = time.monotonic() + seconds
    while size:
        block = body.read1(min(size, MB))
        if not block or time.monotonic() > end:
            raise Refused(400, 'incomplete')
        size -= len(block)
        yield block


def add_file(key, name, size, body):
    with open_lock:
        report = open_reports.get(key)
        if not report or time.monotonic() - report['time'] > UPLOAD_SECONDS:
            raise Refused(404, 'unknown')
        name = safe_name(name)
        if not 0 < size <= LARGEST_FILE:
            raise Refused(413, 'large')
        if report['stored'] >= MOST_FILES:
            raise Refused(413, 'files')
        if report['busy'] or not limits.uploads.acquire(blocking=False):
            raise Refused(503, 'busy')
        report['busy'] = True
        report['tried'] += 1
        target = report['folder'] / f'{report["tried"]}_{name}'
    part = target.with_name(target.name + '.part')
    try:
        limits.reserve(size)
        try:
            with open(os.open(part, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), 'wb') as file:
                for block in blocks(body, size, UPLOAD_SECONDS):
                    file.write(block)
            part.rename(target)
            report['stored'] += 1
        finally:
            part.unlink(missing_ok=True)
            limits.release(size)
    finally:
        with open_lock:
            report['busy'] = False
            report['time'] = time.monotonic()
        limits.uploads.release()


def tell(name):
    host, sender, receiver = (os.environ.get('FEEDBACK_MAIL_' + n) for n in ('HOST', 'FROM', 'TO'))
    if not (host and sender and receiver):
        return
    try:
        message = EmailMessage()
        message['Subject'] = 'Phausis: ' + name
        message['From'] = sender
        message['To'] = receiver
        message.set_content('A new report is on the server: ' + name)
        with smtplib.SMTP_SSL(host, timeout=30) as mail:
            mail.login(os.environ.get('FEEDBACK_MAIL_USER', sender), os.environ['FEEDBACK_MAIL_PASSWORD'])
            mail.send_message(message)
    except (OSError, KeyError, smtplib.SMTPException) as error:
        print('No mail was sent:', type(error).__name__, file=sys.stderr)


def remove_old(now):
    for folder in FOLDER.iterdir():
        match = re.fullmatch(r'(\d{4}-\d\d-\d\d_\d\d-\d\d-\d\d)_[a-z]+_[0-9a-f]{6}', folder.name)
        if match and folder.is_dir() and not folder.is_symlink() \
                and now - time.mktime(time.strptime(match[1], '%Y-%m-%d_%H-%M-%S')) > KEEP_DAYS * 86400:
            shutil.rmtree(folder)


def clean_daily():
    while True:
        try:
            remove_old(time.time())
        except (OSError, ValueError) as error:
            print('Old reports were not removed:', type(error).__name__, file=sys.stderr)
        for _ in range(24):
            time.sleep(3600)
            with limits.lock:
                limits.forget(time.monotonic())


class Handler(BaseHTTPRequestHandler):
    server_version = 'feedback'
    sys_version = ''
    timeout = 60

    def answer(self, status, data=None):
        body = json.dumps(data or {}).encode()
        self.close_connection = True
        self.send_response(status)
        self.send_header('Access-Control-Allow-Origin', ORIGIN)
        self.send_header('Content-Type', 'application/json')
        self.send_header('X-Content-Type-Options', 'nosniff')
        self.send_header('Content-Length', str(len(body)))
        self.send_header('Connection', 'close')
        try:
            self.end_headers()
            self.wfile.write(body)
        except OSError:
            pass

    def size(self):
        length = self.headers.get('Content-Length', '')
        if not re.fullmatch(r'\d{1,12}', length) or self.headers.get('Transfer-Encoding'):
            raise Refused(411, 'length')
        return int(length)

    def do_OPTIONS(self):
        self.send_response(204)
        self.send_header('Access-Control-Allow-Origin', ORIGIN)
        self.send_header('Access-Control-Allow-Methods', 'POST, PUT')
        self.send_header('Access-Control-Allow-Headers', 'Content-Type, X-Report, X-Name')
        self.send_header('Access-Control-Max-Age', '86400')
        self.send_header('Content-Length', '0')
        self.end_headers()

    def handle_request(self, work):
        try:
            if self.headers.get('Origin') != ORIGIN:
                raise Refused(403, 'origin')
            self.answer(200, work())
        except Refused as refused:
            self.answer(refused.status, {'error': refused.reason})
        except (ValueError, RecursionError):
            self.answer(400, {'error': 'field'})
        except OSError as error:
            print('Not stored:', type(error).__name__, file=sys.stderr)
            self.answer(500, {'error': 'storage'})

    def do_POST(self):
        def work():
            size = self.size()
            if self.path != '/report' or size > LARGEST_TEXT:
                raise Refused(404 if self.path != '/report' else 413, 'large')
            address = self.headers.get('X-Forwarded-For', self.client_address[0]).rsplit(',', 1)[-1].strip()
            key, number = add_report(json.loads(b''.join(blocks(self.rfile, size, TEXT_SECONDS))), address)
            return {'report': key, 'number': number}
        self.handle_request(work)

    def do_PUT(self):
        def work():
            if self.path != '/file':
                raise Refused(404, 'path')
            add_file(self.headers.get('X-Report', ''), self.headers.get('X-Name', ''), self.size(), self.rfile)
        self.handle_request(work)

    def log_message(self, *_):
        pass


def main():
    FOLDER.mkdir(mode=0o700, parents=True, exist_ok=True)
    for part in FOLDER.glob('*/*.part'):
        part.unlink()
    threading.Thread(target=clean_daily, daemon=True).start()
    ThreadingHTTPServer(('127.0.0.1', PORT), Handler).serve_forever()


if __name__ == '__main__':
    main()
