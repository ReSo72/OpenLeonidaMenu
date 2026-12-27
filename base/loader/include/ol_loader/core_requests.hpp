#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

#include "core/request_box.hpp"
#include "ol_loader/process.hpp"

namespace ol::loader {

/*
 * One line of text, with x, y and the height, or with the rows that lead to a page such as 0.3.1, or - for the first
 * page:
 *
 *     teleport <x> <y> [<height>]
 *     page <id> <rows> [<first row to show>]
 *     use <id> <rows> <row> <key>
 *     set <id> <rows> <row> <key> <value>
 *
 * Nothing for any other text, or a place far outside of the map. The count is not set.
 */
std::optional<RequestBox> parseRequest(std::string_view text);

/* Hands requests of other programs to the core, one at a time, and gets its answers. */
class CoreRequests {
  public:
    struct Boxes {
        uint64_t request = 0;
        uint64_t reply = 0;
    };

    /* The core answers in the same frame, but it does not run in the pause menu. */
    static constexpr std::chrono::milliseconds usualPatience{1000};

    CoreRequests(const Process &process, const Boxes &boxes, std::chrono::milliseconds patience = usualPatience)
        : process_(process), boxes_(boxes), patience_(patience) {}

    /* Whether the last request is answered, or has waited too long. */
    [[nodiscard]] bool isFree() const;

    /* Replaces a request that the core has not seen yet. Returns a ticket for the answer, or 0 when it failed. */
    uint32_t send(RequestBox request);

    /* The answer as JSON, when it is there and no other request was answered since. */
    [[nodiscard]] std::optional<std::string> answerTo(uint32_t ticket) const;

    /* The core will not do the last request any more, unless it did already. */
    void withdraw();

  private:
    using Clock = std::chrono::steady_clock;

    [[nodiscard]] std::optional<uint32_t> readNumber(size_t place) const;

    Process process_;
    Boxes boxes_;
    std::chrono::milliseconds patience_;
    Clock::time_point waitsUntil_;
    uint32_t count_ = 0;
};

} // namespace ol::loader
