// PC simulator for the AI Walkie-Talkie.
//
// Builds the real screen code of the sketch (WalkieView.cpp and TextLayout.cpp) against a fake M5GFX
// canvas and plays a scripted conversation: the same phases, timings and text wrapping as the device,
// with a synthetic voice level for the microphone. It writes:
//   demo.gif     a turn on an M5StickC Plus: hold A and talk, thinking, the answer in two pages
//   states.png   four screens of the M5StickC Plus: ready, recording, thinking and an error
//   core2.png    the M5Stack Core2 speaking an answer in Spanish (accents and ñ on the built-in font)
//
// Usage: walkie_sim <output folder>

#include "Arduino.h"
#include "M5Unified.h"
#include "Config.h"
#include "WalkieView.h"

#include "GifWriter.h"
#include <map>
#include <string>
#include <vector>

// ---------------------------------------------------------------- stage: devices drawn around the screens

static constexpr uint16_t KEY = 0x0841; // RGB565 colour used as "transparent" (not used by the sketch)
static constexpr int SCALE = 2;
static constexpr uint32_t FRAME_MS = 50; // 20 fps, like cfg::FRAME_MS

static constexpr uint16_t Rgb(uint8_t r, uint8_t g, uint8_t b) { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }
static constexpr uint16_t STICK_BODY = Rgb(255, 106, 19), STICK_EDGE = Rgb(196, 80, 12);
static constexpr uint16_t CORE_BODY = Rgb(48, 50, 56), CORE_EDGE = Rgb(28, 30, 34);
static constexpr uint16_t BEZEL = Rgb(10, 10, 12), BUTTON = Rgb(42, 42, 48), PRESSED = Rgb(255, 230, 200);
static constexpr uint16_t CAPTION = Rgb(140, 150, 160), HIGHLIGHT = Rgb(0, 220, 200), CAPTION_BG = Rgb(22, 27, 34);

static void Blit(SimGfx& dst, const SimGfx& src, int x, int y)
{
	for (int j = 0; j < src.height(); j++)
		for (int i = 0; i < src.width(); i++) dst.drawPixel(x + i, y + j, src.px[j * src.width() + i]);
}

// M5StickC Plus in landscape seen from the front (just the shape, no logos), button A on the right
static void DrawStick(SimGfx& g, int x, int y, const SimGfx& screen, bool pressA, int& w, int& h)
{
	const int padX = 20, padY = 14, padRight = 62;
	w = padX + screen.width() + padRight;
	h = padY + screen.height() + padY;
	g.fillRoundRect(x, y, w, h, 18, STICK_EDGE);
	g.fillRoundRect(x + 2, y + 2, w - 4, h - 4, 16, STICK_BODY);
	g.fillRoundRect(x + padX - 5, y + padY - 5, screen.width() + 10, screen.height() + 10, 4, BEZEL);
	g.fillRoundRect(x + padX + screen.width() + 23, y + (h - 46) / 2, 18, 46, 6, pressA ? PRESSED : BUTTON);
	Blit(g, screen, x + padX, y + padY);
}

// M5Stack Core2-like box: dark body, screen and three touch button marks
static void DrawCore(SimGfx& g, int x, int y, const SimGfx& screen, int& w, int& h)
{
	const int pad = 16, bottom = 34;
	w = screen.width() + 2 * pad;
	h = screen.height() + pad + bottom;
	g.fillRoundRect(x, y, w, h, 14, CORE_EDGE);
	g.fillRoundRect(x + 2, y + 2, w - 4, h - 4, 12, CORE_BODY);
	g.fillRoundRect(x + pad - 5, y + pad - 5, screen.width() + 10, screen.height() + 10, 4, BEZEL);
	for (int i = 0; i < 3; i++) g.fillCircle(x + pad + screen.width() * (2 * i + 1) / 6, y + pad + screen.height() + bottom / 2, 3, BUTTON);
	Blit(g, screen, x + pad, y + pad);
}

static void Caption(SimGfx& g, const char* text, int x, int y, uint16_t color = CAPTION)
{
	g.setTextSize(1);
	g.setTextColor(color);
	g.setTextDatum(textdatum_t::top_center);
	g.drawString(text, x, y);
}

// ---------------------------------------------------------------- image output

static uint32_t Rgb888(uint16_t c)
{
	uint32_t r = (c >> 11) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31;
	return (r << 16) | (g << 8) | b;
}

