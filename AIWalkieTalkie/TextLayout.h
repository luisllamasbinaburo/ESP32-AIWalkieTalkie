// Text helpers for the built-in 6x8 font: UTF-8 to code page 437 and word wrapping.
// No hardware here, so the PC simulator builds the same code.
#pragma once

#include <string>
#include <vector>

namespace text
{
// Converts UTF-8 to the code page 437 of the built-in font. Accented letters, ñ, ¿ and ¡ keep their
// glyph; typographic quotes, dashes and the ellipsis become ASCII; anything else becomes '?'.
std::string toCp437(const char* utf8);

// Splits the text in lines of at most `columns` characters, breaking between words when it can.
// '\n' starts a new line; empty lines are kept, but never two in a row.
std::vector<std::string> wrap(const std::string& text, size_t columns);

// Cuts a single line to `columns` characters, ending it with "..." when it does not fit.
std::string ellipsize(const std::string& text, size_t columns);
}
