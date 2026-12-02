"""Start the two independent local service environments; stop owned children on exit."""
from pathlib import Path
import subprocess
import time
import sys


def main():
    root = Path(__file__).resolve().parents[1]
    commands = []
    for folder, port in (("voice_service", 8765), ("vision_service", 8766)):
        python = root / folder / ".venv/Scripts/python.exe"
        if not python.is_file():
            raise SystemExit(f"Missing {folder} environment. See docs/PCB_UPGRADE.md setup steps.")
        commands.append([str(python), str(root / folder / "service.py"), "--host", "0.0.0.0", "--port", str(port)])
    children = []
    try:
        for command in commands:
            children.append(subprocess.Popen(command, cwd=root, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0)))
        print("Voice :8765 and QR :8766 starting. Ctrl+C stops both. Whisper may load slowly.", flush=True)
        while True:
            for index, child in enumerate(children):
                if child.poll() is not None:
                    raise RuntimeError(f"{('Voice', 'QR')[index]} service exited with {child.returncode}; stopping both.")
            time.sleep(0.5)
    except KeyboardInterrupt:
        pass
    finally:
        for child in children:
            if child.poll() is None: child.terminate()
        for child in children:
            try: child.wait(timeout=5)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait()


if __name__ == "__main__":
    main()
