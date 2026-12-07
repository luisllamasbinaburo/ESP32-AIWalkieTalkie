"""Real HTTP bridge + streamed device + fake OpenAI/CLIs. No API billing or sound.

Windows also exercises real SAPI synthesis and the WAV/PCM conversion.
Only Python's standard library and the built .NET service are required.
"""
import http.client
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import math
import os
from pathlib import Path
import socket
import struct
import subprocess
import tempfile
import threading
import time

ROOT = Path(__file__).resolve().parents[1]
DLL = ROOT / "pc/WalkieBridge/bin/Release/net10.0/WalkieBridge.dll"
TOKEN = "integration-token-1234567890"
SIGNAL = struct.pack("<8000h", *(int(2400 * math.sin(i * .15)) for i in range(8000)))
TRANSCRIPT = 'Hola, revisa café. Texto literal: $(echo NO) & "prueba"'
CHECKS = 0


def check(condition, name):
    global CHECKS
    assert condition, name
    CHECKS += 1
    print("PASS", name, flush=True)


def free_port():
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


class Bridge:
    def __init__(self, **env):
        self.port = free_port()
        self.env = dict(os.environ, WALKIE_TOKEN=TOKEN, WALKIE_DEMO="true", WALKIE_PLAYBACK="false",
                        WALKIE_PROVIDER="openai", WALKIE_WORKSPACE=str(ROOT),
                        ASPNETCORE_URLS=f"http://127.0.0.1:{self.port}")
        self.env.update(env)
        self.log = tempfile.TemporaryFile(mode="w+b")

    def __enter__(self):
        self.process = subprocess.Popen(["dotnet", str(DLL)], cwd=ROOT, env=self.env,
                                        stdout=self.log, stderr=subprocess.STDOUT)
        try:
            for _ in range(200):
                try:
                    if self.request("GET", "/health")[0] == 200:
                        return self
                except OSError:
                    pass
                if self.process.poll() is not None:
                    break
                time.sleep(.1)
            self.log.seek(0)
            raise RuntimeError("Bridge startup failed:\n" + self.log.read().decode(errors="replace"))
        except BaseException:
            self.__exit__(None, None, None)
            raise

    def __exit__(self, *args):
        self.process.terminate()
        try:
            self.process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()
        if args and args[0]:
            self.log.seek(0)
            print(self.log.read().decode(errors="replace"))
        self.log.close()

    def request(self, method, path, body=b"", token=TOKEN, output="device", content_type="application/octet-stream", chunked=False):
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=40)
        headers = {"X-Device-Token": token, "X-Audio-Output": output, "Content-Type": content_type}
        try:
            if chunked:
                pcm = body
                body = (pcm[i:i + 1280] for i in range(0, len(pcm), 1280))
                headers["Transfer-Encoding"] = "chunked"
            conn.request(method, path, body=body, headers=headers, encode_chunked=chunked)
            response = conn.getresponse()
            return response.status, dict(response.getheaders()), response.read()
        finally:
            conn.close()


class FakeOpenAI(BaseHTTPRequestHandler):
    calls = []

    def log_message(self, *args):
        pass

    def do_POST(self):
        if self.headers.get("Transfer-Encoding", "").lower() == "chunked":
            parts = []
            while True:
                size = int(self.rfile.readline().strip(), 16)
                if size == 0:
                    self.rfile.readline()
                    break
                parts.append(self.rfile.read(size))
                assert self.rfile.read(2) == b"\r\n"
            body = b"".join(parts)
        else:
            body = self.rfile.read(int(self.headers["Content-Length"]))
        self.calls.append((self.path, body, self.headers.get("Authorization")))
        if self.path == "/v1/audio/transcriptions":
            response = {"text": TRANSCRIPT}
        elif self.path == "/v1/responses":
            response = {"output": [{"type": "reasoning", "summary": []},
                                    {"type": "message", "content": [{"type": "output_text", "text": "Respuesta de prueba en español."}]}]}
        else:
            self.send_error(404)
            return
        encoded = json.dumps(response, ensure_ascii=False).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(encoded)))
        self.end_headers()
        self.wfile.write(encoded)


