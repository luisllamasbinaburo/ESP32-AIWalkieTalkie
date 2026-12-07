#include "WalkieView.h"
#include "TextLayout.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace
{
constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return uint16_t(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }

constexpr uint16_t COLOR_BG = rgb(10, 14, 22);
constexpr uint16_t COLOR_BAR = rgb(20, 27, 40);
constexpr uint16_t COLOR_PANEL = rgb(30, 41, 60);
constexpr uint16_t COLOR_DIM = rgb(58, 68, 88);
constexpr uint16_t COLOR_MUTED = rgb(140, 152, 170);
constexpr uint16_t COLOR_TEXT = rgb(235, 240, 245);
constexpr uint16_t COLOR_ACCENT = rgb(0, 220, 200);
constexpr uint16_t COLOR_RED = rgb(255, 72, 72);
constexpr uint16_t COLOR_DARK_RED = rgb(110, 30, 34);
constexpr uint16_t COLOR_AMBER = rgb(255, 180, 0);
constexpr uint16_t COLOR_GREEN = rgb(60, 220, 110);

constexpr size_t MAX_LEVELS = 96; // enough bars for the width of the Core2

void Text(M5Canvas& c, const std::string& s, int32_t x, int32_t y, int size, uint16_t color,
	textdatum_t datum = textdatum_t::top_left)
{
	c.setTextSize(size);
	c.setTextColor(color); // no background: transparent text
	c.setTextDatum(datum);
	c.drawString(s.c_str(), x, y);
}

uint16_t Blend(uint16_t a, uint16_t b, float t)
{
	const int r = int(((a >> 11) & 31) * (1 - t) + ((b >> 11) & 31) * t);
	const int g = int(((a >> 5) & 63) * (1 - t) + ((b >> 5) & 63) * t);
	const int bl = int((a & 31) * (1 - t) + (b & 31) * t);
	return uint16_t((r << 11) | (g << 5) | bl);
}

std::string Upper(std::string s)
{
	for (char& ch : s) ch = char(std::toupper((unsigned char)ch));
	return s;
}

const char* ProviderName(Provider p)
{
	switch (p)
	{
	case Provider::OpenAI: return "OpenAI";
	case Provider::Codex: return "Codex";
	case Provider::ClaudeCode: return "Claude Code";
	case Provider::Demo: return "Demo";
	default: return "";
	}
}

// Microphone icon, `s` pixels per unit, centred on (cx, cy)
void DrawMic(M5Canvas& c, int32_t cx, int32_t cy, int s, uint16_t color, uint16_t bg)
{
	const int32_t thick = s + 1;
	c.fillCircle(cx, cy, 8 * s, color); // holder: a ring...
	c.fillCircle(cx, cy, 8 * s - thick, bg);
	c.fillRect(cx - 8 * s - 1, cy - 8 * s - 1, 16 * s + 3, 8 * s + 1, bg); // ...cut in half
	c.fillRoundRect(cx - 4 * s, cy - 11 * s, 8 * s, 15 * s, 4 * s, color); // capsule
	c.fillRect(cx - thick / 2, cy + 8 * s - 1, thick, 3 * s + 1, color); // stem
	c.fillRoundRect(cx - 5 * s, cy + 11 * s, 10 * s, thick, 1, color);   // base
}

// Four bars that bounce while the answer is spoken
void DrawEqualizer(M5Canvas& c, int32_t x, int32_t cy, int32_t h, int k, uint32_t now)
{
	for (int i = 0; i < 4; i++)
	{
		const float phase = now * 0.012f + i * 1.7f;
		const int32_t bh = std::max<int32_t>(2, int32_t(h * (0.35f + 0.65f * std::fabs(std::sin(phase)))));
		c.fillRect(x + i * 3 * k, cy - bh / 2, 2 * k, bh, COLOR_ACCENT);
	}
}
}

void WalkieView::begin(int32_t width, int32_t height, bool touchButtons)
{
	_w = width;
	_h = height;
	_touch = touchButtons;
	_k = width >= 320 ? 2 : 1;
	_pad = 4 + 3 * _k;
	_headerH = _k == 1 ? 16 : 26;
	_footerH = _k == 1 ? 14 : 24;
	_lineH = 8 * _k + 3;
	_cols = size_t((_w - 2 * _pad) / (6 * _k));
	const int32_t replyTop = _headerH + 4 + (_lineH + 4) + 4;
	_rows = size_t(std::max<int32_t>(1, (_h - _footerH - replyTop - 2) / _lineH));
}

void WalkieView::setConversation(const char* youUtf8, const char* replyUtf8)
{
	_you = text::toCp437(youUtf8);
	_reply = text::wrap(text::toCp437(replyUtf8), _cols);
	if (_reply.empty()) _reply.push_back("(no answer)");
	_page = 0;
}

