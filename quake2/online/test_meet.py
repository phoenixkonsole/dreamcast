"""python3 -m unittest quake2/online/test_meet.py"""
import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from meet import MARK, Meet, page           # noqa: E402

STATUS = '\\protocol\\1036\\hostname\\<b>Ace</b>\\mapname\\sr1\\maxclients\\8\n3 40 "Ace"\n0 55 "Doc"\n'
SERVER, PLAYER = ("10.0.0.1", 27910), ("10.0.0.2", 40000)


class Test(unittest.TestCase):
    def setUp(self):
        self.sent, self.now = [], 1000.0
        self.meet = Meet(lambda data, to: self.sent.append((data, to)), lambda: self.now)

    def says(self, text, who):
        self.sent.clear()
        self.meet.packet(MARK + text.encode("latin-1"), who)
        return list(self.sent)

    def open(self):
        self.says("heartbeat\n" + STATUS, SERVER)
        self.says("print\n" + STATUS, SERVER)

    def test_list(self):
        self.assertEqual(self.says("heartbeat\n" + STATUS, SERVER), [(MARK + b"status\n", SERVER), (MARK + b"known\n", SERVER)])
        self.assertEqual(self.says("query 1036\n", PLAYER)[0][0], MARK + b"servers ")       # has not answered yet
        self.says("print\n" + STATUS, SERVER)
        self.assertEqual(self.says("query 1036\n", PLAYER), [(MARK + b"servers " + bytes([10, 0, 0, 1]) + struct.pack(">H", 27910), PLAYER)])
        self.assertEqual(self.says("query\n", PLAYER)[0][0], MARK + b"servers ")            # Quake II is another game
        self.says("shutdown\n", SERVER)
        self.assertEqual(self.meet.table(), [])

    def test_punch(self):
        self.assertEqual(self.says("punch 10.0.0.1:27910\n", PLAYER), [])                   # nobody asked to be found there
        self.open()
        self.assertEqual(self.says("punch 10.0.0.1:27910\n", PLAYER), [(MARK + b"punch 10.0.0.2:40000\n", SERVER)])
        self.assertEqual(self.says("punch 10.0.0.1:99999\n", PLAYER), [])

    def test_forget(self):
        self.open()
        self.now += 100
        self.meet.tidy()
        self.assertEqual(len(self.meet.games), 1)
        self.now += 300
        self.meet.tidy()
        self.assertEqual(self.meet.games, {})

    def test_forget_quick(self):
        self.open()
        self.now += 20
        self.says("heartbeat\n" + STATUS, SERVER)
        self.now += 80
        self.meet.tidy()
        self.assertEqual(self.meet.games, {})

    def test_limits(self):
        for port in range(100):
            self.now += 1
            self.says("heartbeat\n" + STATUS, ("10.0.0.3", port + 1))
        self.assertEqual(len(self.meet.games), 16)
        self.sent.clear()
        for _ in range(1000):
            self.meet.packet(MARK + b"query 34\n", PLAYER)
        self.assertLessEqual(len(self.sent), 120)
        for junk in (b"", b"\xff", MARK, MARK + b"punch", MARK + b"heartbeat", MARK + b"print\n\\a", bytes(3000)):
            self.meet.packet(junk, SERVER)

    def test_page(self):
        self.open()
        text = page(self.meet.table())
        self.assertIn("&lt;b&gt;Ace", text)
        self.assertNotIn("<b>Ace", text)
        self.assertIn("2/8", text)


if __name__ == "__main__":
    unittest.main()
