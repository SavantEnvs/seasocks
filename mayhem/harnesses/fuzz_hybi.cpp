// A fixed, valid RFC 6455 (hybi v13) upgrade on /ws negotiating permessage-deflate, then the
// fuzz bytes as WebSocket frames: HybiPacketDecoder, masking, fragmentation, control frames,
// ZlibContext inflate on receive and deflate on the echo.
#include "server_driver.h"

static const std::string kPrefix =
    "GET /ws HTTP/1.1\r\n"
    "Host: localhost\r\n"
    "Upgrade: websocket\r\n"
    "Connection: Upgrade\r\n"
    "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
    "Sec-WebSocket-Version: 13\r\n"
    "Sec-WebSocket-Extensions: permessage-deflate; client_max_window_bits\r\n"
    "\r\n";

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    ssfuzz::runServer(kPrefix, data, size);
    return 0;
}
