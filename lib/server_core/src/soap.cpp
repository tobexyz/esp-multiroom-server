#include "soap.h"

#include "xml_text.h"

namespace mr {

namespace {
const char kHead[] = "<?xml version=\"1.0\"?>\r\n<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body>";
const char kTail[] = "</s:Body></s:Envelope>";
}  // namespace

bool parseSoap(const std::string& soapAction, const std::string& body, SoapRequest& out, std::string& error) {
    out = SoapRequest();
    std::string inner;
    if (!xml::element(body, "Body", inner)) {
        error = "no SOAP body";
        return false;
    }
    // the action element: the first start tag in the body
    size_t lt = inner.find('<');
    while (lt != std::string::npos && lt + 1 < inner.size() && (inner[lt + 1] == '?' || inner[lt + 1] == '!')) lt = inner.find('<', lt + 1);
    if (lt == std::string::npos || lt + 1 >= inner.size() || inner[lt + 1] == '/') {
        error = "no action in the body";
        return false;
    }
    size_t tagEnd = inner.find('>', lt);
    if (tagEnd == std::string::npos) {
        error = "broken action element";
        return false;
    }
    std::string tag = inner.substr(lt + 1, tagEnd - lt - 1);
    size_t nameEnd = tag.find_first_of(" \t\r\n/");
    std::string full = tag.substr(0, nameEnd);
    size_t colon = full.find(':');
    std::string local = colon == std::string::npos ? full : full.substr(colon + 1);
    std::string prefix = colon == std::string::npos ? std::string() : full.substr(0, colon);

    std::string header = soapAction;
    while (!header.empty() && (header.front() == '"' || header.front() == ' ')) header.erase(header.begin());
    while (!header.empty() && (header.back() == '"' || header.back() == ' ' || header.back() == '\r')) header.pop_back();
    if (!header.empty()) {
        size_t hash = header.find('#');
        if (hash == std::string::npos) {
            error = "bad SOAPACTION";
            return false;
        }
        out.service = header.substr(0, hash);
        out.action = header.substr(hash + 1);
    } else {
        out.action = local;
        std::string ns;
        if (xml::attribute(tag, prefix.empty() ? "xmlns" : "xmlns:" + prefix, ns)) out.service = ns;
    }
    if (out.action.empty() || out.service.empty()) {
        error = "no action";
        return false;
    }
    if (out.action != local) {
        error = "the SOAPACTION and the body name different actions";
        return false;
    }
    // the arguments: the children of the action element, each a name and a text
    if (tag.back() == '/') return true;
    size_t pos = tagEnd + 1;
    std::string closing = "</" + full;
    size_t close = inner.find(closing, pos);
    std::string content = inner.substr(pos, close == std::string::npos ? std::string::npos : close - pos);
    size_t i = 0;
    while ((i = content.find('<', i)) != std::string::npos) {
        size_t end = content.find('>', i);
        if (end == std::string::npos) break;
        if (content[i + 1] == '/') {
            i = end + 1;
            continue;
        }
        size_t ne = content.find_first_of(" \t\r\n/>", i + 1);
        std::string name = content.substr(i + 1, ne - i - 1);
        size_t c = name.find(':');
        if (c != std::string::npos) name = name.substr(c + 1);
        if (content[end - 1] == '/') {
            out.args[name] = "";
            i = end + 1;
            continue;
        }
        size_t closeTag = content.find("</", end);
        if (closeTag == std::string::npos) break;
        out.args[name] = xml::unescape(content.substr(end + 1, closeTag - end - 1));
        size_t closeEnd = content.find('>', closeTag);
        if (closeEnd == std::string::npos) break;
        i = closeEnd + 1;
    }
    return true;
}

std::string soapResponse(const std::string& service, const std::string& action, const SoapArgs& out) {
    std::string r = kHead;
    r += "<u:" + action + "Response xmlns:u=\"" + service + "\">";
    for (const auto& a : out) r += "<" + a.first + ">" + xml::escape(a.second) + "</" + a.first + ">";
    r += "</u:" + action + "Response>";
    r += kTail;
    return r;
}

std::string soapFault(int code, const std::string& description) {
    std::string r = kHead;
    r += "<s:Fault><faultcode>s:Client</faultcode><faultstring>UPnPError</faultstring><detail><UPnPError xmlns=\"urn:schemas-upnp-org:control-1-0\">";
    r += "<errorCode>" + std::to_string(code) + "</errorCode><errorDescription>" + xml::escape(description) + "</errorDescription></UPnPError></detail></s:Fault>";
    r += kTail;
    return r;
}

}  // namespace mr
