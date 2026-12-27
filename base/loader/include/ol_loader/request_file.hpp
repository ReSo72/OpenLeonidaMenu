#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "core/request_box.hpp"
#include "ol_loader/process.hpp"

namespace ol::loader {

struct TeleportRequest {
    Vec3 place;
    bool hasHeight = false;
};

/* "teleport x y" or "teleport x y z". Nothing for any other text, or a place far outside of the map. */
std::optional<TeleportRequest> parseRequest(std::string_view text);

/* Lets other programs on the console teleport the player: they leave a file, and the core gets what is in it. */
class RequestFile {
  public:
    /* A file from before the menu was there is dropped. */
    RequestFile(const Process &process, uint64_t box, std::string path);

    void poll();

  private:
    Process process_;
    uint64_t box_;
    std::string path_;
    uint32_t count_ = 0;
};

} // namespace ol::loader
