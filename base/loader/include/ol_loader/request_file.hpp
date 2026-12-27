#pragma once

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

/* Lets other programs on the console use the menu: they leave a file, the core gets what is in it, and its answer goes
 * into another file. */
class RequestFile {
  public:
    struct Boxes {
        uint64_t request = 0;
        uint64_t reply = 0;
    };

    struct Paths {
        std::string request;
        std::string reply;
    };

    /* Files from before the menu was there are dropped. */
    RequestFile(const Process &process, const Boxes &boxes, Paths paths);

    void poll();

  private:
    void passRequest();
    void passReply();

    Process process_;
    Boxes boxes_;
    Paths paths_;
    uint32_t count_ = 0;
    uint32_t replySeen_ = 0;
};

} // namespace ol::loader
