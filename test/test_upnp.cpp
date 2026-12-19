#include "check.h"
#include "didl.h"
#include "soap.h"
#include "ssdp.h"
#include "transport.h"
#include "upnp_desc.h"
#include "xml_text.h"

namespace {
const char kAvt[] = "urn:schemas-upnp-org:service:AVTransport:1";

/// A very small well-formedness check: the tags nest, every opened one is closed (self-closing, declarations and comments aside).
bool wellFormed(const std::string& x) {
    std::vector<std::string> stack;
    size_t i = 0;
    while (i < x.size()) {
        if (x[i] != '<') {
            i++;
            continue;
        }
        size_t end = x.find('>', i);
        if (end == std::string::npos) return false;
        std::string tag = x.substr(i + 1, end - i - 1);
        i = end + 1;
        if (tag.empty() || tag[0] == '?' || tag[0] == '!') continue;
        if (tag[0] == '/') {
            std::string name = tag.substr(1);
            if (stack.empty() || stack.back() != name) return false;
            stack.pop_back();
            continue;
        }
        if (tag.back() == '/') continue;
        std::string name = tag.substr(0, tag.find_first_of(" \t\r\n"));
        stack.push_back(name);
    }
    return stack.empty();
}
}  // namespace

// ---- xml_text

TEST(xml_escape_and_unescape_are_inverse) {
    std::string raw = "Tom & Jerry <\"live\"> 'x'";
    CHECK_EQ(mr::xml::escape(raw), std::string("Tom &amp; Jerry &lt;&quot;live&quot;&gt; &apos;x&apos;"));
    CHECK_EQ(mr::xml::unescape(mr::xml::escape(raw)), raw);
    CHECK_EQ(mr::xml::unescape("&#65;&#x42;&amp;lt;"), std::string("AB&lt;"));  // numeric references; a double escape stays one level
    CHECK_EQ(mr::xml::unescape("a &unknown; b"), std::string("a &unknown; b"));
}

TEST(xml_element_text_is_found_by_its_local_name) {
    std::string doc = "<a:root xmlns:a=\"x\"><a:name>Kitchen</a:name><Other>no</Other><empty/></a:root>";
    std::string out;
    CHECK(mr::xml::element(doc, "name", out));
    CHECK_EQ(out, std::string("Kitchen"));
    CHECK(mr::xml::element(doc, "Other", out));
    CHECK_EQ(out, std::string("no"));
    CHECK(mr::xml::element(doc, "empty", out));
    CHECK_EQ(out, std::string(""));
    CHECK(!mr::xml::element(doc, "missing", out));
    CHECK(!mr::xml::element(doc, "nam", out));  // not a prefix match
}

// ---- soap

TEST(soap_a_request_gives_service_action_and_arguments) {
    std::string body =
        "<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
        "<s:Body><u:SetAVTransportURI xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\"><InstanceID>0</InstanceID>"
        "<CurrentURI>http://192.168.1.5:8200/a.mp3?x=1&amp;y=2</CurrentURI><CurrentURIMetaData>&lt;DIDL-Lite&gt;&lt;/DIDL-Lite&gt;</CurrentURIMetaData>"
        "</u:SetAVTransportURI></s:Body></s:Envelope>";
    mr::SoapRequest r;
    std::string error;
    CHECK(mr::parseSoap("\"urn:schemas-upnp-org:service:AVTransport:1#SetAVTransportURI\"", body, r, error));
    CHECK_EQ(r.service, std::string(kAvt));
    CHECK_EQ(r.action, std::string("SetAVTransportURI"));
    CHECK_EQ(r.args["InstanceID"], std::string("0"));
    CHECK_EQ(r.args["CurrentURI"], std::string("http://192.168.1.5:8200/a.mp3?x=1&y=2"));
    CHECK_EQ(r.args["CurrentURIMetaData"], std::string("<DIDL-Lite></DIDL-Lite>"));
}

