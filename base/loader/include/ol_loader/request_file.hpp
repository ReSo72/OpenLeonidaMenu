#pragma once

#include <string>

#include "ol_loader/core_requests.hpp"

namespace ol::loader {

/* Lets other programs on the console use the menu: they leave a file, the core gets what is in it, and its answer goes
 * into another file. */
class RequestFile {
  public:
    struct Paths {
        std::string request;
        std::string reply;
    };

    /* Files from before the menu was there are dropped. */
    RequestFile(CoreRequests &core, Paths paths);

    void poll();

  private:
    void passRequest();
    void passReply();

    CoreRequests &core_;
    Paths paths_;
    uint32_t ticket_ = 0;
};

} // namespace ol::loader
