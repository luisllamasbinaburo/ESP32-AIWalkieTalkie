"""Local CLI double: no model, credentials or external command execution."""
import json
import os
from pathlib import Path
import sys

sys.stdin.reconfigure(encoding="utf-8")
sys.stdout.reconfigure(encoding="utf-8")

args = sys.argv[1:]
prompt = sys.stdin.read()
with Path(os.environ["FAKE_AGENT_LOG"]).open("a", encoding="utf-8") as output:
    output.write(json.dumps({"args": args, "prompt": prompt, "cwd": os.getcwd()}, ensure_ascii=False) + "\n")
if os.environ.get("FAKE_AGENT_FAIL") == "true":
    print("simulated CLI error", file=sys.stderr)
    raise SystemExit(7)
session = "7fc45f39-96f6-4203-9491-e340ce7855ab"
if "exec" in args:
    if "resume" not in args:
        print(json.dumps({"type": "thread.started", "thread_id": session}))
    print(json.dumps({"type": "item.completed", "item": {"type": "agent_message", "text": "Simulated Codex: session and input checked."}}, ensure_ascii=False))
    print(json.dumps({"type": "turn.completed"}))
else:
    print(json.dumps({"result": "Simulated Claude: session and input checked.", "session_id": session, "is_error": False}, ensure_ascii=False))