void WalkieView::clearConversation()
{
	_you.clear();
	_reply.clear();
	_page = 0;
}

void WalkieView::setNotice(const char* titleUtf8, const char* bodyUtf8)
{
	_noticeTitle = text::toCp437(titleUtf8);
	_notice = text::wrap(text::toCp437(bodyUtf8), _cols);
}

size_t WalkieView::pageCount() const
{
	return std::max<size_t>(1, (_reply.size() + _rows - 1) / _rows);
}

void WalkieView::nextPage()
{
	_page = (_page + 1) % pageCount();
}

void WalkieView::pushLevel(uint8_t level)
{
	_levels.push_back(std::min<uint8_t>(level, 100));
	if (_levels.size() > MAX_LEVELS) _levels.erase(_levels.begin());
}

void WalkieView::draw(M5Canvas& c, const WalkieStatus& s) const
{
	c.fillScreen(COLOR_BG);
	drawHeader(c, s);

	Labels labels{"", ""};
	switch (s.phase)
	{
	case Phase::Connecting:
		drawConnecting(c, s);
		break;
	case Phase::Ready:
		drawReady(c, s);
		labels = {"hold to talk", "hold: new chat"};
		break;
	case Phase::Recording:
		drawRecording(c, s);
		labels = {"release to send", "cancel"};
		break;
	case Phase::Thinking:
		drawThinking(c, s);
		labels = {"", "cancel"};
		break;
	case Phase::Answer:
		drawAnswer(c);
		labels = {"hold to talk", pageCount() > 1 ? "page, hold: new" : "hold: new chat"};
		break;
	case Phase::Speaking:
		drawAnswer(c);
		labels = {"", "stop"};
		break;
	case Phase::Error:
		drawError(c);
		labels = {"hold to talk", "ok"};
		break;
	}
	drawFooter(c, s, labels);
}

void WalkieView::drawHeader(M5Canvas& c, const WalkieStatus& s) const
{
	c.fillRect(0, 0, _w, _headerH, COLOR_BAR);
	const int32_t cy = _headerH / 2;

	// Status dot: grey without WiFi, amber without the PC bridge, green when ready, red while recording
	const uint16_t dot = !s.wifi ? COLOR_DIM : s.phase == Phase::Recording ? COLOR_RED : s.bridge ? COLOR_GREEN : COLOR_AMBER;
	c.fillCircle(_pad + 2 * _k, cy, 2 + _k, dot);
	Text(c, "AI WALKIE", _pad + 6 * _k + 4, cy, _k, COLOR_TEXT, textdatum_t::middle_left);

	// Battery
	const int32_t bw = 10 + 6 * _k, bh = 4 + 4 * _k;
	int32_t x = _w - _pad;
	if (s.battery >= 0)
	{
		x -= bw + 2 * _k;
		const int32_t by = cy - bh / 2;
		c.drawRect(x, by, bw, bh, COLOR_MUTED);
		c.fillRect(x + bw, cy - bh / 4, 2 * _k, bh / 2, COLOR_MUTED);
		const int32_t fill = (bw - 4) * std::min(std::max(s.battery, 0), 100) / 100;
		c.fillRect(x + 2, by + 2, fill, bh - 4, s.battery > 20 ? COLOR_GREEN : COLOR_RED);
	}

	// WiFi bars
	x -= 6 * _k + 3 * (3 * _k);
	for (int i = 0; i < 3; i++)
	{
		const int32_t h = bh * (i + 1) / 3;
		c.fillRect(x + i * 3 * _k, cy + bh / 2 - h, 2 * _k, h, s.wifi ? COLOR_TEXT : COLOR_DIM);
	}

	if (s.provider != Provider::Unknown)
		Text(c, Upper(ProviderName(s.provider)), x - 6 * _k, cy, 1, COLOR_ACCENT, textdatum_t::middle_right);
}