def demo_checks():
    with Bridge() as bridge:
        check(json.loads(bridge.request("GET", "/health")[2])["provider"] == "demo", "HTTP bridge starts offline")
        check(bridge.request("POST", "/api/turn", SIGNAL, token="wrong")[0] == 401, "Authentication on recording")
        check(bridge.request("DELETE", "/api/conversation", token="")[0] == 401, "Authentication on reset")
        check(bridge.request("POST", "/api/turn", SIGNAL, content_type="audio/wav")[0] == 415, "Wrong audio format rejected")
        check(bridge.request("POST", "/api/turn", SIGNAL, output="bad")[0] == 400, "Unknown playback target rejected")
        check(bridge.request("POST", "/api/turn", b"\x00" * 7998)[0] == 400, "Short recording rejected")
        check(bridge.request("POST", "/api/turn", SIGNAL + b"\x00")[0] == 400, "Odd byte count rejected")
        check(bridge.request("POST", "/api/turn", b"\x00" * 16000)[0] == 422, "Silence rejected")
        check(bridge.request("POST", "/api/turn", struct.pack("<8000h", *([2000] * 8000)))[0] == 422, "DC microphone fault rejected")
        check(bridge.request("POST", "/api/turn", b"\x00" * 640002)[0] == 413, "Oversize fixed-length recording rejected")
        check(bridge.request("POST", "/api/turn", b"\x00" * 640002, chunked=True)[0] == 413, "Oversize streamed recording rejected")
        status, headers, body = bridge.request("POST", "/api/turn", SIGNAL, chunked=True)
        answer = json.loads(body)
        check(status == 200 and "two tones" in answer["reply"], "ESP32-style chunked upload returns demo response")
        check(int(headers["Content-Length"]) == len(body), "JSON has explicit length for MCU parser")
        check(headers["Cache-Control"] == "no-store", "Responses are not cached")
        path = answer["audio_path"]
        check(bridge.request("GET", path, token="wrong")[0] == 401, "Audio download requires authentication")
        status, headers, pcm = bridge.request("GET", path)
        check(status == 200 and len(pcm) == answer["audio_bytes"] == 48000, "Streamable PCM reply has declared byte count")
        check(answer["sample_rate"] == 24000 and headers["Content-Type"] == "application/octet-stream", "Reply PCM format matches device playback")
        check(bridge.request("GET", "/api/audio/unknown")[0] == 404, "Unknown audio IDs rejected")
        # A live upload occupies the conversation lock, even before its final chunk.
        with socket.create_connection(("127.0.0.1", bridge.port), timeout=5) as sock:
            request = (f"POST /api/turn HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/octet-stream\r\n"
                       f"X-Device-Token: {TOKEN}\r\nX-Audio-Output: device\r\nTransfer-Encoding: chunked\r\n\r\n4\r\n1234\r\n")
            sock.sendall(request.encode())
            time.sleep(.2)
            check(bridge.request("DELETE", "/api/conversation")[0] == 409, "Cannot reset an active recording")
            check(bridge.request("POST", "/api/turn", SIGNAL)[0] == 409, "Concurrent turns rejected")
        for _ in range(30):
            status = bridge.request("DELETE", "/api/conversation")[0]
            if status == 204:
                break
            time.sleep(.1)
        check(status == 204, "Disconnect releases conversation lock")
        check(bridge.request("GET", path)[0] == 404, "Reset removes retained audio")
        check(bridge.request("POST", "/api/turn", SIGNAL, output="pc")[0] == 200, "PC output mode accepted with playback disabled")


