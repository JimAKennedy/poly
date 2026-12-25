"""Unit tests for the transport driver's second pass (no MIDI, no Cubase)."""

import contextlib
import io
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "driver"))

import play_scenario as p  # noqa: E402 - path set up above


class SecondPassTest(unittest.TestCase):
    def test_there_is_none_unless_asked_for(self):
        self.assertIsNone(p.second_pass(p.parse_args([])))

    def test_a_replay_plays_the_whole_passage_from_the_left_locator(self):
        args = p.parse_args(["--bars", "4", "--tempo", "120", "--replay-pass"])
        self.assertEqual(p.second_pass(args), (p.CC_LOCATE, 8.0, "left"))

    def test_from_the_right_locator_it_plays_the_bars_given(self):
        args = p.parse_args(["--bars", "10", "--tempo", "120", "--then-from-right", "2"])
        self.assertEqual(p.second_pass(args), (p.CC_LOCATE_RIGHT, 4.0, "right"))

    def test_there_is_one_jump(self):
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            p.parse_args(["--replay-pass", "--then-from-right", "2"])


if __name__ == "__main__":
    unittest.main()