void WalkieView::drawFooter(M5Canvas& c, const WalkieStatus& s, Labels labels) const
{
	const int32_t y0 = _h - _footerH;
	c.fillRect(0, y0, _w, _footerH, COLOR_BAR);
	if (s.holdProgress > 0) c.fillRect(0, y0, int32_t(_w * std::min(s.holdProgress, 1.0f)), _k + 1, COLOR_ACCENT);
	const int32_t cy = y0 + _footerH / 2 + 1;

	std::string pages;
	if ((s.phase == Phase::Answer || s.phase == Phase::Speaking) && pageCount() > 1)
	{
		char buf[16];
		snprintf(buf, sizeof(buf), "%u/%u", unsigned(_page + 1), unsigned(pageCount()));
		pages = buf;
	}
	const bool speaking = s.phase == Phase::Speaking;

	if (_touch)
	{
		// One label over each touch button: A on the left, B in the middle, C on the right
		if (speaking)
		{
			DrawEqualizer(c, _w / 6 - 46, cy, 12, 2, s.now);
			Text(c, "SPEAKING", _w / 6 + 12, cy, 1, COLOR_ACCENT, textdatum_t::middle_center);
		}
		else if (*labels.a) Text(c, Upper(labels.a), _w / 6, cy, 1, COLOR_MUTED, textdatum_t::middle_center);
		if (*labels.b) Text(c, Upper(labels.b), _w / 2, cy, 1, COLOR_MUTED, textdatum_t::middle_center);
		if (!pages.empty()) Text(c, pages, 5 * _w / 6, cy, 1, COLOR_MUTED, textdatum_t::middle_center);
		return;
	}

	int32_t x = _pad;
	std::string line;
	if (speaking)
	{
		DrawEqualizer(c, x, cy, 8, 1, s.now);
		x += 14;
		line = "speaking";
	}
	if (*labels.a) line += std::string("A:") + labels.a;
	if (*labels.b) line += (line.empty() ? "" : "  ") + std::string("B:") + labels.b;
	Text(c, line, x, cy, 1, speaking ? COLOR_ACCENT : COLOR_MUTED, textdatum_t::middle_left);
	if (!pages.empty()) Text(c, pages, _w - _pad, cy, 1, COLOR_MUTED, textdatum_t::middle_right);
}

void WalkieView::drawConnecting(M5Canvas& c, const WalkieStatus& s) const
{
	const int32_t top = _headerH, bottom = _h - _footerH, cx = _w / 2;
	const int32_t base = top + (bottom - top) / 2 + 2 * _k;

	// Signal bars that light up one after another
	const int lit = int((s.now / 300) % 5);
	const int32_t step = 8 * _k, bw = 6 * _k;
	for (int i = 0; i < 4; i++)
	{
		const int32_t h = (i + 1) * 6 * _k;
		c.fillRoundRect(cx - 2 * step + i * step + (step - bw) / 2, base - h, bw, h, _k, i < lit ? COLOR_ACCENT : COLOR_DIM);
	}
	Text(c, "Connecting to WiFi", cx, base + 8 * _k, 2, COLOR_TEXT, textdatum_t::top_center);
}

void WalkieView::drawReady(M5Canvas& c, const WalkieStatus& s) const
{
	const int32_t cx = _w / 2;
	const int scale = _k + 1;
	const int32_t r = 15 * scale;
	const int32_t cy = _headerH + 6 * _k + r;

	// A ring that slowly breathes around the button
	const float breath = 0.5f + 0.5f * std::sin(s.now * 0.004f);
	c.drawCircle(cx, cy, r + 2 + int32_t(3 * _k * breath), Blend(COLOR_DIM, COLOR_BG, breath));
	c.fillCircle(cx, cy, r, COLOR_PANEL);
	DrawMic(c, cx, cy, scale, s.bridge ? COLOR_ACCENT : COLOR_MUTED, COLOR_PANEL);

	const int32_t y = cy + r + 6 * _k;
	Text(c, "Hold A to talk", cx, y, 2, COLOR_TEXT, textdatum_t::top_center);
	if (s.bridge)
		Text(c, s.voiceOnDevice ? "Voice on this device" : "Voice on the PC", cx, y + 16 + 4 * _k, _k, COLOR_MUTED, textdatum_t::top_center);
	else
		Text(c, "PC bridge not found", cx, y + 16 + 4 * _k, _k, COLOR_AMBER, textdatum_t::top_center);
}

