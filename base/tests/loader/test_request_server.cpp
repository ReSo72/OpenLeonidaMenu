#include "check.hpp"

#include "ol_loader/request_server.hpp"

#include <algorithm>
#include <chrono>
#include <string>
#include <string_view>
#include <thread>

#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

using namespace ol;
using namespace ol::loader;

namespace {

using Clock = std::chrono::steady_clock;

struct Client {
    int socket = -1;

    explicit Client(uint16_t port) : socket(::socket(AF_INET, SOCK_STREAM, 0)) {
        sockaddr_in address = {};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        CHECK_EQUAL(connect(socket, reinterpret_cast<sockaddr *>(&address), sizeof address), 0);
    }
    ~Client() { ::close(socket); }
    Client(const Client &) = delete;
    Client &operator=(const Client &) = delete;

    void send(std::string_view text) const {
        CHECK_EQUAL(::send(socket, text.data(), text.size(), MSG_NOSIGNAL), static_cast<ssize_t>(text.size()));
    }
};

/* The game with its menu, and the loader. */
struct Console {
    RequestBox box = {};
    ReplyBox reply = {};
    CoreRequests core{Process(1),
                      {.request = reinterpret_cast<uint64_t>(&box), .reply = reinterpret_cast<uint64_t>(&reply)}};
    RequestServer server{core, 0};
    std::string text = R"({"id":1,"problem":""})";
    bool isPaused = false;
    uint32_t seen = 0;
    int32_t uses = 0;

    void step() {
        server.poll();
        if (isPaused || box.count == seen) {
            return;
        }
        seen = box.count;
        if (box.kind == RequestKind::Nothing) {
            return;
        }
        uses += box.kind == RequestKind::UseRow ? 1 : 0;
        reply.length = static_cast<uint32_t>(text.size());
        std::ranges::copy(text, reply.text);
        reply.request = seen;
        reply.sequence = reply.sequence + 2;
    }

    /* All that comes until the connection closes. */
    std::string finish(const Client &client) {
        std::string all;
        const auto end = Clock::now() + std::chrono::seconds(5);
        while (Clock::now() < end) {
            step();
            char part[4096];
            const ssize_t size = recv(client.socket, part, sizeof part, MSG_DONTWAIT);
            if (size == 0) {
                return all;
            }
            if (size > 0) {
                all.append(part, static_cast<size_t>(size));
            } else {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
        return "it never closed";
    }

    std::string ask(std::string_view text) {
        const Client client(server.port());
        client.send(text);
        return finish(client);
    }
};

std::string post(std::string_view body, std::string_view headers = "Host: 127.0.0.1:8114\r\n") {
    return std::string("POST /request HTTP/1.1\r\n")
        .append(headers)
        .append("content-length: ")
        .append(std::to_string(body.size()))
        .append("\r\n\r\n")
        .append(body);
}

bool isStatus(const std::string &reply, std::string_view status) {
    return reply.starts_with(std::string("HTTP/1.1 ").append(status));
}

} // namespace

TEST(tellsWhichMenuItIs) {
    Console console;
    CHECK(console.server.port() != 0);
    const std::string reply = console.ask("GET / HTTP/1.1\r\nHost: localhost:8114\r\n\r\n");
    CHECK(isStatus(reply, "200"));
    CHECK(reply.find(R"("api":1})") != std::string::npos);
    CHECK_EQUAL(console.box.count, 0U);
}

TEST(answersOverHttp) {
    Console console;
    CHECK(console.ask(post("page 1 0.3")).ends_with("\r\n\r\n" + console.text));
    CHECK(console.box.kind == RequestKind::ShowPage);
    CHECK_EQUAL(console.box.stepCount, 2);
    console.text = std::string(ReplyBox::capacity, 'x'); /* the longest one */
    CHECK(console.ask(post("use 2 0.3 5 77\n")).ends_with("\r\n\r\n" + console.text));
    CHECK_EQUAL(console.uses, 1);
}

TEST(takesARequestInPieces) {
    Console console;
    const Client client(console.server.port());
    const std::string whole = post("teleport 1 2 3");
    for (const char letter : whole) {
        client.send({&letter, 1});
        console.step();
    }
    CHECK(isStatus(console.finish(client), "200"));
    CHECK_EQUAL(console.box.place.z, 3.0F);
}

TEST(answersAClientThatSendsNothingMore) {
    Console console;
    const Client client(console.server.port());
    client.send(post("page 1 -"));
    CHECK_EQUAL(shutdown(client.socket, SHUT_WR), 0);
    CHECK(isStatus(console.finish(client), "200"));
}

TEST(takesSeveralClientsInTurn) {
    Console console;
    const Client first(console.server.port());
    const Client second(console.server.port());
    second.send(post("page 2 -"));
    first.send(post("page 1 -"));
    CHECK(isStatus(console.finish(first), "200"));
    CHECK(isStatus(console.finish(second), "200"));
    CHECK_EQUAL(console.box.count, 2U);
}

TEST(refusesBadRequests) {
    Console console;
    CHECK(isStatus(console.ask(post("dance")), "400"));
    CHECK(isStatus(console.ask(post("")), "400"));
    CHECK(isStatus(console.ask("POST /request HTTP/1.1\r\nContent-Length: -1\r\n\r\n"), "400"));
    CHECK(isStatus(console.ask("POST /request HTTP/1.1\r\nContent-Length: 5x\r\n\r\n"), "400"));
    CHECK(isStatus(console.ask("POST /request HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n"), "400"));
    CHECK(isStatus(console.ask("POST /request HTTP/1.1\r\nContent-Length: 99999\r\n\r\n"), "413"));
    CHECK(isStatus(console.ask("GET /request HTTP/1.1\r\n\r\n"), "405"));
    CHECK(isStatus(console.ask("GET /other HTTP/1.1\r\n\r\n"), "404"));
    CHECK(isStatus(console.ask("\r\n\r\n"), "404"));
    CHECK_EQUAL(console.box.count, 0U);
}

TEST(refusesWebPages) {
    Console console;
    CHECK(isStatus(console.ask(post("page 1 -", "Host: 127.0.0.1:8114\r\nORIGIN: http://example.com\r\n")), "403"));
    CHECK(isStatus(console.ask(post("page 1 -", "Host: example.com:8114\r\n")), "403"));
    CHECK_EQUAL(console.box.count, 0U);
}

TEST(withdrawsWhatAPausedGameDidNotTake) {
    Console console;
    console.isPaused = true;
    CHECK(isStatus(console.ask(post("use 1 0 5 77")), "503"));
    console.isPaused = false;
    console.step();
    CHECK_EQUAL(console.uses, 0);
    CHECK(isStatus(console.ask(post("use 1 0 5 77")), "200"));
    CHECK_EQUAL(console.uses, 1);
}

TEST(dropsAClientThatStops) {
    Console console;
    const Client silent(console.server.port());
    silent.send("POST /request HT");
    const Client next(console.server.port());
    next.send(post("page 1 -"));
    CHECK(isStatus(console.finish(next), "200"));
    {
        const Client gone(console.server.port());
    }
    CHECK(isStatus(console.ask(post("page 1 -")), "200"));
}