TEST(soap_an_empty_argument_and_a_missing_header) {
    std::string body = "<s:Envelope xmlns:s=\"x\"><s:Body><u:Play xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\"><InstanceID>0</InstanceID><Speed>1</Speed><Empty/></u:Play></s:Body></s:Envelope>";
    mr::SoapRequest r;
    std::string error;
    CHECK(mr::parseSoap("", body, r, error));  // the action is taken from the body
    CHECK_EQ(r.action, std::string("Play"));
    CHECK_EQ(r.service, std::string(kAvt));
    CHECK(r.args.count("Empty") == 1 && r.args["Empty"].empty());
}

TEST(soap_refuses_what_is_not_a_request) {
    mr::SoapRequest r;
    std::string error;
    CHECK(!mr::parseSoap("", "not xml", r, error));
    CHECK(!error.empty());
    CHECK(!mr::parseSoap("\"nohash\"", "<s:Envelope><s:Body><u:A xmlns:u=\"x\"/></s:Body></s:Envelope>", r, error));
    CHECK(!mr::parseSoap("", "<s:Envelope><s:Body></s:Body></s:Envelope>", r, error));
}

TEST(soap_response_and_fault_are_well_formed_and_escaped) {
    std::string ok = mr::soapResponse(kAvt, "GetTransportInfo", {{"CurrentTransportState", "PLAYING"}, {"CurrentSpeed", "1"}, {"Note", "a<b&c"}});
    CHECK(wellFormed(ok));
    CHECK(ok.find("<u:GetTransportInfoResponse xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\">") != std::string::npos);
    CHECK(ok.find("<CurrentTransportState>PLAYING</CurrentTransportState>") != std::string::npos);
    CHECK(ok.find("<Note>a&lt;b&amp;c</Note>") != std::string::npos);
    std::string fault = mr::soapFault(701, "Transition not available");
    CHECK(wellFormed(fault));
    CHECK(fault.find("<errorCode>701</errorCode>") != std::string::npos);
    CHECK(fault.find("<errorDescription>Transition not available</errorDescription>") != std::string::npos);
    CHECK(fault.find("urn:schemas-upnp-org:control-1-0") != std::string::npos);
}

// ---- didl

TEST(didl_gives_the_title_the_artist_and_the_resource) {
    std::string didl =
        "<DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\">"
        "<item id=\"1\" parentID=\"0\" restricted=\"1\"><dc:title>Blue &amp; Green</dc:title><dc:creator>Someone</dc:creator><upnp:class>object.item.audioItem.musicTrack</upnp:class>"
        "<res protocolInfo=\"http-get:*:audio/flac:*\" duration=\"0:03:45.500\" size=\"123\">http://x/a.flac</res></item></DIDL-Lite>";
    mr::DidlInfo d;
    CHECK(mr::parseDidl(didl, d));
    CHECK_EQ(d.title, std::string("Blue & Green"));
    CHECK_EQ(d.creator, std::string("Someone"));
    CHECK_EQ(d.upnpClass, std::string("object.item.audioItem.musicTrack"));
    CHECK_EQ(d.mime, std::string("audio/flac"));
    CHECK_EQ(d.durationSeconds, 225);
}

TEST(didl_artist_and_missing_parts) {
    mr::DidlInfo d;
    CHECK(mr::parseDidl("<DIDL-Lite><item><dc:title>T</dc:title><upnp:artist>A</upnp:artist></item></DIDL-Lite>", d));
    CHECK_EQ(d.creator, std::string("A"));
    CHECK_EQ(d.durationSeconds, -1);
    CHECK(!mr::parseDidl("", d));
    CHECK(!mr::parseDidl("NOT_IMPLEMENTED", d));
}

