#include "ol_loader/request_server.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <optional>

#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include "ol_loader/log.hpp"
#include "ol_version.hpp"

namespace ol::loader {

namespace {

constexpr size_t longestRequest = 4096;

/* For a client that stops in the middle. */
constexpr std::chrono::milliseconds networkPatience{1000};

/* Longer than CoreRequests waits for the request before. */
constexpr std::chrono::milliseconds queuePatience{1500};
constexpr std::chrono::milliseconds answerPatience{1000};

/* For a request that the core took just before it was withdrawn. */
constexpr std::chrono::milliseconds lastPatience{100};

bool setNonBlocking(int socket) {
    const int flags = fcntl(socket, F_GETFL, 0);
    return flags >= 0 && fcntl(socket, F_SETFL, flags | O_NONBLOCK) == 0;
}

bool wouldWait() {
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
}

bool isSameWord(std::string_view a, std::string_view b) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c; };
    return std::ranges::equal(a, b, {}, lower, lower);
}

std::string_view trim(std::string_view text) {
    const size_t start = text.find_first_not_of(" \t");
    return start == std::string_view::npos ? "" : text.substr(start, text.find_last_not_of(" \t") - start + 1);
}

/* The value of a header, without the spaces around it. */
std::optional<std::string_view> findHeader(std::string_view head, std::string_view name) {
    while (true) {
        const size_t lineEnd = head.find("\r\n");
        if (lineEnd == std::string_view::npos) {
            return std::nullopt;
        }
        head.remove_prefix(lineEnd + 2);
        const std::string_view line = head.substr(0, head.find("\r\n"));
        const size_t colon = line.find(':');
        if (colon != std::string_view::npos && isSameWord(line.substr(0, colon), name)) {
            return trim(line.substr(colon + 1));
        }
    }
}

/* A web page can reach this port too, also under a name of its own that leads here. Browsers tell with Origin or Host.
 */
bool isFromWebPage(std::string_view head) {
    const std::string_view host = findHeader(head, "Host").value_or("127.0.0.1");
    const std::string_view name = host.substr(0, host.find(':'));
    return findHeader(head, "Origin") || (name != "127.0.0.1" && !isSameWord(name, "localhost"));
}

std::string describeMenu() {
    return std::string(R"({"menu":")") + version::menuName + R"(","version":")" + version::menu + R"(","base":")" +
           version::base + R"(","api":1})";
}

} // namespace

RequestServer::RequestServer(CoreRequests &core, uint16_t port) : core_(core) {
    listener_ = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof address;
    auto *const place = reinterpret_cast<sockaddr *>(&address);
    constexpr int yes = 1;
    constexpr int mostWaiting = 8;
    if (listener_ >= 0 && setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes) == 0 &&
        setNonBlocking(listener_) && bind(listener_, place, size) == 0 && listen(listener_, mostWaiting) == 0 &&
        getsockname(listener_, place, &size) == 0) {
        port_ = ntohs(address.sin_port);
        log("request: listening on 127.0.0.1:", port_);
        return;
    }
    log("request: could not listen on port ", port, " (error ", errno, ")");
    if (listener_ >= 0) {
        ::close(listener_);
        listener_ = -1;
    }
}

RequestServer::~RequestServer() {
    close();
    if (listener_ >= 0) {
        ::close(listener_);
    }
}

void RequestServer::poll() {
    if (state_ == State::Idle) {
        accept();
    }
    if (state_ == State::Reading) {
        read();
    }
    if (state_ == State::Queued) {
        ask();
    }
    if (state_ == State::Asked || state_ == State::Withdrawn) {
        waitForAnswer();
    }
    if (state_ == State::Sending) {
        send();
    }
}

void RequestServer::accept() {
    if (listener_ < 0) {
        return;
    }
    client_ = ::accept(listener_, nullptr, nullptr);
    if (client_ < 0) {
        return;
    }
    if (!setNonBlocking(client_)) {
        close();
        return;
    }
    text_.clear();
    state_ = State::Reading;
    deadline_ = Clock::now() + networkPatience;
}

void RequestServer::read() {
    std::array<char, 1024> part;
    ssize_t size = 0;
    while ((size = recv(client_, part.data(), part.size(), 0)) > 0) {
        text_.append(part.data(), static_cast<size_t>(size));
        if (text_.size() > longestRequest) {
            refuse("413 Content Too Large", "The request is too long.");
            return;
        }
    }
    const bool isMoreToCome = size < 0 && wouldWait() && Clock::now() < deadline_;
    if (!handleWhatCame() && !isMoreToCome) {
        close();
    }
}

