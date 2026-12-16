// Shared driver for the seasocks socket harnesses.
//
// seasocks reads untrusted data only as bytes on an accepted socket. Each input gets a fresh,
// fully configured seasocks::Server listening on a per-process unix socket (public API:
// startListeningUnix + poll(0), single-threaded); the harness connects as a client, writes a
// fixed protocol prefix (if any) followed by the fuzz bytes, and pumps poll(0) while draining
// the server's replies. Nothing survives an input except the static-file directory, which is
// created once in TMPDIR and only ever read by the server.
#pragma once

#include "seasocks/IgnoringLogger.h"
#include "seasocks/PageHandler.h"
#include "seasocks/Request.h"
#include "seasocks/Response.h"
#include "seasocks/Server.h"
#include "seasocks/WebSocket.h"
#include "seasocks/util/CrackedUri.h"

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

namespace ssfuzz {

using namespace seasocks;

// Echoes every WebSocket message back, so the send paths (hybi framing, permessage-deflate
// compression, hixie framing) run on fuzz-derived data too.
struct EchoHandler : WebSocket::Handler {
    void onConnect(WebSocket*) override {
    }
    void onData(WebSocket* c, const char* d) override {
        c->send(d);
    }
    void onData(WebSocket* c, const uint8_t* d, size_t n) override {
        c->send(d, n);
    }
    void onDisconnect(WebSocket*) override {
    }
};

// An application page handler under /api: parses the URI with CrackedUri and echoes a query
// parameter plus the request body (POST content) back.
struct ApiHandler : PageHandler {
    std::shared_ptr<Response> handle(const Request& r) override {
        const auto& uri = r.getRequestUri();
        if (uri.rfind("/api", 0) != 0)
            return Response::unhandled();
        try {
            CrackedUri u(uri);
            std::string body = u.queryParam("q");
            body.append(reinterpret_cast<const char*>(r.content()), r.contentLength());
            return Response::textResponse(body);
        } catch (const std::exception&) {
            // CrackedUri's documented contract: it throws on malformed percent-escapes.
            return Response::error(ResponseCode::BadRequest, "bad uri");
        }
    }
};

inline const char* tmpDir() {
    const char* t = getenv("TMPDIR");
    return (t && *t) ? t : "/tmp";
}

// A small static tree for sendStaticData (Range parsing, ETag/If-Modified-Since, gzip).
inline const std::string& staticDir() {
    static std::string dir = [] {
        std::string tmpl = std::string(tmpDir()) + "/ss-static-XXXXXX";
        char* d = mkdtemp(&tmpl[0]);
        if (!d)
            abort();
        std::string base(d);
        auto put = [&](const char* name, const std::string& content) {
            std::string p = base + "/" + name;
            FILE* f = fopen(p.c_str(), "wb");
            if (!f)
                abort();
            fwrite(content.data(), 1, content.size(), f);
            fclose(f);
        };
        put("index.html", "<html><body>hello seasocks</body></html>\n");
        std::string big;
        for (int i = 0; i < 400; i++)
            big += "0123456789abcdefghijklmnopqrstuvwxyz\n";
        put("data.txt", big);
        put("style.css", "body { color: red; }\n");
        put("app.js", "console.log('x');\n");
        std::string sub = base + "/sub";
        mkdir(sub.c_str(), 0755);
        put("sub/index.html", "<p>sub</p>\n");
        return base;
    }();
    return dir;
}

inline void drain(int fd) {
    char buf[65536];
    while (read(fd, buf, sizeof buf) > 0) {
    }
}

inline void pump(Server& server, int fd, int rounds) {
    for (int i = 0; i < rounds; i++) {
        server.poll(0);
        drain(fd);
    }
}

// Write all of `data` to the client socket, pumping the server whenever the socket buffer fills.
inline bool writeAll(Server& server, int fd, const uint8_t* data, size_t size) {
    size_t off = 0;
    int stalls = 0;
    while (off < size) {
        // MSG_NOSIGNAL: the server may close first; a SIGPIPE here would be a harness artifact.
        ssize_t n = send(fd, data + off, size - off, MSG_NOSIGNAL);
        if (n > 0) {
            off += static_cast<size_t>(n);
            stalls = 0;
        } else {
            // EAGAIN (buffer full) or the server closed the connection.
            if (++stalls > 64)
                return false;
        }
        pump(server, fd, 1);
    }
    return true;
}

// `firstChunk` > 0 delivers the first bytes of the fuzz data as a separate write (a real client's
// TCP segmentation), e.g. the hixie key3, which seasocks consumes on its own.
inline void runServer(const std::string& prefix, const uint8_t* data, size_t size, size_t firstChunk = 0) {
    char path[108];
    snprintf(path, sizeof path, "%s/ss-fuzz-%d.sock", tmpDir(), static_cast<int>(getpid()));
    unlink(path);

    Server server(std::make_shared<IgnoringLogger>());
    server.setPerMessageDeflateEnabled(true);
    server.setHttpCompressionEnabled(true);
    server.setStaticPath(staticDir().c_str());
    server.addWebSocketHandler("/ws", std::make_shared<EchoHandler>());
    server.addPageHandler(std::make_shared<ApiHandler>());
    if (!server.startListeningUnix(path)) {
        unlink(path);
        return;
    }

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        unlink(path);
        return;
    }
    sockaddr_un sa{};
    sa.sun_family = AF_UNIX;
    strncpy(sa.sun_path, path, sizeof(sa.sun_path) - 1);
    if (connect(fd, reinterpret_cast<sockaddr*>(&sa), sizeof sa) != 0) {
        close(fd);
        unlink(path);
        return;
    }
    fcntl(fd, F_SETFL, O_NONBLOCK);
    pump(server, fd, 1); // accept

    bool ok = true;
    if (!prefix.empty()) {
        ok = writeAll(server, fd, reinterpret_cast<const uint8_t*>(prefix.data()), prefix.size());
        pump(server, fd, 2);
    }
    if (ok && firstChunk > 0 && size > firstChunk) {
        ok = writeAll(server, fd, data, firstChunk);
        pump(server, fd, 2);
        data += firstChunk;
        size -= firstChunk;
    }
    if (ok)
        writeAll(server, fd, data, size);
    pump(server, fd, 3);
    shutdown(fd, SHUT_WR);
    pump(server, fd, 3);
    close(fd);
    server.poll(0);
    unlink(path);
}

} // namespace ssfuzz