static void WriteGif(const std::string& path, const std::vector<std::vector<uint16_t>>& frames, int w, int h, int delayCs)
{
	std::map<uint16_t, int> index = {{KEY, 0}};
	std::vector<uint32_t> palette = {0};
	for (auto& f : frames)
		for (uint16_t c : f)
			if (index.emplace(c, (int)palette.size()).second) palette.push_back(Rgb888(c));
	if (palette.size() > 256) { printf("Too many colours for a GIF: %zu\n", palette.size()); return; }

	GifWriter gif;
	if (!gif.Open(path.c_str(), w, h, SCALE, palette)) { printf("Cannot write %s\n", path.c_str()); return; }
	gif.SetTransparent(0);
	std::vector<uint8_t> idx(size_t(w) * h);
	for (auto& f : frames)
	{
		for (size_t i = 0; i < f.size(); i++) idx[i] = (uint8_t)index[f[i]];
		gif.AddFrame(idx, delayCs);
	}
	gif.Close();
	printf("Wrote %s (%zu frames, %zu colours)\n", path.c_str(), frames.size(), palette.size());
}

static uint32_t Crc32(const uint8_t* data, size_t len, uint32_t crc = 0)
{
	crc = ~crc;
	for (size_t i = 0; i < len; i++)
	{
		crc ^= data[i];
		for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
	}
	return ~crc;
}

// PNG with stored (uncompressed) deflate blocks: no zlib needed. make_images.sh recompresses it.
static void WritePng(const std::string& path, const SimGfx& img)
{
	const int w = img.width() * SCALE, h = img.height() * SCALE;
	std::vector<uint8_t> raw;
	for (int y = 0; y < h; y++)
	{
		raw.push_back(0);
		for (int x = 0; x < w; x++)
		{
			const uint16_t c = img.px[size_t(y / SCALE) * img.width() + x / SCALE];
			const uint32_t rgb = Rgb888(c);
			const bool clear = c == KEY;
			raw.push_back(clear ? 0 : (rgb >> 16) & 255);
			raw.push_back(clear ? 0 : (rgb >> 8) & 255);
			raw.push_back(clear ? 0 : rgb & 255);
			raw.push_back(clear ? 0 : 255);
		}
	}
	std::vector<uint8_t> z = {0x78, 0x01};
	for (size_t pos = 0; pos < raw.size(); pos += 65535)
	{
		size_t n = std::min<size_t>(65535, raw.size() - pos);
		z.push_back(pos + n == raw.size() ? 1 : 0);
		z.push_back(uint8_t(n & 255)); z.push_back(uint8_t(n >> 8));
		z.push_back(uint8_t(~n & 255)); z.push_back(uint8_t((~n >> 8) & 255));
		z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
	}
	uint32_t a = 1, b = 0;
	for (uint8_t v : raw) { a = (a + v) % 65521; b = (b + a) % 65521; }
	const uint32_t adler = (b << 16) | a;
	for (int i = 3; i >= 0; i--) z.push_back((adler >> (i * 8)) & 255);

	FILE* f = fopen(path.c_str(), "wb");
	if (!f) { printf("Cannot write %s\n", path.c_str()); return; }
	auto be32 = [&](uint32_t v) { uint8_t t[4] = {uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)}; fwrite(t, 1, 4, f); };
	auto chunk = [&](const char* type, const std::vector<uint8_t>& data) {
		be32((uint32_t)data.size());
		std::vector<uint8_t> td(type, type + 4);
		td.insert(td.end(), data.begin(), data.end());
		fwrite(td.data(), 1, td.size(), f);
		be32(Crc32(td.data(), td.size()));
	};
	fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
	std::vector<uint8_t> ihdr = {uint8_t(w >> 24), uint8_t(w >> 16), uint8_t(w >> 8), uint8_t(w),
		uint8_t(h >> 24), uint8_t(h >> 16), uint8_t(h >> 8), uint8_t(h), 8, 6, 0, 0, 0};
	chunk("IHDR", ihdr);
	chunk("IDAT", z);
	chunk("IEND", {});
	fclose(f);
	printf("Wrote %s\n", path.c_str());
}

// ---------------------------------------------------------------- the conversation

static const char* QUESTION = "How does the walkie send my voice to the PC?";
static const char* ANSWER =
	"It records 40 ms blocks of 16 kHz audio and streams them over WiFi as a chunked HTTP upload, "
	"so the whole recording never sits in the RAM of the Stick. The bridge joins the blocks, "
	"transcribes them and asks the AI. The answer comes back as JSON with the text and a link "
	"to the voice.";

static const char* QUESTION_ES = "¿Cuántos ficheros tiene este proyecto?";
static const char* ANSWER_ES =
	"Tiene 24 ficheros: el sketch del ESP32 en AIWalkieTalkie, el puente .NET en pc/WalkieBridge, "
	"las pruebas de integración en tests y el simulador que dibuja estas imágenes. "
	"¿Quieres que te explique alguno?";

// Microphone level of one 40 ms block: syllables of speech with short pauses, over room noise
static uint8_t VoiceLevel(uint32_t ms)
{
	const float t = ms / 1000.0f;
	const float word = std::fabs(std::sin(t * 2.6f)) > 0.25f ? 1.0f : 0.0f;      // words and gaps
	const float syllable = 0.55f + 0.45f * std::fabs(std::sin(t * 17.0f + std::sin(t * 5.0f)));
	const float noise = float(random(0, 12));
	return uint8_t(std::min(100.0f, 16 + noise + word * syllable * 66));
}

