"""Exercise the published worker with no system Python or user packages on its search path."""
import json
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

capture = Path(sys.argv[1]).resolve(strict=True) / "Capture"
worker = capture / "Runtime" / "python.exe"
script = capture / "recognize.py"
image = Path(__file__).with_name("ocr-table.png").read_bytes()
expected = [["跳跃", "Space"], ["射击", "鼠标左键"], ["交互", "E"], ["换弹", "R"]]
with TemporaryDirectory(prefix="FreeInput 测试 ") as cwd:
    env = dict(os.environ, PATH=str(Path(os.environ["SystemRoot"]) / "System32"),
               PYTHONHOME=cwd, PYTHONPATH=cwd)
    result = subprocess.run([worker, "-I", "-B", "-S", script], input=image, stdout=subprocess.PIPE,
                            env=env, cwd=cwd, timeout=50, check=True)
    actual = [[cell["text"] for cell in line] for line in json.loads(result.stdout)]
    if actual != expected:
        raise SystemExit("Unexpected OCR results: " + ascii(actual))
print("PASS: packaged offline OCR, four action and keyboard/mouse pairs")
