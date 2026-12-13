"""Only complete, bounded Mandarin commands become motion requests."""

import re
import unicodedata


_DIRECTIONS = {
    "前进": "F", "向前走": "F", "往前走": "F",
    "后退": "B", "向后走": "B", "往后退": "B",
    "左转": "L", "向左转": "L", "右转": "R", "向右转": "R",
}
_SECONDS = {"一": 1, "1": 1, "两": 2, "二": 2, "2": 2, "三": 3, "3": 3}
_SCRIPT = str.maketrans("車進後轉兩", "车进后转两")
_COMMAND = re.compile(r"小车,?(%s)(?:([一二两三123])秒)?" % "|".join(_DIRECTIONS))
_STOP = re.compile(r"(?:小车,?)?(?:立即|马上)?(?:停|停车|停止|停下|停下来|急停)")


def parse_drive(text):
    phrase = "".join(unicodedata.normalize("NFKC", text).translate(_SCRIPT).split())
    phrase = phrase.rstrip("。.!")
    if _STOP.fullmatch(phrase):
        return {"action": "S", "ms": 0}
    match = _COMMAND.fullmatch(phrase)
    if not match:
        return None
    direction, seconds = match.groups()
    return {"action": _DIRECTIONS[direction], "ms": _SECONDS.get(seconds, 1) * 1000}