/* Returns false when the request is not complete. */
bool RequestServer::handleWhatCame() {
    constexpr std::string_view headEnd = "\r\n\r\n";
    const size_t end = text_.find(headEnd);
    if (end == std::string::npos) {
        return false;
    }
    const std::string_view head = std::string_view(text_).substr(0, end + 2);
    const std::string_view rest = std::string_view(text_).substr(end + headEnd.size());
    const std::string_view length = findHeader(head, "Content-Length").value_or("0");
    size_t bodySize = 0;
    const auto [stop, error] = std::from_chars(length.data(), length.data() + length.size(), bodySize);
    if (error != std::errc() || stop != length.data() + length.size() || findHeader(head, "Transfer-Encoding")) {
        refuse("400 Bad Request", "Send the request with its Content-Length.");
    } else if (bodySize > longestRequest) {
        refuse("413 Content Too Large", "The request is too long.");
    } else if (rest.size() < bodySize) {
        return false;
    } else {
        handle(head, rest.substr(0, bodySize));
    }
    return true;
}

void RequestServer::handle(std::string_view head, std::string_view body) {
    const std::string_view line = head.substr(0, head.find("\r\n"));
    const std::string_view method = line.substr(0, line.find(' '));
    const std::string_view after = line.substr(std::min(method.size() + 1, line.size()));
    const std::string_view path = after.substr(0, after.find(' '));
    const bool isRequest = path == "/request";
    if (isFromWebPage(head)) {
        refuse("403 Forbidden", "Web pages cannot use the menu.");
    } else if (!isRequest && path != "/") {
        refuse("404 Not Found", "There is only / and /request.");
    } else if (method != (isRequest ? "POST" : "GET")) {
        refuse("405 Method Not Allowed", isRequest ? "Use POST." : "Use GET.");
    } else if (!isRequest) {
        answer("200 OK", describeMenu());
    } else if (const auto request = parseRequest(body)) {
        request_ = *request;
        state_ = State::Queued;
        deadline_ = Clock::now() + queuePatience;
    } else {
        refuse("400 Bad Request", "The request was not understood.");
    }
}

void RequestServer::ask() {
    if (core_.isFree()) {
        ticket_ = core_.send(request_);
        if (ticket_ != 0) {
            state_ = State::Asked;
            deadline_ = Clock::now() + answerPatience;
            return;
        }
    }
    if (Clock::now() >= deadline_) {
        refuse("503 Service Unavailable", "The menu is busy.");
    }
}

void RequestServer::waitForAnswer() {
    if (const auto text = core_.answerTo(ticket_)) {
        answer("200 OK", *text);
    } else if (Clock::now() < deadline_) {
        return;
    } else if (state_ == State::Asked) {
        core_.withdraw(); /* so that it is not done after this said no */
        state_ = State::Withdrawn;
        deadline_ = Clock::now() + lastPatience;
    } else {
        refuse("503 Service Unavailable", "The game is paused or loading.");
    }
}

void RequestServer::answer(std::string_view status, std::string_view json) {
    std::string out = "HTTP/1.1 ";
    out.append(status).append("\r\nContent-Type: application/json\r\nContent-Length: ");
    out.append(std::to_string(json.size())).append("\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n");
    text_ = std::move(out.append(json));
    state_ = State::Sending;
    deadline_ = Clock::now() + networkPatience;
}

void RequestServer::refuse(std::string_view status, std::string_view problem) {
    answer(status, std::string(R"({"problem":")").append(problem).append("\"}"));
}

void RequestServer::send() {
    while (!text_.empty()) {
        const ssize_t size = ::send(client_, text_.data(), text_.size(), MSG_NOSIGNAL);
        if (size <= 0) {
            if (size == 0 || !wouldWait() || Clock::now() >= deadline_) {
                close();
            }
            return;
        }
        text_.erase(0, static_cast<size_t>(size));
    }
    close();
}

void RequestServer::close() {
    if (client_ >= 0) {
        ::close(client_);
        client_ = -1;
    }
    state_ = State::Idle;
}

} // namespace ol::loader