TEST(didl_times_are_read_and_written) {
    CHECK_EQ(mr::parseUpnpTime("0:03:45"), 225);
    CHECK_EQ(mr::parseUpnpTime("01:00:00.250"), 3600);
    CHECK_EQ(mr::parseUpnpTime("NOT_IMPLEMENTED"), -1);
    CHECK_EQ(mr::parseUpnpTime("3:45"), -1);
    CHECK_EQ(mr::formatUpnpTime(225), std::string("0:03:45"));
    CHECK_EQ(mr::formatUpnpTime(3725), std::string("1:02:05"));
    CHECK_EQ(mr::formatUpnpTime(-5), std::string("0:00:00"));
}

// ---- the description and the services

TEST(desc_device_description_names_the_device_and_its_three_services) {
    std::string d = mr::deviceDescription("Living & Kitchen", "uuid:11111111-2222-5333-8444-555555555555", "0.1.0");
    CHECK(wellFormed(d));
    CHECK(d.find("<deviceType>urn:schemas-upnp-org:device:MediaRenderer:1</deviceType>") != std::string::npos);
    CHECK(d.find("<friendlyName>Living &amp; Kitchen</friendlyName>") != std::string::npos);
    CHECK(d.find("<UDN>uuid:11111111-2222-5333-8444-555555555555</UDN>") != std::string::npos);
    for (const char* s : {"AVTransport", "RenderingControl", "ConnectionManager"}) {
        CHECK(d.find(std::string("<serviceType>urn:schemas-upnp-org:service:") + s + ":1</serviceType>") != std::string::npos);
        CHECK(d.find(std::string("<SCPDURL>/upnp/") + s + ".xml</SCPDURL>") != std::string::npos);
        CHECK(d.find(std::string("<controlURL>/upnp/") + s + "/control</controlURL>") != std::string::npos);
        CHECK(d.find(std::string("<eventSubURL>/upnp/") + s + "/event</eventSubURL>") != std::string::npos);
    }
}

TEST(desc_service_descriptions_are_well_formed_and_list_the_actions) {
    std::string avt = mr::scpd("AVTransport"), rcs = mr::scpd("RenderingControl"), cm = mr::scpd("ConnectionManager");
    CHECK(wellFormed(avt) && wellFormed(rcs) && wellFormed(cm));
    for (const char* a : {"SetAVTransportURI", "Play", "Pause", "Stop", "Seek", "Next", "Previous", "GetTransportInfo", "GetPositionInfo", "GetMediaInfo",
                          "GetDeviceCapabilities", "GetTransportSettings", "GetCurrentTransportActions"}) {
        CHECK(avt.find(std::string("<name>") + a + "</name>") != std::string::npos);
    }
    for (const char* a : {"GetVolume", "SetVolume", "GetMute", "SetMute", "ListPresets", "SelectPreset"}) CHECK(rcs.find(std::string("<name>") + a + "</name>") != std::string::npos);
    for (const char* a : {"GetProtocolInfo", "GetCurrentConnectionIDs", "GetCurrentConnectionInfo"}) CHECK(cm.find(std::string("<name>") + a + "</name>") != std::string::npos);
    CHECK(mr::scpdExists("AVTransport") && !mr::scpdExists("Nope"));
    CHECK(mr::scpd("Nope").empty());
}

TEST(desc_every_argument_names_a_state_variable_that_exists) {
    for (const char* service : {"AVTransport", "RenderingControl", "ConnectionManager"}) {
        std::string x = mr::scpd(service);
        size_t at = 0;
        int checked = 0;
        while ((at = x.find("<relatedStateVariable>", at)) != std::string::npos) {
            size_t end = x.find("</relatedStateVariable>", at);
            std::string name = x.substr(at + 22, end - at - 22);
            CHECK(x.find("<name>" + name + "</name>") != std::string::npos);
            at = end;
            checked++;
        }
        CHECK(checked > 3);
    }
}

