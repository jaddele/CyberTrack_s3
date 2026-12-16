"""Asynchronous text streaming for dialogue."""

import json

import httpx

from deepseek_intent import API_URL, MODEL


async def stream_text(prompt, text, key):
    payload = {
        "model": MODEL,
        "messages": [{"role": "system", "content": prompt},
                     {"role": "user", "content": text}],
        "thinking": {"type": "disabled"},
        "stream": True,
        "temperature": 0,
        "max_tokens": 160,
    }
    headers = {"Authorization": "Bearer " + key, "Accept": "text/event-stream"}
    async with httpx.AsyncClient(timeout=15, follow_redirects=False) as client:
        async with client.stream("POST", API_URL, json=payload, headers=headers) as response:
            response.raise_for_status()
            if not response.headers.get("content-type", "").startswith("text/event-stream"):
                raise ValueError("Expected an event stream")
            finished = False
            size = 0
            async for line in response.aiter_lines():
                size += len(line)
                if size > 65536:
                    raise ValueError("Oversized event stream")
                if not line.startswith("data:"):
                    continue
                data = line[5:].strip()
                if data == "[DONE]":
                    if finished:
                        return
                    break
                event = json.loads(data)
                if event.get("error"):
                    raise ValueError("Model stream error")
                if not event.get("choices"):
                    continue
                choice = event["choices"][0]
                value = choice.get("delta", {}).get("content")
                if value:
                    if finished or not isinstance(value, str):
                        raise ValueError("Invalid content delta")
                    yield value
                reason = choice.get("finish_reason")
                if reason:
                    if reason != "stop":
                        raise ValueError("Incomplete answer")
                    finished = True
            raise ValueError("Missing successful stream termination")
