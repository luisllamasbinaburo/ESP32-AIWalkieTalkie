#include "TextLayout.h"

#include <stdint.h>

namespace text
{
namespace
{
struct Glyph { uint16_t code; const char* cp437; };

// Unicode code point -> bytes for the font. The font is the classic code page 437 set (256 glyphs).
const Glyph GLYPHS[] = {
	{0x00A0, " "},    {0x00A1, "\xAD"}, {0x00A2, "\x9B"}, {0x00A3, "\x9C"}, {0x00A5, "\x9D"}, {0x00AA, "\xA6"},
	{0x00AB, "\xAE"}, {0x00AC, "\xAA"}, {0x00B0, "\xF8"}, {0x00B1, "\xF1"}, {0x00B2, "\xFD"}, {0x00B5, "\xE6"},
	{0x00B7, "\xFA"}, {0x00BA, "\xA7"}, {0x00BB, "\xAF"}, {0x00BC, "\xAC"}, {0x00BD, "\xAB"}, {0x00BF, "\xA8"},
	{0x00C0, "A"},    {0x00C1, "A"},    {0x00C2, "A"},    {0x00C3, "A"},    {0x00C4, "\x8E"}, {0x00C5, "\x8F"},
	{0x00C6, "\x92"}, {0x00C7, "\x80"}, {0x00C8, "E"},    {0x00C9, "\x90"}, {0x00CA, "E"},    {0x00CB, "E"},
	{0x00CC, "I"},    {0x00CD, "I"},    {0x00CE, "I"},    {0x00CF, "I"},    {0x00D1, "\xA5"}, {0x00D2, "O"},
	{0x00D3, "O"},    {0x00D4, "O"},    {0x00D5, "O"},    {0x00D6, "\x99"}, {0x00D9, "U"},    {0x00DA, "U"},
	{0x00DB, "U"},    {0x00DC, "\x9A"}, {0x00DF, "\xE1"}, {0x00E0, "\x85"}, {0x00E1, "\xA0"}, {0x00E2, "\x83"},
	{0x00E3, "a"},    {0x00E4, "\x84"}, {0x00E5, "\x86"}, {0x00E6, "\x91"}, {0x00E7, "\x87"}, {0x00E8, "\x8A"},
	{0x00E9, "\x82"}, {0x00EA, "\x88"}, {0x00EB, "\x89"}, {0x00EC, "\x8D"}, {0x00ED, "\xA1"}, {0x00EE, "\x8C"},
	{0x00EF, "\x8B"}, {0x00F1, "\xA4"}, {0x00F2, "\x95"}, {0x00F3, "\xA2"}, {0x00F4, "\x93"}, {0x00F5, "o"},
	{0x00F6, "\x94"}, {0x00F9, "\x97"}, {0x00FA, "\xA3"}, {0x00FB, "\x96"}, {0x00FC, "\x81"}, {0x00FF, "\x98"},
	{0x2013, "-"},    {0x2014, "-"},    {0x2018, "'"},    {0x2019, "'"},    {0x201C, "\""},   {0x201D, "\""},
	{0x2022, "\x07"}, {0x2026, "..."},  {0x20AC, "EUR"},
};

// Reads one UTF-8 sequence; returns 0xFFFD for malformed input
uint32_t nextCodePoint(const unsigned char*& p)
{
	const unsigned char c = *p++;
	if (c < 0x80) return c;
	int extra = (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
	if (extra < 0) return 0xFFFD;
	uint32_t code = c & (0x3F >> extra);
	for (; extra > 0; extra--)
	{
		if ((*p & 0xC0) != 0x80) return 0xFFFD; // truncated: stop here, the next byte starts again
		code = (code << 6) | (*p++ & 0x3F);
	}
	return code;
}
}

std::string toCp437(const char* utf8)
{
	std::string out;
	if (!utf8) return out;
	for (auto p = reinterpret_cast<const unsigned char*>(utf8); *p;)
	{
		const uint32_t code = nextCodePoint(p);
		if (code == '\n') out += '\n';
		else if (code == '\t') out += ' ';
		else if (code >= 0x20 && code < 0x7F) out += char(code);
		else if (code < 0x20 || code == 0x7F || (code >= 0xFE00 && code <= 0xFE0F) || code == 0x200D) continue; // controls, emoji joiners
		else
		{
			const char* mapped = "?";
			for (const auto& g : GLYPHS)
				if (g.code == code) { mapped = g.cp437; break; }
			out += mapped;
		}
	}
	return out;
}

std::vector<std::string> wrap(const std::string& text, size_t columns)
{
	std::vector<std::string> lines;
	if (columns == 0) return lines;
	std::string line;
	auto flush = [&]() {
		if (!line.empty() || (!lines.empty() && !lines.back().empty())) lines.push_back(line);
		line.clear();
	};

	size_t i = 0;
	while (i < text.size())
	{
		if (text[i] == '\n') { flush(); i++; continue; }
		if (text[i] == ' ') { i++; continue; }
		size_t end = text.find_first_of(" \n", i);
		if (end == std::string::npos) end = text.size();
		std::string word = text.substr(i, end - i);
		i = end;

		const size_t needed = line.empty() ? word.size() : line.size() + 1 + word.size();
		if (needed <= columns) { line += line.empty() ? word : " " + word; continue; }
		if (!line.empty()) { lines.push_back(line); line.clear(); }
		while (word.size() > columns) { lines.push_back(word.substr(0, columns)); word.erase(0, columns); } // URLs, paths...
		line = word;
	}
	if (!line.empty()) lines.push_back(line);
	while (!lines.empty() && lines.back().empty()) lines.pop_back();
	return lines;
}

std::string ellipsize(const std::string& text, size_t columns)
{
	std::string flat = text;
	for (char& c : flat)
		if (c == '\n') c = ' ';
	if (flat.size() <= columns) return flat;
	return columns > 3 ? flat.substr(0, columns - 3) + "..." : flat.substr(0, columns);
}
}