int main(int argc, char** argv)
{
	std::string out = argc > 1 ? argv[1] : ".";
	if (!out.empty() && out.back() != '/' && out.back() != '\\') out += '/';
	randomSeed(7);

	M5Canvas stickScreen, coreScreen;
	stickScreen.createSprite(240, 135);
	coreScreen.createSprite(320, 240);

	WalkieView view;
	view.begin(240, 135, false);

	WalkieStatus s;
	s.wifi = true;
	s.bridge = true;
	s.battery = 84;
	s.provider = Provider::ClaudeCode;
	s.maxRecord = cfg::MAX_RECORD_MS;

	// ---- demo.gif: one turn, as the device draws it
	const int stageW = 322 + 16, stageH = 163 + 16 + 24;
	SimGfx stage;
	stage.Resize(stageW, stageH);
	std::vector<std::vector<uint16_t>> frames;

	uint32_t now = 0, phaseStart = 0, nextBlock = 0;
	bool pressA = false;
	const char* caption = "";
	auto enter = [&](Phase p) { s.phase = p; phaseStart = now; };
	auto play = [&](uint32_t ms) {
		for (uint32_t t = 0; t < ms; t += FRAME_MS)
		{
			now += FRAME_MS;
			// one level per audio block while recording, like loopRecording()
			for (; s.phase == Phase::Recording && nextBlock + 40 <= now - phaseStart; nextBlock += 40)
				view.pushLevel(VoiceLevel(nextBlock));
			s.now = now;
			s.elapsed = now - phaseStart;
			view.draw(stickScreen, s);
			stage.fillScreen(KEY);
			int w, h;
			DrawStick(stage, 8, 8, stickScreen, pressA, w, h);
			// Opaque strip: a transparent one would keep the old text in the optimised GIF
			stage.fillRoundRect(8, 8 + h + 6, stageW - 16, 20, 6, CAPTION_BG);
			Caption(stage, caption, stageW / 2, 8 + h + 12, HIGHLIGHT);
			frames.push_back(stage.px);
		}
	};

	enter(Phase::Ready);
	caption = "Ready. The PC bridge is using Claude Code";
	play(1800);

	pressA = true;
	view.clearLevels();
	nextBlock = 0;
	enter(Phase::Recording);
	caption = "Hold A and ask...";
	play(3600);

	pressA = false;
	enter(Phase::Thinking);
	caption = "Release A: the PC transcribes it and asks the AI";
	play(3200);

	view.setConversation(QUESTION, ANSWER);
	enter(Phase::Answer);
	caption = "The answer on screen, the voice on the PC";
	play(3400);

	view.nextPage();
	caption = "B: next page";
	play(2400);
	WriteGif(out + "demo.gif", frames, stageW, stageH, FRAME_MS / 10);

	// ---- states.png: four screens of the Stick
	SimGfx states;
	const int cellW = 322 + 16, cellH = 163 + 16;
	states.Resize(2 * cellW, 2 * cellH);
	states.fillScreen(KEY);
	auto shot = [&](int i) {
		view.draw(stickScreen, s);
		int w, h;
		DrawStick(states, (i % 2) * cellW + 8, (i / 2) * cellH + 8, stickScreen, s.phase == Phase::Recording, w, h);
	};

	s.provider = Provider::OpenAI;
	s.now = 2600;
	s.phase = Phase::Ready;
	shot(0);

	view.clearLevels();
	for (uint32_t ms = 0; ms < 6000; ms += 40) view.pushLevel(VoiceLevel(ms));
	s.phase = Phase::Recording;
	s.elapsed = 6000;
	s.now = 6100;
	shot(1);

	s.phase = Phase::Thinking;
	s.elapsed = 4200;
	s.now = 4520;
	shot(2);

	view.setNotice("Error 401", "DEVICE_TOKEN in secrets.h does not match WALKIE_TOKEN on the PC.");
	s.phase = Phase::Error;
	shot(3);
	WritePng(out + "states.png", states);

	// ---- core2.png: the Core2 speaks the answer with its own speaker
	WalkieView core;
	core.begin(320, 240, true);
	core.setConversation(QUESTION_ES, ANSWER_ES);
	s.phase = Phase::Speaking;
	s.provider = Provider::Codex;
	s.voiceOnDevice = true;
	s.battery = 62;
	s.now = 1234;
	core.draw(coreScreen, s);
	SimGfx coreImage;
	coreImage.Resize(352 + 16, 290 + 16);
	coreImage.fillScreen(KEY);
	int w, h;
	DrawCore(coreImage, 8, 8, coreScreen, w, h);
	WritePng(out + "core2.png", coreImage);
	return 0;
}
