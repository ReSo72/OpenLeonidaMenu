#include "ol_loader/request_file.hpp"

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <utility>

#include <unistd.h>

#include "ol_loader/files.hpp"
#include "ol_loader/log.hpp"

namespace ol::loader {

std::optional<TeleportRequest> parseRequest(std::string_view text) {
    constexpr size_t longest = 128;
    constexpr float mostAway = 20'000.0F;
    if (text.size() > longest) {
        return std::nullopt;
    }
    const std::string line(text);
    Vec3 place;
    char rest = 0;
    /* The last one is only read when there is too much. */
    const int read = std::sscanf(line.c_str(), "teleport %f %f %f %c", &place.x, &place.y, &place.z, &rest);
    const auto isNear = [](float value) { return std::isfinite(value) && std::fabs(value) <= mostAway; };
    if ((read != 2 && read != 3) || !isNear(place.x) || !isNear(place.y) || !isNear(place.z)) {
        return std::nullopt;
    }
    if (read == 2 && line.find_first_not_of("-+.0123456789eE \t\r\n", sizeof "teleport" - 1) != std::string::npos) {
        return std::nullopt;
    }
    return TeleportRequest{.place = place, .hasHeight = read == 3};
}

RequestFile::RequestFile(const Process &process, uint64_t box, std::string path)
    : process_(process), box_(box), path_(std::move(path)) {
    unlink(path_.c_str());
}

void RequestFile::poll() {
    if (access(path_.c_str(), F_OK) != 0) {
        return;
    }
    const std::string text = readFile(path_.c_str()).value_or("");
    unlink(path_.c_str());
    const std::optional<TeleportRequest> request = parseRequest(text);
    if (!request) {
        log("request: not understood");
        return;
    }
    const uint32_t hasHeight = request->hasHeight ? 1 : 0;
    const uint32_t count = count_ + 1;
    if (process_.write(box_ + offsetof(RequestBox, place), bytesOf(request->place)) &&
        process_.write(box_ + offsetof(RequestBox, hasHeight), bytesOf(hasHeight)) &&
        process_.write(box_ + offsetof(RequestBox, count), bytesOf(count))) {
        count_ = count;
        log("request: teleport");
    }
}

} // namespace ol::loader
