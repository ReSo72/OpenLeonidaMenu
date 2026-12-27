#include "ol_loader/request_file.hpp"

#include <charconv>
#include <cmath>
#include <cstddef>
#include <span>
#include <utility>
#include <vector>

#include <unistd.h>

#include "ol_loader/files.hpp"
#include "ol_loader/log.hpp"

namespace ol::loader {

namespace {

std::vector<std::string_view> split(std::string_view text, std::string_view separators) {
    std::vector<std::string_view> parts;
    while (true) {
        const size_t start = text.find_first_not_of(separators);
        if (start == std::string_view::npos) {
            return parts;
        }
        text.remove_prefix(start);
        const size_t end = std::min(text.find_first_of(separators), text.size());
        parts.push_back(text.substr(0, end));
        text.remove_prefix(end);
    }
}

template <typename Number> bool readWhole(std::string_view text, Number &out) {
    const char *const end = text.data() + text.size();
    const auto [stop, error] = std::from_chars(text.data(), end, out);
    return error == std::errc() && stop == end;
}

/* The console's library has no from_chars for these. */
bool readDecimal(std::string_view text, double &out) {
    const std::string copy(text);
    char *stop = nullptr;
    out = std::strtod(copy.c_str(), &stop);
    return !copy.empty() && *stop == '\0' && std::isfinite(out);
}

bool readPlace(std::span<const std::string_view> parts, RequestBox &box) {
    constexpr double mostAway = 20'000.0;
    double numbers[3] = {};
    if (parts.size() != 2 && parts.size() != 3) {
        return false;
    }
    for (size_t i = 0; i < parts.size(); i++) {
        if (!readDecimal(parts[i], numbers[i]) || std::fabs(numbers[i]) > mostAway) {
            return false;
        }
    }
    box.kind = RequestKind::Teleport;
    box.hasHeight = parts.size() == 3 ? 1 : 0;
    box.place = {
        .x = static_cast<float>(numbers[0]), .y = static_cast<float>(numbers[1]), .z = static_cast<float>(numbers[2])};
    return true;
}

bool readSteps(std::string_view text, RequestBox &box) {
    if (text == "-") {
        return true;
    }
    const auto steps = split(text, ".");
    if (steps.empty() || steps.size() > RequestBox::mostSteps) {
        return false;
    }
    for (const std::string_view step : steps) {
        if (!readWhole(step, box.steps[box.stepCount++])) {
            return false;
        }
    }
    return true;
}

/* `parts` has the id, the page, the row, its key and the value. */
bool readRow(std::string_view word, std::span<const std::string_view> parts, RequestBox &box) {
    if (parts.size() < 2 || !readWhole(parts[0], box.id) || !readSteps(parts[1], box)) {
        return false;
    }
    if (word == "page") {
        box.kind = RequestKind::ShowPage;
        return parts.size() == 2 || (parts.size() == 3 && readWhole(parts[2], box.row));
    }
    const bool isSet = word == "set";
    box.kind = isSet ? RequestKind::SetRow : RequestKind::UseRow;
    return (isSet || word == "use") && parts.size() == (isSet ? 5 : 4) && readWhole(parts[2], box.row) &&
           readWhole(parts[3], box.label) && (!isSet || readDecimal(parts[4], box.value));
}

} // namespace

std::optional<RequestBox> parseRequest(std::string_view text) {
    constexpr size_t longest = 160;
    if (text.size() > longest) {
        return std::nullopt;
    }
    const auto parts = split(text, " \t\r\n");
    if (parts.empty()) {
        return std::nullopt;
    }
    RequestBox box = {};
    const auto rest = std::span(parts).subspan(1);
    const bool isGood = parts[0] == "teleport" ? readPlace(rest, box) : readRow(parts[0], rest, box);
    return isGood ? std::optional(box) : std::nullopt;
}

RequestFile::RequestFile(const Process &process, const Boxes &boxes, Paths paths)
    : process_(process), boxes_(boxes), paths_(std::move(paths)) {
    unlink(paths_.request.c_str());
    unlink(paths_.reply.c_str());
}

void RequestFile::poll() {
    passReply();
    passRequest();
}

void RequestFile::passRequest() {
    if (access(paths_.request.c_str(), F_OK) != 0) {
        return;
    }
    const std::string text = readFile(paths_.request.c_str()).value_or("");
    unlink(paths_.request.c_str());
    std::optional<RequestBox> request = parseRequest(text);
    if (!request) {
        log("request: not understood");
        return;
    }
    /* The core looks at the count, so that comes last. */
    request->count = count_;
    const uint32_t count = count_ + 1;
    if (process_.write(boxes_.request, bytesOf(*request)) &&
        process_.write(boxes_.request + offsetof(RequestBox, count), bytesOf(count))) {
        count_ = count;
        if (request->kind == RequestKind::Teleport) {
            log("request: teleport");
        }
    }
}

void RequestFile::passReply() {
    const auto readNumber = [this](size_t place) { return process_.read<uint32_t>(boxes_.reply + place); };
    const auto sequence = readNumber(offsetof(ReplyBox, sequence));
    const bool isWriting = (sequence.value_or(0) & 1U) != 0;
    if (!sequence || *sequence == replySeen_ || isWriting) {
        return;
    }
    const uint32_t length = readNumber(offsetof(ReplyBox, length)).value_or(0);
    if (length == 0 || length > ReplyBox::capacity) {
        return;
    }
    std::string text(length, '\0');
    const std::span bytes(reinterpret_cast<uint8_t *>(text.data()), text.size());
    if (!process_.readBytes(boxes_.reply + offsetof(ReplyBox, text), bytes) ||
        readNumber(offsetof(ReplyBox, sequence)) != sequence) {
        return; /* the next time will do */
    }
    replySeen_ = *sequence;
    if (!replaceFile(paths_.reply, text)) {
        log("request: could not write ", paths_.reply);
    }
}

} // namespace ol::loader