TEST(desc_last_change_documents_are_escaped_property_sets) {
    mr::AvtState s;
    s.transportState = "PLAYING";
    s.uri = "http://x/a?b=1&c=2";
    s.metadata = "<DIDL-Lite/>";
    s.durationText = "0:03:45";
    s.actions = "Pause,Stop";
    std::string inner = mr::avtLastChange(s);
    CHECK(wellFormed(inner));
    CHECK(inner.find("<TransportState val=\"PLAYING\"/>") != std::string::npos);
    CHECK(inner.find("<AVTransportURI val=\"http://x/a?b=1&amp;c=2\"/>") != std::string::npos);
    CHECK(inner.find("<AVTransportURIMetaData val=\"&lt;DIDL-Lite/&gt;\"/>") != std::string::npos);
    CHECK(inner.find("<CurrentTransportActions val=\"Pause,Stop\"/>") != std::string::npos);
    std::string set = mr::propertySet({{"LastChange", inner}});
    CHECK(wellFormed(set));
    CHECK(set.find("<e:property><LastChange>&lt;Event") != std::string::npos);
    std::string rcs = mr::rcsLastChange(40, true);
    CHECK(rcs.find("<Volume channel=\"Master\" val=\"40\"/>") != std::string::npos);
    CHECK(rcs.find("<Mute channel=\"Master\" val=\"1\"/>") != std::string::npos);
}

TEST(desc_the_sink_protocols_list_what_the_input_plays) {
    std::string sink = mr::sinkProtocolInfo();
    for (const char* t : {"audio/mpeg", "audio/flac", "audio/x-flac", "audio/wav", "audio/x-wav", "audio/L16"}) CHECK(sink.find(std::string("http-get:*:") + t) != std::string::npos);
}

// ---- ssdp

TEST(ssdp_notifications_cover_the_six_targets) {
    std::vector<std::string> nts = mr::ssdpTargets("uuid:u1");
    CHECK_EQ(nts.size(), (size_t)6);
    CHECK_EQ(nts[0], std::string("upnp:rootdevice"));
    CHECK_EQ(nts[1], std::string("uuid:u1"));
    CHECK_EQ(nts[2], std::string("urn:schemas-upnp-org:device:MediaRenderer:1"));
    std::string alive = mr::ssdpNotify(nts[2], "uuid:u1", "http://192.168.1.9/upnp/desc.xml", "ESP32 UPnP/1.0 esp/1", true);
    CHECK(alive.find("NOTIFY * HTTP/1.1\r\n") == 0);
    CHECK(alive.find("HOST: 239.255.255.250:1900\r\n") != std::string::npos);
    CHECK(alive.find("CACHE-CONTROL: max-age=1800\r\n") != std::string::npos);
    CHECK(alive.find("LOCATION: http://192.168.1.9/upnp/desc.xml\r\n") != std::string::npos);
    CHECK(alive.find("NT: urn:schemas-upnp-org:device:MediaRenderer:1\r\n") != std::string::npos);
    CHECK(alive.find("NTS: ssdp:alive\r\n") != std::string::npos);
    CHECK(alive.find("USN: uuid:u1::urn:schemas-upnp-org:device:MediaRenderer:1\r\n") != std::string::npos);
    CHECK(alive.size() > 4 && alive.substr(alive.size() - 4) == "\r\n\r\n");
    std::string uuid = mr::ssdpNotify("uuid:u1", "uuid:u1", "http://x/", "S", true);
    CHECK(uuid.find("USN: uuid:u1\r\n") != std::string::npos);  // the uuid target is its own USN
    std::string bye = mr::ssdpNotify(nts[0], "uuid:u1", "http://x/", "S", false);
    CHECK(bye.find("NTS: ssdp:byebye\r\n") != std::string::npos);
    CHECK(bye.find("LOCATION") == std::string::npos);
}

