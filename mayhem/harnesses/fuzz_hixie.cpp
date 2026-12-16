// A fixed hixie-76 upgrade on /ws (Sec-WebSocket-Version: 0 selects the hixie branch in
// Connection::handlePageRequest), then the fuzz bytes as key3 + hixie frames:
// handleWebSocketKey3 (md5 challenge), handleHixieWebSocket framing and the hixie send path.
#include "server_driver.h"

static const std::string kPrefix =
    "GET /ws HTTP/1.1\r\n"
    "Host: localhost\r\n"
    "Upgrade: WebSocket\r\n"
    "Connection: Upgrade\r\n"
    "Origin: http://localhost\r\n"
    "Sec-WebSocket-Version: 0\r\n"
    "Sec-WebSocket-Key1: 4 @1  46546xW%0l 1 5\r\n"
    "Sec-WebSocket-Key2: 12998 5 Y3 1  .P00\r\n"
    "\r\n";

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    // The 8-byte key3 goes in its own write: Connection::handleWebSocketKey3 does not re-dispatch
    // frame bytes that arrive in the same read as the key.
    ssfuzz::runServer(kPrefix, data, size, 8);
    return 0;
}
