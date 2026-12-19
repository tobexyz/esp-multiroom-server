#include "xml_text.h"

#include <cstdlib>

namespace mr {
namespace xml {

std::string escape(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (char c : text) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default: out += c;
        }
    }
    return out;
}

namespace {
void utf8(std::string& out, unsigned long cp) {
    if (cp < 0x80) {
        out += (char)cp;
    } else if (cp < 0x800) {
        out += (char)(0xC0 | (cp >> 6));
        out += (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += (char)(0xE0 | (cp >> 12));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    } else {
        out += (char)(0xF0 | (cp >> 18));
        out += (char)(0x80 | ((cp >> 12) & 0x3F));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    }
}
}  // namespace

std::string unescape(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] != '&') {
            out += text[i];
            continue;
        }
        size_t semi = text.find(';', i);
        if (semi == std::string::npos || semi - i > 10) {
            out += text[i];
            continue;
        }
        std::string name = text.substr(i + 1, semi - i - 1);
        if (name == "amp") out += '&';
        else if (name == "lt") out += '<';
        else if (name == "gt") out += '>';
        else if (name == "quot") out += '"';
        else if (name == "apos") out += '\'';
        else if (name.size() > 1 && name[0] == '#') {
            bool hex = name[1] == 'x' || name[1] == 'X';
            unsigned long cp = strtoul(name.c_str() + (hex ? 2 : 1), nullptr, hex ? 16 : 10);
            if (cp == 0 || cp > 0x10FFFF) {
                out += text.substr(i, semi - i + 1);
            } else {
                utf8(out, cp);
            }
        } else {
            out += text.substr(i, semi - i + 1);
        }
        i = semi;
    }
    return out;
}

bool element(const std::string& doc, const std::string& name, std::string& out, size_t from) {
    size_t i = from;
    while ((i = doc.find('<', i)) != std::string::npos) {
        size_t end = doc.find('>', i);
        if (end == std::string::npos) return false;
        if (i + 1 < doc.size() && (doc[i + 1] == '/' || doc[i + 1] == '?' || doc[i + 1] == '!')) {
            i = end + 1;
            continue;
        }
        size_t nameEnd = doc.find_first_of(" \t\r\n/>", i + 1);
        std::string full = doc.substr(i + 1, nameEnd - i - 1);
        size_t colon = full.find(':');
        std::string local = colon == std::string::npos ? full : full.substr(colon + 1);
        if (local == name) {
            if (doc[end - 1] == '/') {
                out.clear();
                return true;
            }
            // the matching end tag: the first one with the same name (these documents do not nest an element in itself)
            size_t close = end + 1;
            for (;;) {
                close = doc.find("</", close);
                if (close == std::string::npos) return false;
                size_t closeEnd = doc.find('>', close);
                if (closeEnd == std::string::npos) return false;
                std::string cname = doc.substr(close + 2, closeEnd - close - 2);
                if (cname == full) {
                    out = doc.substr(end + 1, close - end - 1);
                    return true;
                }
                close = closeEnd + 1;
            }
        }
        i = end + 1;
    }
    return false;
}

bool attribute(const std::string& tag, const std::string& name, std::string& out) {
    std::string key = name + "=";
    size_t at = 0;
    while ((at = tag.find(key, at)) != std::string::npos) {
        bool boundary = at == 0 || tag[at - 1] == ' ' || tag[at - 1] == '\t' || tag[at - 1] == '\n' || tag[at - 1] == '\r';
        size_t q = at + key.size();
        if (boundary && q < tag.size() && (tag[q] == '"' || tag[q] == '\'')) {
            size_t end = tag.find(tag[q], q + 1);
            if (end == std::string::npos) return false;
            out = unescape(tag.substr(q + 1, end - q - 1));
            return true;
        }
        at = q;
    }
    return false;
}

}  // namespace xml
}  // namespace mr
