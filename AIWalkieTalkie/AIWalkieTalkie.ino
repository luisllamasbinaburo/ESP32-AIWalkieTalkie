/*
 * AI Walkie-Talkie for M5Stack (M5StickC Plus, Core2)
 *
 * Hold A, speak and release. The microphone streams over WiFi to a bridge on your PC, which
 * transcribes it and asks OpenAI, Codex or Claude Code. The answer appears on the screen and is
 * spoken on the PC, or on the device when it has a speaker.
 *
 * Copyright (c) 2026 Luis Llamas (www.luisllamas.es)
 * Licensed under the MIT License
 */

#include <M5Unified.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <atomic>

#include "Config.h"
#include "WalkieView.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Copy secrets.example.h as secrets.h and fill in your WiFi, the IP of your PC and the token"
#endif

// ---------------------------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------------------------

struct AudioBlock { int16_t samples[cfg::BLOCK_SAMPLES]; };

static M5Canvas canvas(&M5.Display);
static WalkieView view;
static WalkieStatus status;

static Phase phase = Phase::Connecting;
static uint32_t phaseStart = 0;
static uint32_t lastFrame = 0;
static bool waitRelease = true; // A must be released before it starts another turn
static bool holdDone = false;   // B was held long enough: ignore its release
static bool voiceOnDevice = false;
static bool isStick = false;

static WiFiClient turn; // the open POST /api/turn while recording and thinking

// Microphone: two buffers that M5Unified fills in turn; full blocks go to a queue for the loop
static int16_t micBuffers[2][cfg::BLOCK_SAMPLES];
static QueueHandle_t audioQueue;
static std::atomic<bool> keepRecording{false}, captureFailed{false};
static std::atomic<uint16_t> blocksRequested{0}, blocksDone{0};
static std::atomic<uint8_t> micLevel{0};

// Answer audio: three buffers, because the speaker task may still hold the two queued ones
static int16_t speakerBuffers[3][1024];

// Written by the health task, read by the loop
static std::atomic<bool> bridgeOnline{false};
static std::atomic<uint8_t> bridgeProvider{uint8_t(Provider::Unknown)};
static std::atomic<bool> healthEnabled{false};

// ---------------------------------------------------------------------------------------------
// Screen
// ---------------------------------------------------------------------------------------------

static void setPhase(Phase p)
{
	phase = p;
	phaseStart = millis();
	status.holdProgress = 0;
	healthEnabled = p == Phase::Ready || p == Phase::Answer || p == Phase::Error;
}

static void render()
{
	status.phase = phase;
	status.wifi = WiFi.status() == WL_CONNECTED;
	status.bridge = bridgeOnline;
	status.provider = Provider(bridgeProvider.load());
	static uint32_t lastBattery = 0;
	if (lastBattery == 0 || millis() - lastBattery > 5000)
	{
		status.battery = M5.Power.getBatteryLevel();
		lastBattery = millis();
	}
	status.voiceOnDevice = voiceOnDevice;
	status.now = millis();
	status.elapsed = status.now - phaseStart;
	view.draw(canvas, status);
	canvas.pushSprite(0, 0);
	lastFrame = status.now;
}

static void showError(const char* title, const char* body)
{
	view.setNotice(title, body);
	setPhase(Phase::Error);
	render();
}

static void setLed(bool on)
{
	if (isStick) digitalWrite(cfg::STICK_LED_PIN, on ? LOW : HIGH);
}

// A short tone, like a walkie-talkie. Leaves the speaker on: beginTurn() turns it off for the microphone.
static void beep(uint16_t freq, uint32_t ms)
{
	if (!cfg::BEEPS || !M5.Speaker.isEnabled()) return;
	if (!M5.Speaker.isRunning()) M5.Speaker.begin();
	M5.Speaker.setVolume(cfg::BEEP_VOLUME);
	M5.Speaker.tone(freq, ms);
}

// ---------------------------------------------------------------------------------------------
// Microphone
// ---------------------------------------------------------------------------------------------

// 0..100 from the loudest sample of a block, on a log scale (-60 dBFS .. 0 dBFS)
static uint8_t levelOf(const int16_t* samples, size_t count)
{
	int32_t peak = 1;
	for (size_t i = 0; i < count; i++) peak = std::max<int32_t>(peak, abs(samples[i]));
	const float db = 20.0f * log10f(peak / 32768.0f);
	return uint8_t(constrain((db + 60.0f) * 100.0f / 60.0f, 0.0f, 100.0f));
}