def pipeline_checks():
    if os.name != "nt":
        print("SKIP Windows SAPI and provider pipeline integration (Windows required)")
        return
    server = ThreadingHTTPServer(("127.0.0.1", 0), FakeOpenAI)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    try:
        env = dict(WALKIE_DEMO="false", OPENAI_API_KEY="offline-fake-key",
                   WALKIE_API_BASE=f"http://127.0.0.1:{server.server_port}/v1/")
        with Bridge(**env) as bridge:
            status, _, body = bridge.request("POST", "/api/turn", SIGNAL, chunked=True)
            check(status == 200, "Mock OpenAI + real Windows voice synthesis complete")
            answer = json.loads(body)
            check(answer["transcript"] == TRANSCRIPT, "UTF-8 transcription preserved")
            check(answer["reply"] == "Respuesta de prueba en español.", "Responses API output extracted")
            pcm = bridge.request("GET", answer["audio_path"])[2]
            check(0 < len(pcm) <= 2160000 and len(pcm) % 2 == 0, "Real SAPI WAV converted to valid bounded PCM")
            form = next(b for path, b, _ in FakeOpenAI.calls if path.endswith("transcriptions"))
            check(b"RIFF" in form and b"WAVE" in form and SIGNAL in form, "Uploaded WAV contains original PCM")
            check(b'languages[]' in form and b'gpt-transcribe' in form, "Current transcription API fields")
            chat = json.loads(next(b for path, b, _ in FakeOpenAI.calls if path.endswith("responses")))
            check(chat["input"][-1]["content"] == TRANSCRIPT and chat["store"] is False, "Chat request contains transcript and disables server storage")
            check(all(auth == "Bearer offline-fake-key" for _, _, auth in FakeOpenAI.calls), "Provider requests authenticated")
            check(bridge.request("POST", "/api/turn", SIGNAL)[0] == 200, "Second conversational turn succeeds")
            chat = json.loads([b for path, b, _ in FakeOpenAI.calls if path.endswith("responses")][-1])
            check([m["role"] for m in chat["input"]] == ["developer", "user", "assistant", "user"], "Conversation history is retained")

        with tempfile.TemporaryDirectory(prefix="walkie-tests-") as temp:
            for provider in ("codex", "claude"):
                log = Path(temp) / (provider + ".jsonl")
                config = dict(env, WALKIE_PROVIDER=provider, FAKE_AGENT_LOG=str(log),
                              WALKIE_CODEX_PATH=str(ROOT / "tests/fake_agent.py"),
                              WALKIE_CLAUDE_PATH=str(ROOT / "tests/fake_agent.py"))
                with Bridge(**config) as bridge:
                    for turn in range(2):
                        status, _, body = bridge.request("POST", "/api/turn", SIGNAL)
                        check(status == 200 and "Simulated" in json.loads(body)["reply"], f"{provider}: agent turn {turn + 1} with real voice synthesis")
                    records = [json.loads(line) for line in log.read_text(encoding="utf-8").splitlines()]
                    check(TRANSCRIPT in records[0]["prompt"], f"{provider}: spoken text goes verbatim through stdin")
                    check(all(TRANSCRIPT not in arg for arg in records[0]["args"]), f"{provider}: spoken text is never a command-line expression")
                    resume = "resume" if provider == "codex" else "--resume"
                    check(resume not in records[0]["args"] and resume in records[1]["args"], f"{provider}: exact session resumed")
                    check(records[0]["cwd"] == str(ROOT), f"{provider}: configured workspace used")
                    if provider == "codex":
                        check("read-only" in records[0]["args"], "Codex defaults to read-only sandbox")
                    else:
                        check("--disallowedTools" in records[0]["args"], "Claude defaults to file reads")
                    check(bridge.request("DELETE", "/api/conversation")[0] == 204, f"{provider}: reset succeeds")
                    check(bridge.request("POST", "/api/turn", SIGNAL)[0] == 200, f"{provider}: fresh turn after reset")
                    records = [json.loads(line) for line in log.read_text(encoding="utf-8").splitlines()]
                    check(resume not in records[-1]["args"], f"{provider}: reset starts a fresh session")
                with Bridge(**dict(config, FAKE_AGENT_FAIL="true")) as bridge:
                    check(bridge.request("POST", "/api/turn", SIGNAL)[0] == 502, f"{provider}: CLI failure propagates as HTTP error")
    finally:
        server.shutdown()
        server.server_close()
        thread.join(timeout=5)


def main():
    if not DLL.is_file():
        raise SystemExit("Build first: dotnet build pc/WalkieBridge -c Release")
    demo_checks()
    pipeline_checks()
    print(f"{CHECKS} checks passed. No real AI calls or speaker playback.")


if __name__ == "__main__":
    main()
