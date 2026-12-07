// Just enough of M5GFX to run the screen code of the sketch (WalkieView) on a PC: an RGB565 canvas.
// The rest of M5Unified (microphone, speaker, buttons, WiFi) stays in the .ino, which the simulator does not build.
#pragma once

#include "Arduino.h"
#include "glcdfont.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

enum class textdatum_t : uint8_t
{
	top_left = 0, top_center = 1, top_right = 2,
	middle_left = 4, middle_center = 5, middle_right = 6,
	bottom_left = 8, bottom_center = 9, bottom_right = 10,
};

class SimGfx
{
public:
	std::vector<uint16_t> px;

	int32_t width() const { return _w; }
	int32_t height() const { return _h; }

	void drawPixel(int32_t x, int32_t y, uint16_t c)
	{
		if (x >= 0 && y >= 0 && x < _w && y < _h) px[y * _w + x] = c;
	}
	uint16_t readPixel(int32_t x, int32_t y) const { return (x >= 0 && y >= 0 && x < _w && y < _h) ? px[y * _w + x] : 0; }

	void fillScreen(uint16_t c) { std::fill(px.begin(), px.end(), c); }
	void fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
	{
		for (int32_t j = y; j < y + h; j++)
			for (int32_t i = x; i < x + w; i++) drawPixel(i, j, c);
	}
	void drawFastHLine(int32_t x, int32_t y, int32_t w, uint16_t c) { fillRect(x, y, w, 1, c); }
	void drawFastVLine(int32_t x, int32_t y, int32_t h, uint16_t c) { fillRect(x, y, 1, h, c); }
	void drawRect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
	{
		drawFastHLine(x, y, w, c); drawFastHLine(x, y + h - 1, w, c);
		drawFastVLine(x, y, h, c); drawFastVLine(x + w - 1, y, h, c);
	}

	void drawLine(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c)
	{
		int32_t dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
		int32_t dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
		int32_t err = dx + dy;
		for (;;)
		{
			drawPixel(x0, y0, c);
			if (x0 == x1 && y0 == y1) break;
			int32_t e2 = 2 * err;
			if (e2 >= dy) { err += dy; x0 += sx; }
			if (e2 <= dx) { err += dx; y0 += sy; }
		}
	}

	// Circles: same midpoint algorithm as Adafruit GFX / TFT_eSPI
	void drawCircle(int32_t x0, int32_t y0, int32_t r, uint16_t c)
	{
		int32_t f = 1 - r, ddx = 1, ddy = -2 * r, x = 0, y = r;
		drawPixel(x0, y0 + r, c); drawPixel(x0, y0 - r, c);
		drawPixel(x0 + r, y0, c); drawPixel(x0 - r, y0, c);
		while (x < y)
		{
			if (f >= 0) { y--; ddy += 2; f += ddy; }
			x++; ddx += 2; f += ddx;
			drawPixel(x0 + x, y0 + y, c); drawPixel(x0 - x, y0 + y, c);
			drawPixel(x0 + x, y0 - y, c); drawPixel(x0 - x, y0 - y, c);
			drawPixel(x0 + y, y0 + x, c); drawPixel(x0 - y, y0 + x, c);
			drawPixel(x0 + y, y0 - x, c); drawPixel(x0 - y, y0 - x, c);
		}
	}
	void fillCircle(int32_t x0, int32_t y0, int32_t r, uint16_t c)
	{
		drawFastVLine(x0, y0 - r, 2 * r + 1, c);
		int32_t f = 1 - r, ddx = 1, ddy = -2 * r, x = 0, y = r;
		while (x < y)
		{
			if (f >= 0) { y--; ddy += 2; f += ddy; }
			x++; ddx += 2; f += ddx;
			drawFastVLine(x0 + x, y0 - y, 2 * y + 1, c); drawFastVLine(x0 - x, y0 - y, 2 * y + 1, c);
			drawFastVLine(x0 + y, y0 - x, 2 * x + 1, c); drawFastVLine(x0 - y, y0 - x, 2 * x + 1, c);
		}
	}

	void fillRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint16_t c)
	{
		for (int32_t j = 0; j < h; j++)
			for (int32_t i = 0; i < w; i++)
			{
				const int32_t cx = i < r ? r : (i >= w - r ? w - r - 1 : i);
				const int32_t cy = j < r ? r : (j >= h - r ? h - r - 1 : j);
				if ((i - cx) * (i - cx) + (j - cy) * (j - cy) <= r * r) drawPixel(x + i, y + j, c);
			}
	}

	// Same scan line algorithm as Adafruit GFX / TFT_eSPI
	void fillTriangle(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint16_t c)
	{
		int32_t a, b, y, last;
		if (y0 > y1) { std::swap(y0, y1); std::swap(x0, x1); }
		if (y1 > y2) { std::swap(y2, y1); std::swap(x2, x1); }
		if (y0 > y1) { std::swap(y0, y1); std::swap(x0, x1); }
		if (y0 == y2)
		{
			a = b = x0;
			if (x1 < a) a = x1; else if (x1 > b) b = x1;
			if (x2 < a) a = x2; else if (x2 > b) b = x2;
			drawFastHLine(a, y0, b - a + 1, c);
			return;
		}
		int32_t dx01 = x1 - x0, dy01 = y1 - y0, dx02 = x2 - x0, dy02 = y2 - y0, dx12 = x2 - x1, dy12 = y2 - y1;
		int32_t sa = 0, sb = 0;
		last = (y1 == y2) ? y1 : y1 - 1;
		for (y = y0; y <= last; y++)
		{
			a = x0 + sa / dy01; b = x0 + sb / dy02;
			sa += dx01; sb += dx02;
			if (a > b) std::swap(a, b);
			drawFastHLine(a, y, b - a + 1, c);
		}
		sa = dx12 * (y - y1);
		sb = dx02 * (y - y0);
		for (; y <= y2; y++)
		{
			a = x1 + sa / dy12; b = x0 + sb / dy02;
			sa += dx12; sb += dx02;
			if (a > b) std::swap(a, b);
			drawFastHLine(a, y, b - a + 1, c);
		}
	}

	// Text with the classic 5x7 font (6x8 cell), transparent background
	void setTextSize(float s) { _textSize = (int)s; }
	void setTextColor(uint16_t c) { _textColor = c; }
	void setTextDatum(textdatum_t d) { _datum = d; }
	void drawString(const char* s, int32_t x, int32_t y)
	{
		const int32_t w = (int32_t)strlen(s) * 6 * _textSize, h = 8 * _textSize;
		const int d = (int)_datum;
		if ((d & 3) == 1) x -= w / 2; else if ((d & 3) == 2) x -= w;
		if ((d & 12) == 4) y -= h / 2; else if ((d & 12) == 8) y -= h;
		for (; *s; s++, x += 6 * _textSize)
		{
			const unsigned char* glyph = &glcdfont[(unsigned char)*s * 5];
			for (int i = 0; i < 5; i++)
				for (int j = 0; j < 8; j++)
					if (glyph[i] & (1 << j)) fillRect(x + i * _textSize, y + j * _textSize, _textSize, _textSize, _textColor);
		}
	}

public:
	void Resize(int32_t w, int32_t h) { _w = w; _h = h; px.assign(size_t(w) * h, 0); }

protected:
	int32_t _w = 0, _h = 0;
	int _textSize = 1;
	uint16_t _textColor = 0xFFFF;
	textdatum_t _datum = textdatum_t::top_left;

};

class M5Canvas : public SimGfx
{
public:
	M5Canvas() = default;
	void* createSprite(int32_t w, int32_t h) { Resize(w, h); return px.data(); }
};