// Called by the M5Unified capture task each time a buffer is full. It copies the block to the queue
// and gives the same buffer back to the microphone, so the recording has no gaps.
static void onMicBlock(void*, void* data, size_t length)
{
	auto* samples = static_cast<int16_t*>(data);
	micLevel = levelOf(samples, length);
	// Never drop speech silently: if the network falls behind and the queue is full, the turn fails
	if (xQueueSend(audioQueue, samples, 0) != pdTRUE) captureFailed = true;
	else if (keepRecording && !captureFailed && blocksRequested < cfg::MAX_BLOCKS)
	{
		blocksRequested++;
		if (!M5.Mic.record(samples, cfg::BLOCK_SAMPLES))
		{
			blocksRequested--;
			captureFailed = true;
		}
	}
	blocksDone++; // last, so the loop never sees done == requested while a block is being renewed
}

static bool captureFinished()
{
	return blocksDone.load() == blocksRequested.load();
}

static void stopMic()
{
	keepRecording = false;
	M5.Mic.end(); // drops the pending buffers: no more callbacks after this
	setLed(false);
}

// ---------------------------------------------------------------------------------------------
// Network
// ---------------------------------------------------------------------------------------------

static bool sendAll(const uint8_t* data, size_t count)
{
	const uint32_t start = millis();
	while (count && turn.connected())
	{
		const size_t n = turn.write(data, count);
		data += n;
		count -= n;
		if (millis() - start > 3000) return false;
		if (!n) delay(1);
	}
	return count == 0;
}

static bool sendText(const String& text) { return sendAll((const uint8_t*)text.c_str(), text.length()); }

// One HTTP chunk per audio block
static bool sendBlock(const AudioBlock& block)
{
	char size[12];
	snprintf(size, sizeof(size), "%x\r\n", unsigned(sizeof(block.samples)));
	return sendText(size) && sendAll((const uint8_t*)block.samples, sizeof(block.samples)) && sendText("\r\n");
}

static String baseUrl() { return "http://" + String(PC_HOST) + ":" + String(PC_PORT); }

static const char* errorFor(int status)
{
	switch (status)
	{
	case 400: return "Hold A for at least a quarter of a second while you speak.";
	case 401: return "DEVICE_TOKEN in secrets.h does not match WALKIE_TOKEN on the PC.";
	case 409: return "The PC is still busy with the previous turn. Wait a moment and try again.";
	case 413: return "The recording is longer than 20 seconds.";
	case 422: return "No voice detected. Speak closer to the microphone.";
	case 502: return "The AI or the Windows voice failed. Look at the bridge console on the PC.";
	case 504: return "The AI took too long. Check the PC before you repeat an order.";
	default: return "Unexpected answer from the bridge. Look at its console on the PC.";
	}
}

// Checks GET /health every few seconds while idle, so the screen shows if the PC bridge is up and
// which AI it uses. It runs in its own task because a PC that is off makes the connection wait.
static void healthTask(void*)
{
	for (;;)
	{
		if (healthEnabled && WiFi.status() == WL_CONNECTED)
		{
			WiFiClient client;
			HTTPClient http;
			http.setConnectTimeout(1500);
			http.setTimeout(1500);
			bool online = false;
			Provider provider = Provider::Unknown;
			if (http.begin(client, baseUrl() + "/health"))
			{
				if (http.GET() == 200)
				{
					online = true;
					const String body = http.getString();
					if (body.indexOf("\"demo\"") >= 0) provider = Provider::Demo;
					else if (body.indexOf("\"claude\"") >= 0) provider = Provider::ClaudeCode;
					else if (body.indexOf("\"codex\"") >= 0) provider = Provider::Codex;
					else if (body.indexOf("\"openai\"") >= 0) provider = Provider::OpenAI;
				}
				http.end();
			}
			bridgeOnline = online;
			if (online) bridgeProvider = uint8_t(provider);
		}
		// Look again soon while the bridge is not found, so the screen turns green as soon as it starts
		vTaskDelay(pdMS_TO_TICKS(bridgeOnline ? cfg::HEALTH_PERIOD_MS : 1000));
	}
}

// ---------------------------------------------------------------------------------------------
// A turn: record -> stream -> wait -> show (and speak)
// ---------------------------------------------------------------------------------------------

