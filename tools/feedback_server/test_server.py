import http.client
import json
import os
import socket
import tempfile
import threading
import time
import unittest
import unittest.mock
from pathlib import Path

os.environ['STATE_DIRECTORY'] = tempfile.mkdtemp()
os.environ['FEEDBACK_FILE_MB'] = '2'
os.environ['FEEDBACK_STORED_MB'] = '5'
import server

PAGE = {'Origin': server.ORIGIN}


class ServerTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.http = server.ThreadingHTTPServer(('127.0.0.1', 0), server.Handler)
        threading.Thread(target=cls.http.serve_forever, daemon=True).start()

    def setUp(self):
        server.limits.times.clear()
        server.limits.today.clear()
        server.shutil.rmtree(server.FOLDER)
        server.FOLDER.mkdir()

    def send(self, method, path, body, headers=PAGE):
        connection = http.client.HTTPConnection('127.0.0.1', self.http.server_port, timeout=10)
        try:
            connection.request(method, path, body, headers)
            answer = connection.getresponse()
            return answer.status, json.loads(answer.read() or '{}')
        finally:
            connection.close()

    def report(self, **fields):
        return self.send('POST', '/report', json.dumps({'kind': 'problem', 'text': 'It broke', **fields}))

    def file(self, key, name='IMG_1.CR2', data=b'raw'):
        return self.send('PUT', '/file', data, {**PAGE, 'X-Report': key, 'X-Name': name})[0]

    def announce(self, key, size):
        return self.send('PUT', '/file', None, {**PAGE, 'X-Report': key, 'X-Name': 'a.zip', 'Content-Length': str(size)})[0]

    def stored(self):
        return sorted(p.name for p in server.FOLDER.glob('*/*'))

    def test_keeps_a_report_with_its_file(self):
        status, answer = self.report(email='a@example.org', computer='Árvíz')
        self.assertEqual(status, 200)
        self.assertEqual(self.file(answer['report'], '../../etc/IMG 1.CR2', b'x' * server.MB), 200)
        self.assertEqual(self.stored(), ['1_IMG_1.CR2', 'report.json'])
        saved = next(server.FOLDER.glob('*/report.json'))
        self.assertEqual(json.loads(saved.read_text())['computer'], 'Árvíz')
        self.assertNotIn('example.org', saved.read_text())
        self.assertTrue(saved.parent.name.endswith('_problem_' + answer['number']))
        self.assertEqual(saved.stat().st_mode & 0o777, 0o600)

    def test_refuses_what_is_no_report(self):
        self.assertEqual(self.report(text='  ')[0], 400)
        self.assertEqual(self.report(kind='../x')[0], 400)
        self.assertEqual(self.report(version=['x'])[0], 400)
        self.assertEqual(self.send('POST', '/report', '{')[0], 400)
        self.assertEqual(self.send('POST', '/report', '{}', {'Origin': 'https://example.org'})[0], 403)
        self.assertEqual(self.send('POST', '/report', 'x' * (server.LARGEST_TEXT + 1))[0], 413)
        self.assertEqual(self.stored(), [])

    def test_refuses_files(self):
        key = self.report()[1]['report']
        self.assertEqual(self.file('wrong'), 404)
        self.assertEqual(self.file('wrong', data=b''), 404)
        self.assertEqual(self.file(key, 'virus.exe'), 415)
        self.assertEqual(self.file(key, '.zip'), 415)
        self.assertEqual(self.file(key, data=b''), 413)
        self.assertEqual(self.announce(key, 2 * server.MB + 1), 413)
        for _ in range(server.MOST_FILES):
            self.assertEqual(self.file(key), 200)
        self.assertEqual(self.file(key), 413)

    def test_a_broken_upload_leaves_no_file(self):
        key = self.report()[1]['report']
        connection = http.client.HTTPConnection('127.0.0.1', self.http.server_port, timeout=10)
        connection.putrequest('PUT', '/file')
        for name, value in {**PAGE, 'X-Report': key, 'X-Name': 'a.zip', 'Content-Length': '1000'}.items():
            connection.putheader(name, value)
        connection.endheaders(b'half')
        connection.sock.shutdown(1)
        self.assertEqual(connection.getresponse().status, 400)
        connection.close()
        self.assertEqual(self.stored(), ['report.json'])
        self.assertEqual(server.limits.reserved, 0)

    def test_slow_uploads_end_and_can_be_repeated(self):
        key = self.report()[1]['report']
        with unittest.mock.patch.object(server, 'UPLOAD_SECONDS', 0.3):
            for _ in range(server.MOST_FILES + 1):
                with socket.create_connection(('127.0.0.1', self.http.server_port), 5) as slow:
                    slow.sendall(f'PUT /file HTTP/1.1\r\nOrigin: {server.ORIGIN}\r\nX-Report: {key}\r\nX-Name: a.zip\r\nContent-Length: 1000\r\n\r\n'.encode())
                    for _ in range(5):
                        time.sleep(0.08)
                        slow.sendall(b'x')
                    self.assertIn(b' 400 ', slow.recv(100))
        self.assertEqual(self.file(key), 200)

    def test_a_deep_text_is_refused(self):
        self.assertEqual(self.send('POST', '/report', '[' * 30000)[0], 400)

    def test_neighbours_in_ipv6_count_as_one(self):
        for i in range(server.REPORTS_AN_HOUR):
            server.limits.count(f'2001:db8::{i + 1}')
        with self.assertRaises(server.Refused):
            server.limits.count('2001:db8::ffff')

    def test_stops_when_there_is_too_much(self):
        keys = [self.report()[1]['report'] for _ in range(server.REPORTS_AN_HOUR)]
        self.assertEqual(self.report()[0], 429)
        self.assertNotIn(b'127.0.0.1', list(server.limits.times))
        server.limits.forget(time.monotonic() + 3601)
        self.assertFalse(server.limits.times)
        big = b'x' * (2 * server.MB)
        self.assertEqual([self.file(k, data=big) for k in keys[:2]], [200, 200])
        self.assertEqual(self.announce(keys[2], len(big)), 507)

    def test_removes_only_old_reports(self):
        self.report()
        (server.FOLDER / 'mine').mkdir()
        old = time.time() + server.KEEP_DAYS * 86400
        server.remove_old(old - 60)
        self.assertEqual(self.stored(), ['report.json'])
        server.remove_old(old + 60)
        self.assertEqual([p.name for p in server.FOLDER.iterdir()], ['mine'])


if __name__ == '__main__':
    unittest.main()
