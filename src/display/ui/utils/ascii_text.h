#ifndef ASCII_TEXT_H
#define ASCII_TEXT_H

#include <Arduino.h>
#include <cctype>

// The display fonts only have ASCII: writes accented Latin letters without their accent and leaves out the rest.
inline String asciiText(const String &text) {
    static constexpr char LATIN_1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";            // U+00C0
    static constexpr char LATIN_A[] = "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiIiJjKkkLlLlLlLlLlNnNnNnnNn" // U+0100
                                      "OoOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";
    static_assert(sizeof(LATIN_1) == 65 && sizeof(LATIN_A) == 129, "one letter per code point");
    String result;
    for (size_t i = 0; i < text.length(); i++) {
        const uint8_t byte = text[i];
        if (byte < 0x80) {
            if (byte >= ' ')
                result += static_cast<char>(byte);
            continue;
        }
        if (byte < 0xC0 || i + 1 >= text.length())
            continue; // the rest of a character that is left out
        const uint16_t code = byte < 0xE0 ? (byte & 0x1F) << 6 | (static_cast<uint8_t>(text[i + 1]) & 0x3F) : 0;
        if (code >= 0xC0 && code < 0x100)
            result += LATIN_1[code - 0xC0];
        else if (code >= 0x100 && code < 0x180)
            result += LATIN_A[code - 0x100];
        else if (byte == 0xE2 && static_cast<uint8_t>(text[i + 1]) == 0x80 && i + 2 < text.length()) {
            const uint8_t last = text[i + 2]; // dashes and curly quotes, typed by phones
            if (last == 0x93 || last == 0x94)
                result += '-';
            else if (last == 0x98 || last == 0x99)
                result += '\'';
        }
    }
    return result;
}

// A name as the display can write it, or the other one when there is no letter or number left.
inline String asciiName(const String &name, const String &otherwise) {
    String result = asciiText(name);
    result.trim();
    for (size_t i = 0; i < result.length(); i++) {
        if (isalnum(static_cast<unsigned char>(result[i])))
            return result;
    }
    return otherwise;
}

#endif // ASCII_TEXT_H