static void beginTurn()
{
	if (WiFi.status() != WL_CONNECTED) { showError("No WiFi", "Check the 2.4 GHz network in secrets.h."); return; }

	beep(1800, 40);
	const uint32_t beepStart = millis();
	turn.stop();
	if (!turn.connect(PC_HOST, PC_PORT, cfg::CONNECT_TIMEOUT_MS))
	{
		bridgeOnline = false;
		showError("No PC", "Start the bridge on the PC and check PC_HOST, the port and the firewall.");
		return;
	}
	turn.setNoDelay(true);

	// The speaker and the microphone share the I2S bus: let the beep finish, then free it
	while (M5.Speaker.isPlaying() && millis() - beepStart < 100) delay(1);
	M5.Speaker.end();
	if (!M5.Mic.begin())
	{
		turn.stop();
		showError("Mic error", "The microphone could not start.");
		return;
	}

	const String headers = String("POST /api/turn HTTP/1.1\r\nHost: ") + PC_HOST + ":" + PC_PORT +
		"\r\nContent-Type: application/octet-stream\r\nTransfer-Encoding: chunked\r\nConnection: close" +
		"\r\nX-Device-Token: " + DEVICE_TOKEN + "\r\nX-Audio-Output: " + (voiceOnDevice ? "device" : "pc") + "\r\n\r\n";
	if (!sendText(headers))
	{
		M5.Mic.end();
		turn.stop();
		showError("No PC", "The bridge closed the connection.");
		return;
	}

	xQueueReset(audioQueue);
	captureFailed = false;
	keepRecording = true;
	blocksDone = 0;
	blocksRequested = 2;
	for (auto& buffer : micBuffers)
		if (!M5.Mic.record(buffer, cfg::BLOCK_SAMPLES, cfg::MIC_RATE)) captureFailed = true;

	view.clearLevels();
	setLed(true);
	setPhase(Phase::Recording);
	render();
}

static void cancelTurn(const char* title, const char* body)
{
	stopMic();
	turn.stop();
	M5.Speaker.stop();
	showError(title, body);
}

static bool readLine(String& line)
{
	line = "";
	const uint32_t start = millis();
	while (millis() - start < 4000)
	{
		if (turn.available())
		{
			const char c = turn.read();
			if (c == '\n')
			{
				if (line.endsWith("\r")) line.remove(line.length() - 1);
				return true;
			}
			if (line.length() >= 512) return false;
			line += c;
		}
		else if (!turn.connected()) return false;
		else delay(1);
	}
	return false;
}

static bool readBody(String& body, size_t size)
{
	body = "";
	body.reserve(size);
	const uint32_t start = millis();
	while (body.length() < size && millis() - start < 5000)
	{
		if (turn.available()) body += char(turn.read());
		else if (!turn.connected()) return false;
		else delay(1);
	}
	return body.length() == size;
}

// Streams the answer audio from GET /api/audio/{id} to the speaker, without keeping it all in RAM
static bool playAnswer(const String& path, size_t bytes)
{
	if (!path.startsWith("/api/audio/") || bytes == 0 || bytes > cfg::MAX_ANSWER_AUDIO || (bytes & 1)) return false;

	WiFiClient client;
	HTTPClient http;
	http.setTimeout(10000);
	if (!http.begin(client, baseUrl() + path)) return false;
	http.addHeader("X-Device-Token", DEVICE_TOKEN);
	if (http.GET() != 200 || http.getSize() != int(bytes)) { http.end(); return false; }
	if (!M5.Speaker.isRunning() && !M5.Speaker.begin()) { http.end(); return false; }
	M5.Speaker.setVolume(cfg::SPEAKER_VOLUME);

	WiFiClient* stream = http.getStreamPtr();
	size_t remaining = bytes, index = 0;
	bool ok = true;
	while (remaining && ok)
	{
		M5.update();
		if (M5.BtnB.wasPressed()) { ok = false; break; }
		if (millis() - lastFrame >= cfg::FRAME_MS) render();
		if (M5.Speaker.isPlaying(0) >= 2) { delay(1); continue; }

		const size_t count = std::min(remaining, sizeof(speakerBuffers[0]));
		size_t received = 0;
		const uint32_t start = millis();
		while (received < count && millis() - start < 10000)
		{
			const int available = stream->available();
			if (available > 0)
			{
				const int n = stream->read((uint8_t*)speakerBuffers[index] + received, std::min(size_t(available), count - received));
				if (n > 0) received += n;
			}
			else if (!stream->connected()) break;
			else delay(1);
		}
		if (received != count || !M5.Speaker.playRaw(speakerBuffers[index], count / 2, cfg::SPEAKER_RATE, false, 1, 0))
		{
			ok = false;
			break;
		}
		remaining -= count;
		index = (index + 1) % 3;
	}
	while (ok && M5.Speaker.isPlaying())
	{
		M5.update();
		if (M5.BtnB.wasPressed()) ok = false;
		if (millis() - lastFrame >= cfg::FRAME_MS) render();
		delay(1);
	}
	M5.Speaker.stop();
	http.end();
	return ok;
}