TEST(ssdp_a_search_is_parsed_and_answered_for_the_matching_targets) {
    std::string req = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 3\r\nST: urn:schemas-upnp-org:device:MediaRenderer:1\r\nUSER-AGENT: x\r\n\r\n";
    mr::SsdpSearch s;
    CHECK(mr::parseSsdpSearch(req, s));
    CHECK_EQ(s.st, std::string("urn:schemas-upnp-org:device:MediaRenderer:1"));
    CHECK_EQ(s.mx, 3);
    std::vector<std::string> hits = mr::ssdpMatches(s.st, "uuid:u1");
    CHECK_EQ(hits.size(), (size_t)1);
    CHECK_EQ(hits[0], std::string("urn:schemas-upnp-org:device:MediaRenderer:1"));
    CHECK_EQ(mr::ssdpMatches("ssdp:all", "uuid:u1").size(), (size_t)6);
    CHECK_EQ(mr::ssdpMatches("upnp:rootdevice", "uuid:u1").size(), (size_t)1);
    CHECK_EQ(mr::ssdpMatches("uuid:u1", "uuid:u1").size(), (size_t)1);
    CHECK_EQ(mr::ssdpMatches("uuid:other", "uuid:u1").size(), (size_t)0);
    CHECK_EQ(mr::ssdpMatches("urn:schemas-upnp-org:device:MediaServer:1", "uuid:u1").size(), (size_t)0);
    std::string answer = mr::ssdpResponse(hits[0], "uuid:u1", "http://h/upnp/desc.xml", "S");
    CHECK(answer.find("HTTP/1.1 200 OK\r\n") == 0);
    CHECK(answer.find("ST: urn:schemas-upnp-org:device:MediaRenderer:1\r\n") != std::string::npos);
    CHECK(answer.find("USN: uuid:u1::urn:schemas-upnp-org:device:MediaRenderer:1\r\n") != std::string::npos);
    CHECK(answer.find("EXT:\r\n") != std::string::npos);
}

TEST(ssdp_other_messages_are_not_searches) {
    mr::SsdpSearch s;
    CHECK(!mr::parseSsdpSearch("NOTIFY * HTTP/1.1\r\nNT: x\r\n\r\n", s));
    CHECK(!mr::parseSsdpSearch("M-SEARCH * HTTP/1.1\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\n\r\n", s));         // no ST
    CHECK(!mr::parseSsdpSearch("M-SEARCH * HTTP/1.1\r\nMX: 2\r\nST: ssdp:all\r\n\r\n", s));                    // no MAN
    CHECK(mr::parseSsdpSearch("m-search * HTTP/1.1\r\nman: \"ssdp:discover\"\r\nst: ssdp:all\r\n\r\n", s));   // case does not matter; MX defaults
    CHECK_EQ(s.mx, 1);
    CHECK(mr::parseSsdpSearch("M-SEARCH * HTTP/1.1\r\nMAN: \"ssdp:discover\"\r\nMX: 99\r\nST: ssdp:all\r\n\r\n", s));
    CHECK_EQ(s.mx, 5);  // capped
}

TEST(ssdp_the_uuid_is_stable_and_has_the_shape_of_a_version_5_uuid) {
    uint8_t key[32];
    for (int i = 0; i < 32; i++) key[i] = (uint8_t)(i * 3);
    std::string a = mr::deviceUuid(key), b = mr::deviceUuid(key);
    CHECK_EQ(a, b);
    CHECK_EQ(a.size(), (size_t)36);
    CHECK_EQ(a[8], '-');
    CHECK_EQ(a[13], '-');
    CHECK_EQ(a[14], '5');
    CHECK(a[19] == '8' || a[19] == '9' || a[19] == 'a' || a[19] == 'b');
    key[0] ^= 1;
    CHECK(mr::deviceUuid(key) != a);
}

TEST(desc_both_position_counters_are_i4_because_cling_casts_them_to_integer) {
    std::string x = mr::scpd("AVTransport");
    CHECK(x.find("<name>RelativeCounterPosition</name><dataType>i4</dataType>") != std::string::npos);
    CHECK(x.find("<name>AbsoluteCounterPosition</name><dataType>i4</dataType>") != std::string::npos);
}
