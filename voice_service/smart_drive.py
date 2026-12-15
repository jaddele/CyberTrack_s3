"""M08: a model may approve one bounded request, never write to a motor."""

import asyncio
from collections import deque
import logging
import re
import time
import unicodedata

from deepseek_intent import analyze, analyze_examples


LOG = logging.getLogger("cybertrack.smart")
BUDGET = 2.0  # Leave 500 ms of the board's 2.5 s deadline for transport.
STOP_WINDOW_STEP = 5  # 100 ms at 20 ms per PCM frame
STOP_ALIGNMENT_PAD = bytes(6400)  # 200 ms at 16 kHz, 16-bit mono
EXAMPLES = (
    "小车往前挪一点", "小车往后退一点", "小车往左转一下", "小车往右转一下",
    "小车请往前走两秒", "小车向后挪一下", "小车往左拐一下", "小车往右拐一下",
)
_SCRIPT = str.maketrans("車請進後轉兩馬趕緊動點幫", "车请进后转两马赶紧动点帮")
_STOP = re.compile(r"(?:小车,?)?(?:请)?(?:马上|立即|赶紧|快)?(?:停车|停下|停下来|急停|停|停止|别动|别动了)")
_REQUEST = re.compile(
    r"小车,?(?:麻烦你|麻烦|请你|请|帮我|给我)?(?:稍微)?"
    r"(?P<move>(?:往|向|朝)?(?:前进|前走|前挪|前移|后退|后走|后挪|后移|左转|右转|左拐|右拐))"
    r"(?:(?:一|1)?(?:点儿?|下)|(?P<seconds>[一二两三123])秒(?:钟)?)?(?:吧)?"
)
_SECONDS = {"一": 1, "二": 2, "两": 2, "三": 3, "1": 1, "2": 2, "3": 3}


def _normalize(text):
    return "".join(unicodedata.normalize("NFKC", text).translate(_SCRIPT).split()).rstrip("。！!.")


def quick_stop(text):
    return bool(_STOP.fullmatch(_normalize(text)))


class StopMonitor:
    """While driving, listen for a stop even when normal VAD misses a short word."""

    def __init__(self, recognize):
        self.recognize = recognize
        self.frames = deque(maxlen=60)  # latest 1.2 s
        self.changed = asyncio.Event()
        self.until = 0
        self.generation = 0
        self.step = 0

    def arm(self, duration_ms):
        self.generation += 1
        self.frames.clear()
        self.changed.clear()
        self.step = 0
        self.until = time.monotonic() + duration_ms / 1000

    def feed(self, frame, stamp):
        if stamp is None or time.monotonic() >= self.until:
            return
        self.frames.append((frame, stamp))
        self.step += 1
        if self.step % STOP_WINDOW_STEP == 0 and len(self.frames) >= 20:
            self.changed.set()

    def should_stop(self, generation, text):
        if generation != self.generation or time.monotonic() >= self.until:
            return False
        # A false stop is preferable to continuing. No direction can originate here.
        phrase = _normalize(text)
        if "停" not in phrase and "别动" not in phrase:
            return False
        self.arm(0)
        return True

    async def run(self, stop):
        from streaming import filter_pcm
        while True:
            await self.changed.wait()
            self.changed.clear()
            if not self.frames:
                continue
            generation = self.generation
            start, end = self.frames[0][1], self.frames[-1][1]
            pcm = filter_pcm(b"".join(raw for raw, _ in self.frames))
            # Alternate chunk alignment so a short syllable can survive
            # a model boundary. This padding never changes the car timestamps.
            if self.step // STOP_WINDOW_STEP % 2:
                pcm = STOP_ALIGNMENT_PAD + pcm
            text = await asyncio.to_thread(self.recognize, pcm)
            if self.should_stop(generation, text):
                await stop(start, end)


def candidate(text):
    """Only allow an unambiguous direction and duration present in the input."""
    if len(text) > 40:
        return None
    match = _REQUEST.fullmatch(_normalize(text))
    if match is None:
        return None
    direction = match["move"][-2]
    return "FBLR"["前后左右".index(direction)], 1000 * _SECONDS.get(match["seconds"], 1)


class DeepSeekDrive:
    """Cache verified meanings only. A new utterance always needs new car timestamps."""

    def __init__(self, key):
        self.key = key
        self.verified = {}
        self.pending = None

    async def warm_up(self):
        try:
            results = await asyncio.to_thread(analyze_examples, EXAMPLES, self.key)
            for text, result in zip(EXAMPLES, results):
                if result == candidate(text):
                    self.verified[text] = result
            LOG.info("DeepSeek examples verified: %d/%d",
                     sum(text in self.verified for text in EXAMPLES), len(EXAMPLES))
        except Exception as error:
            LOG.warning("DeepSeek preflight unavailable (%s)", type(error).__name__)

    async def ask(self, text):
        return await asyncio.to_thread(analyze, text, self.key)

    async def _lookup(self, phrase, expected):
        try:
            result = await self.ask(phrase)
        except Exception as error:
            LOG.warning("DeepSeek unavailable (%s)", type(error).__name__)
            return None
        if result != expected:
            return None
        # No callbacks into the car. A late result only helps on a fresh repeat.
        if len(self.verified) < 32:
            self.verified[phrase] = result
        return result

    async def decide(self, text, started):
        expected = candidate(text)
        if expected is None:
            return None, "rejected"
        phrase = _normalize(text)
        remaining = BUDGET - (asyncio.get_running_loop().time() - started)
        if remaining <= 0:
            return None, "timeout"
        if phrase in self.verified:
            return self.verified[phrase], "verified"
        if self.pending and not self.pending.done():
            return None, "busy"
        self.pending = asyncio.create_task(self._lookup(phrase, expected))
        try:
            result = await asyncio.wait_for(asyncio.shield(self.pending), remaining)
        except TimeoutError:
            return None, "timeout"
        return result, "live" if result else "rejected"