static void receiveAnswer()
{
	String line;
	if (!readLine(line) || !line.startsWith("HTTP/1.")) { cancelTurn("Bad answer", "The bridge sent something that is not HTTP."); return; }
	const int code = line.substring(9, 12).toInt();

	size_t length = 0, headerBytes = 0;
	bool json = false;
	for (;;)
	{
		if (!readLine(line)) { cancelTurn("Bad answer", "The HTTP headers were cut."); return; }
		headerBytes += line.length();
		if (headerBytes > 4096) { cancelTurn("Bad answer", "The HTTP headers are too long."); return; }
		if (line.length() == 0) break;
		line.toLowerCase();
		if (line.startsWith("content-length:")) length = line.substring(15).toInt();
		if (line.startsWith("content-type:") && line.indexOf("application/json") >= 0) json = true;
	}
	if (code != 200)
	{
		char title[16];
		snprintf(title, sizeof(title), "Error %d", code);
		cancelTurn(title, errorFor(code));
		return;
	}
	if (!json || length == 0 || length > 8192) { cancelTurn("Bad answer", "The bridge did not send the expected JSON."); return; }

	bridgeOnline = true;
	String body;
	if (!readBody(body, length)) { cancelTurn("Bad answer", "The answer was cut."); return; }
	turn.stop();

#if ARDUINOJSON_VERSION_MAJOR >= 7
	JsonDocument doc;
#else
	DynamicJsonDocument doc(12288);
#endif
	if (deserializeJson(doc, body) || !doc["reply"].is<const char*>()) { cancelTurn("Bad answer", "The JSON of the answer is not valid."); return; }

	view.setConversation(doc["transcript"] | "", doc["reply"] | "");
	if (!voiceOnDevice)
	{
		beep(1200, 60);
		setPhase(Phase::Answer);
		render();
		return;
	}

	setPhase(Phase::Speaking);
	render();
	const bool played = playAnswer(doc["audio_path"] | "", doc["audio_bytes"] | 0);
	setPhase(Phase::Answer);
	if (!played) Serial.println("Answer audio stopped or failed");
	render();
}

static void resetConversation()
{
	WiFiClient client;
	HTTPClient http;
	http.setTimeout(3000);
	int code = -1;
	if (http.begin(client, baseUrl() + "/api/conversation"))
	{
		http.addHeader("X-Device-Token", DEVICE_TOKEN);
		code = http.sendRequest("DELETE");
		http.end();
	}
	if (code != 204)
	{
		showError("Not cleared", code < 0 ? "The PC bridge is not reachable." : errorFor(code));
		return;
	}
	view.clearConversation();
	beep(900, 80);
	setPhase(Phase::Ready);
	render();
}

// ---------------------------------------------------------------------------------------------
// Loop of each phase
// ---------------------------------------------------------------------------------------------

static void loopRecording()
{
	// An error (bad token, busy PC) can come back before you finish speaking
	if (turn.available())
	{
		stopMic();
		setPhase(Phase::Thinking);
		receiveAnswer();
		return;
	}
	if (captureFailed) { cancelTurn("Audio lost", "The WiFi could not keep up. Move closer to the router and try again."); return; }
	if (!M5.BtnA.isPressed()) keepRecording = false;

	AudioBlock block;
	while (xQueueReceive(audioQueue, &block, 0) == pdTRUE)
	{
		if (!sendBlock(block)) { cancelTurn("No PC", "The connection with the PC was lost."); return; }
		view.pushLevel(micLevel);
	}

	if (captureFinished() && uxQueueMessagesWaiting(audioQueue) == 0)
	{
		stopMic();
		if (!sendText("0\r\n\r\n")) { cancelTurn("No PC", "The connection with the PC was lost."); return; }
		beep(1200, 80); // "over"
		waitRelease = true; // at the 20 s limit A may still be held
		setPhase(Phase::Thinking);
		render();
	}
}

static void loopThinking()
{
	if (turn.available()) receiveAnswer();
	else if (!turn.connected()) cancelTurn("No answer", "The PC closed the connection. Look at the bridge console.");
	else if (millis() - phaseStart > cfg::ANSWER_TIMEOUT_MS) cancelTurn("Timeout", "No answer from the PC. Check it before you repeat an order.");
}