void WalkieView::drawRecording(M5Canvas& c, const WalkieStatus& s) const
{
	const int32_t bottom = _h - _footerH;
	const int32_t rowY = _headerH + 4 * _k + 8;

	const bool blink = (s.now / 400) % 2 == 0;
	c.fillCircle(_pad + 5 * _k, rowY, 4 * _k + 1, blink ? COLOR_RED : COLOR_DARK_RED);
	Text(c, "REC", _pad + 12 * _k + 4, rowY, 2, COLOR_RED, textdatum_t::middle_left);
	char t[16];
	snprintf(t, sizeof(t), "%.1f s", s.elapsed / 1000.0);
	Text(c, t, _w - _pad, rowY, 2, COLOR_TEXT, textdatum_t::middle_right);

	// Time left until the 20 s limit
	const int32_t barH = 3 * _k + 1, barW = _w - 2 * _pad;
	const int32_t barY = bottom - 6 * _k - barH;
	c.fillRoundRect(_pad, barY, barW, barH, barH / 2, COLOR_DIM);
	const float used = std::min(1.0f, float(s.elapsed) / float(std::max<uint32_t>(s.maxRecord, 1)));
	if (used > 0) c.fillRoundRect(_pad, barY, std::max<int32_t>(int32_t(barW * used), barH), barH, barH / 2, used > 0.85f ? COLOR_AMBER : COLOR_RED);

	// Waveform: one bar per audio block, the newest on the right
	const int32_t bandTop = rowY + 8 + 4 * _k, bandBottom = barY - 4 * _k;
	const int32_t mid = (bandTop + bandBottom) / 2, half = (bandBottom - bandTop) / 2;
	const int32_t step = 4 * _k, bw = step - _k;
	const int n = int(barW / step);
	c.drawFastHLine(_pad, mid, barW, COLOR_DIM);
	for (int i = 0; i < n; i++)
	{
		const int li = int(_levels.size()) - n + i;
		if (li < 0) continue;
		const int32_t hh = std::max<int32_t>(1, _levels[li] * half / 100);
		c.fillRect(_pad + i * step, mid - hh, bw, 2 * hh + 1, _levels[li] > 95 ? COLOR_AMBER : COLOR_ACCENT);
	}
}

void WalkieView::drawThinking(M5Canvas& c, const WalkieStatus& s) const
{
	const int32_t cx = _w / 2;
	const int32_t R = 12 * _k + 2;
	const int32_t cy = _headerH + 8 * _k + R;

	// Spinner: eight dots, the lit one goes round with a fading tail
	const int head = int((s.now / 90) % 8);
	for (int i = 0; i < 8; i++)
	{
		const float a = float(i) * 0.785398f - 1.570796f;
		const int age = (head - i + 8) % 8;
		const uint16_t color = age == 0 ? COLOR_ACCENT : age < 4 ? Blend(COLOR_ACCENT, COLOR_DIM, age / 4.0f) : COLOR_DIM;
		c.fillCircle(cx + int32_t(std::lround(R * std::cos(a))), cy + int32_t(std::lround(R * std::sin(a))),
			(age == 0 ? 3 : 2) * _k, color);
	}

	// Fixed left edge so the text does not jump when the dots change
	const int32_t y = cy + R + 8 * _k;
	const std::string word = "Thinking" + std::string((s.now / 400) % 4, '.');
	Text(c, word, cx - 66, y, 2, COLOR_TEXT);

	char sub[48];
	const unsigned secs = unsigned(s.elapsed / 1000);
	if (s.provider == Provider::Unknown) snprintf(sub, sizeof(sub), "Waiting for the PC \xFA %u s", secs);
	else snprintf(sub, sizeof(sub), "Asking %s \xFA %u s", ProviderName(s.provider), secs);
	Text(c, sub, cx, y + 16 + 6 * _k, _k, COLOR_MUTED, textdatum_t::top_center);
}

void WalkieView::drawAnswer(M5Canvas& c) const
{
	// What you said, on one line
	int32_t y = _headerH + 4;
	const int32_t bh = _lineH + 4;
	c.fillRoundRect(_pad - 3, y, _w - 2 * _pad + 6, bh, 3 * _k, COLOR_PANEL);
	Text(c, ">", _pad, y + bh / 2, _k, COLOR_ACCENT, textdatum_t::middle_left);
	Text(c, text::ellipsize(_you.empty() ? "..." : _you, _cols - 2), _pad + 12 * _k, y + bh / 2, _k, COLOR_MUTED,
		textdatum_t::middle_left);

	// The reply, one page at a time
	y += bh + 4;
	for (size_t i = 0; i < _rows; i++)
	{
		const size_t index = _page * _rows + i;
		if (index >= _reply.size()) break;
		Text(c, _reply[index], _pad, y + int32_t(i) * _lineH, _k, COLOR_TEXT);
	}
}

void WalkieView::drawError(M5Canvas& c) const
{
	const int32_t y = _headerH + 6 * _k;
	const int32_t ts = 7 * _k + 3;
	c.fillTriangle(_pad + ts, y, _pad, y + 2 * ts - 2, _pad + 2 * ts, y + 2 * ts - 2, COLOR_AMBER);
	Text(c, "!", _pad + ts + 1, y + ts + 1, _k, COLOR_BG, textdatum_t::middle_center);
	Text(c, _noticeTitle, _pad + 2 * ts + 6, y + ts - 1, 2, COLOR_AMBER, textdatum_t::middle_left);

	const int32_t top = y + 2 * ts + 4 * _k;
	const size_t rows = size_t(std::max<int32_t>(1, (_h - _footerH - top) / _lineH));
	for (size_t i = 0; i < _notice.size() && i < rows; i++)
		Text(c, _notice[i], _pad, top + int32_t(i) * _lineH, _k, COLOR_TEXT);
}
