// SOAP of UPnP control: the request of a control point (the SOAPACTION header and the envelope) and the answers (response and fault).
#pragma once
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace mr {

struct SoapRequest {
    std::string service;  // "urn:schemas-upnp-org:service:AVTransport:1"
    std::string action;   // "Play"
    std::map<std::string, std::string> args;  // unescaped
};

/// @param soapAction the SOAPACTION header ("urn:...:AVTransport:1#Play", with or without the quotes); empty: the action element of the body names both
/// @return false with the reason in error
bool parseSoap(const std::string& soapAction, const std::string& body, SoapRequest& out, std::string& error);

typedef std::vector<std::pair<std::string, std::string>> SoapArgs;
std::string soapResponse(const std::string& service, const std::string& action, const SoapArgs& out);
std::string soapFault(int code, const std::string& description);

}  // namespace mr