static void loopIdle()
{
	if (!M5.BtnA.isPressed()) waitRelease = false;
	if (!waitRelease && M5.BtnA.wasPressed())
	{
		waitRelease = true;
		beginTurn();
		return;
	}

	const uint32_t held = M5.BtnB.isPressed() && !holdDone ? M5.BtnB.getUpdateMsec() - M5.BtnB.lastChange() : 0;
	status.holdProgress = float(held) / cfg::HOLD_RESET_MS;
	if (held >= cfg::HOLD_RESET_MS)
	{
		holdDone = true;
		status.holdProgress = 0;
		resetConversation();
		return;
	}
	if (M5.BtnB.wasReleased())
	{
		if (!holdDone)
		{
			if (phase == Phase::Error) setPhase(view.hasConversation() ? Phase::Answer : Phase::Ready);
			else if (phase == Phase::Answer) view.nextPage();
		}
		holdDone = false;
		render();
	}
}

// ---------------------------------------------------------------------------------------------

void setup()
{
	auto config = M5.config();
	config.serial_baudrate = 115200;
	config.internal_imu = false;
	config.internal_mic = true;
	config.internal_spk = true;
	config.external_speaker.hat_spk2 = USE_HAT_SPK2;
	M5.begin(config);

	const auto board = M5.getBoard();
	isStick = board == m5::board_t::board_M5StickC || board == m5::board_t::board_M5StickCPlus ||
		board == m5::board_t::board_M5StickCPlus2;
	if (isStick)
	{
		pinMode(cfg::STICK_LED_PIN, OUTPUT);
		setLed(false);
	}

	// On the Stick the built-in "speaker" is a buzzer: good for beeps, not for a voice
	const bool hasVoiceSpeaker = M5.Speaker.isEnabled() && (!isStick || USE_HAT_SPK2);
	voiceOnDevice = AUDIO_OUTPUT == AUDIO_OUTPUT_DEVICE || (AUDIO_OUTPUT == AUDIO_OUTPUT_AUTO && hasVoiceSpeaker);

	if (M5.Display.width() < M5.Display.height()) M5.Display.setRotation(1);
	M5.Display.setBrightness(cfg::BRIGHTNESS);

	// Full-screen canvas: 16-bit if there is memory (PSRAM on the Core2), else 8-bit
	canvas.setPsram(true);
	canvas.setColorDepth(16);
	if (!canvas.createSprite(M5.Display.width(), M5.Display.height()))
	{
		canvas.setColorDepth(8);
		canvas.createSprite(M5.Display.width(), M5.Display.height());
	}
	// The built-in 6x8 font with its code page 437 glyphs (accents, ñ, ¿, ¡). TextLayout converts the UTF-8.
	canvas.setFont(&fonts::Font0);
	canvas.setAttribute(lgfx::utf8_switch, false);
	canvas.cp437(true);
	view.begin(canvas.width(), canvas.height(), board == m5::board_t::board_M5StackCore2);

	if (!M5.Mic.isEnabled())
	{
		showError("No microphone", "This board has no microphone that M5Unified can use.");
		while (true) delay(1000);
	}
	auto mic = M5.Mic.config();
	mic.sample_rate = cfg::MIC_RATE;
	mic.magnification = cfg::MIC_GAIN;
	mic.noise_filter_level = 0;
	M5.Mic.config(mic);
	M5.Mic.setBufferReleaseCallback(nullptr, onMicBlock);

	audioQueue = xQueueCreate(cfg::QUEUE_BLOCKS, sizeof(AudioBlock));
	if (!audioQueue || xTaskCreate(healthTask, "health", 6144, nullptr, 1, nullptr) != pdPASS)
	{
		showError("Out of memory", "Could not create the audio queue.");
		while (true) delay(1000);
	}

	WiFi.mode(WIFI_STA);
	WiFi.setAutoReconnect(true);
	WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
	setPhase(Phase::Connecting);
	render();
}

void loop()
{
	M5.update();
	const bool wifi = WiFi.status() == WL_CONNECTED;

	if ((phase == Phase::Recording || phase == Phase::Thinking) && M5.BtnB.wasPressed())
	{
		cancelTurn("Cancelled", "If the PC had started an action, it may have run anyway.");
		holdDone = true; // this press is not a page turn
		return;
	}

	switch (phase)
	{
	case Phase::Connecting:
		if (wifi) setPhase(view.hasConversation() ? Phase::Answer : Phase::Ready);
		break;
	case Phase::Recording:
		loopRecording();
		break;
	case Phase::Thinking:
		loopThinking();
		break;
	default: // Ready, Answer, Error
		if (!wifi) setPhase(Phase::Connecting);
		else loopIdle();
		break;
	}

	if (millis() - lastFrame >= cfg::FRAME_MS) render();
	delay(1);
}
