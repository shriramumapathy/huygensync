#include "upnp/upnp_logic.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace huysync::backends::upnp;

TEST_CASE("SSDP answers and renderer descriptions are read, defensively", "[upnp][watch]") {
  const std::string reply =
      "HTTP/1.1 200 OK\r\nCACHE-CONTROL: max-age=1800\r\nlocation: http://192.168.1.40:9197/dmr\r\n"
      "ST: urn:schemas-upnp-org:device:MediaRenderer:1\r\n\r\n";
  REQUIRE(ssdp_header(reply, "LOCATION") == "http://192.168.1.40:9197/dmr");
  REQUIRE_FALSE(ssdp_header(reply, "USN"));

  const std::string desc = R"(<?xml version="1.0"?>
<root xmlns="urn:schemas-upnp-org:device-1-0"><device>
<deviceType>urn:schemas-upnp-org:device:MediaRenderer:1</deviceType>
<friendlyName>[TV] Samsung &amp; Co</friendlyName><UDN>uuid:abc-123</UDN>
<serviceList>
<service><serviceType>urn:schemas-upnp-org:service:RenderingControl:1</serviceType>
<controlURL>/upnp/control/RenderingControl1</controlURL></service>
<service><serviceType>urn:schemas-upnp-org:service:AVTransport:1</serviceType>
<controlURL>upnp/control/AVTransport1</controlURL></service>
</serviceList></device></root>)";
  const auto r = parse_description(desc, "http://192.168.1.40:9197/dmr/desc.xml");
  REQUIRE(r.has_value());
  REQUIRE(r->name == "[TV] Samsung & Co");
  REQUIRE(r->udn == "uuid:abc-123");
  REQUIRE(r->rendering == "http://192.168.1.40:9197/upnp/control/RenderingControl1");
  REQUIRE(r->av_transport == "http://192.168.1.40:9197/dmr/upnp/control/AVTransport1");
  // A media server, not a renderer; and no AVTransport: neither is a TV to send video to.
  REQUIRE_FALSE(
      parse_description("<deviceType>urn:schemas-upnp-org:device:MediaServer:1</deviceType>", "http://a/"));
  REQUIRE_FALSE(
      parse_description("<deviceType>urn:schemas-upnp-org:device:MediaRenderer:1</deviceType>", "http://a/"));
  REQUIRE_FALSE(parse_description(std::string(kMaxDescription + 1, ' '), "http://a/"));
}

TEST_CASE("SOAP replies, REL_TIME and the metadata TVs show", "[upnp][watch]") {
  const std::string reply =
      "<s:Envelope><s:Body><u:GetPositionInfoResponse xmlns:u=\"urn:...\"><Track>1</Track>"
      "<RelTime>0:01:05</RelTime><AbsTime>NOT_IMPLEMENTED</AbsTime></u:GetPositionInfoResponse></s:Body></"
      "s:Envelope>";
  REQUIRE(xml_text(reply, "RelTime") == "0:01:05");
  REQUIRE(parse_rel_time("0:01:05") == 65.0);
  REQUIRE(parse_rel_time("1:02:03.500") == 3723.5);
  REQUIRE_FALSE(parse_rel_time("NOT_IMPLEMENTED"));
  REQUIRE_FALSE(parse_rel_time("0:61:00"));
  REQUIRE(format_rel_time(3723.9) == "1:02:03");
  REQUIRE(xml_text("<a><RelTime/></a>", "RelTime") == "");

  const auto body = soap_body("AVTransport", "Seek", {{"InstanceID", "0"}, {"Target", "0:00:10"}});
  REQUIRE(body.find("<u:Seek xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\">") != std::string::npos);
  REQUIRE(body.find("<Target>0:00:10</Target>") != std::string::npos);
  const auto didl = didl_video("Tom & Jerry <1>", "http://h/media/t", "video/mp4");
  REQUIRE(didl.find("Tom &amp; Jerry &lt;1&gt;") != std::string::npos);
  REQUIRE(didl.find("object.item.videoItem") != std::string::npos);
  REQUIRE(resolve_url("http://h:8/a/b.xml", "/c") == "http://h:8/c");
  REQUIRE(resolve_url("http://h:8/a/b.xml", "c") == "http://h:8/a/c");
  REQUIRE(resolve_url("http://h:8/a/b.xml", "http://x/y") == "http://x/y");
  REQUIRE_FALSE(parse_http_url("ftp://x/"));
  REQUIRE_FALSE(parse_http_url("http://:80/"));
}
