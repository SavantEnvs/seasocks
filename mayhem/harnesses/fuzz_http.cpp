// Raw bytes on one connection to a real seasocks::Server: HTTP request line + headers
// (Connection::handleHeaders/processHeaders, HeaderMap, PageRequest incl. Content-Length),
// POST body buffering, the /api page handler, static files with Range parsing and gzip,
// embedded content, OPTIONS, and the WebSocket upgrade handshakes on /ws.
#include "server_driver.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    ssfuzz::runServer(std::string(), data, size);
    return 0;
}
