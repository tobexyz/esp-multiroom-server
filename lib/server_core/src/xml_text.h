// The little XML that UPnP needs: the five entities and the text of an element. Not a parser: the documents that come in (SOAP requests, DIDL-Lite) are small and flat enough.
#pragma once
#include <string>

namespace mr {
namespace xml {

std::string escape(const std::string& text);
/// The five entities and numeric references (decimal and hexadecimal, as UTF-8); an unknown entity stays as it is.
std::string unescape(const std::string& text);
/// The raw inner text of the first element whose local name (without a prefix) is {@code name}, searched from {@code from}. An empty element gives "". Not unescaped.
bool element(const std::string& doc, const std::string& name, std::string& out, size_t from = 0);
/// The value of an attribute in a start tag text ("protocolInfo" in `res protocolInfo="x" duration="y"`).
bool attribute(const std::string& tag, const std::string& name, std::string& out);

}  // namespace xml
}  // namespace mr
