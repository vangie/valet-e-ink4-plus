#pragma once
#include <cctype>
#include <cstddef>
#include <string>

// Modem text for logs: line breaks become '|', runs of six or more digits
// (phone numbers, IMSI, ICCID, IMEI) become '#'. Short status codes stay readable.
inline std::string AtLogSanitize(const std::string& text, size_t max_chars = 160) {
    std::string out;
    out.reserve(text.size() < max_chars ? text.size() : max_chars);
    size_t digits = 0;
    for (const char c : text) {
        if (out.size() >= max_chars) {
            out += "...";
            break;
        }
        if (c == '\r' || c == '\n') {
            digits = 0;
            if (!out.empty() && out.back() != '|') out += '|';
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c))) {
            if (++digits == 6) {
                out.resize(out.size() - 5);
                out += '#';
            }
            if (digits >= 6) continue;
        } else {
            digits = 0;
        }
        out += std::isprint(static_cast<unsigned char>(c)) ? c : '.';
    }
    while (!out.empty() && out.back() == '|') out.pop_back();
    if (!out.empty() && out.front() == '|') out.erase(0, 1);
    return out;
}
