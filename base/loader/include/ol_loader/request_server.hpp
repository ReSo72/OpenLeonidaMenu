#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

#include "ol_loader/core_requests.hpp"

namespace ol::loader {

/*
 * The same as RequestFile over HTTP, for programs on the console:
 *
 *     GET /            which menu this is
 *     POST /request    a line for parseRequest; the core's answer comes back
 *
 * Only the console itself can connect, and web pages that its browser shows are refused. It takes one connection at a
 * time and closes it after the answer. Nothing here waits, so poll it often.
 */
class RequestServer {
  public:
    static constexpr uint16_t usualPort = 8114;

    /* With port 0 the system picks one. */
    explicit RequestServer(CoreRequests &core, uint16_t port = usualPort);
    ~RequestServer();
    RequestServer(const RequestServer &) = delete;
    RequestServer &operator=(const RequestServer &) = delete;

    void poll();

    /* 0 when it could not be opened. */
    [[nodiscard]] uint16_t port() const { return port_; }

  private:
    using Clock = std::chrono::steady_clock;
    enum class State : uint8_t { Idle, Reading, Queued, Asked, Withdrawn, Sending };

    void accept();
    void read();
    [[nodiscard]] bool handleWhatCame();
    void handle(std::string_view head, std::string_view body);
    void ask();
    void waitForAnswer();
    void answer(std::string_view status, std::string_view json);
    void refuse(std::string_view status, std::string_view problem);
    void send();
    void close();

    CoreRequests &core_;
    int listener_ = -1;
    int client_ = -1;
    uint16_t port_ = 0;
    State state_ = State::Idle;
    Clock::time_point deadline_;
    std::string text_; /* what came in, then what goes out */
    RequestBox request_ = {};
    uint32_t ticket_ = 0;
};

} // namespace ol::loader
