"""Replay QMP startup messages without launching QEMU."""
from io import BytesIO
import unittest

from boot import Guest


RESUME = b'{"timestamp":{"seconds":1798453228,"microseconds":660263},"event":"RESUME"}\r\n'
GREETING = b'{"QMP":{"version":{},"capabilities":[]}}\r\n'


class GreetingTests(unittest.TestCase):
    def setUp(self):
        self.guest = Guest("yuti.iso")

    def test_greeting_consumes_no_reply(self):
        reply = b'{"return":{}}\r\n'
        for prefix in (b"", RESUME, RESUME * 2):
            with self.subTest(prefix=prefix):
                self.guest.stream = BytesIO(prefix + GREETING + reply)
                self.guest.read_greeting()
                self.assertEqual(self.guest.stream.read(), reply)

    def test_unexpected_reply_is_reported(self):
        self.guest.stream = BytesIO(RESUME + b'{"error":"bad startup"}\n' + GREETING)
        with self.assertRaisesRegex(RuntimeError, "unexpected QMP greeting.*bad startup"):
            self.guest.read_greeting()

    def test_eof_after_event(self):
        self.guest.stream = BytesIO(RESUME)
        with self.assertRaisesRegex(RuntimeError, "EOF before QMP greeting"):
            self.guest.read_greeting()

    def test_event_limit(self):
        self.guest.stream = BytesIO(RESUME * 100)
        with self.assertRaisesRegex(TimeoutError, "too many events.*RESUME"):
            self.guest.read_greeting()


if __name__ == "__main__":
    unittest.main()
