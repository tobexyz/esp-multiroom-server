// The actions of the three services of the renderer: the arguments are checked, the transport and the volume are asked, the answer (or the UPnP error) comes back as data.
#pragma once
#include <map>
#include <string>

#include "soap.h"
#include "transport.h"

namespace mr {

class RendererControl {
public:
    /// The things behind the renderer that are not the transport: the volume and the mute of the group, the seconds played.
    class Backend {
    public:
        virtual ~Backend() {}
        virtual int volume() = 0;
        virtual void setVolume(int percent) = 0;
        virtual bool muted() = 0;
        virtual void setMuted(bool muted) = 0;
        virtual int positionSeconds() = 0;
    };

    struct Result {
        bool ok = false;
        SoapArgs out;
        int code = 0;
        std::string text;
    };

    RendererControl(Transport& transport, Backend& backend) : t_(transport), b_(backend) {}

    /// @param service the service type ("urn:schemas-upnp-org:service:AVTransport:1")
    Result call(const std::string& service, const std::string& action, const std::map<std::string, std::string>& args);

    static const char* errorText(int code);

private:
    Result avt(const std::string& action, const std::map<std::string, std::string>& args);
    Result rcs(const std::string& action, const std::map<std::string, std::string>& args);
    Result cm(const std::string& action, const std::map<std::string, std::string>& args);

    Transport& t_;
    Backend& b_;
};

/// An action that a control point repeats every few seconds and that worked (GetPositionInfo, GetTransportInfo, GetVolume, GetMute, ...): not worth a line of the short log.
inline bool quietDlnaAction(const std::string& action, bool ok) { return ok && action.size() > 3 && action.compare(0, 3, "Get") == 0; }

}  // namespace mr
