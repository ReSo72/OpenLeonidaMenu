#include "vehicle/vehicle.hpp"

#include "common/game_lists.hpp"
#include "vehicle/looks.hpp"

using namespace ol;

namespace {

constexpr int32_t mostVehicles = 80; /* in one group */

List<const CatalogGroup> groups;
const CatalogGroup *shownGroup;
VehicleModel shownModel;

Item groupItems[vehicleKinds];
Page groupPages[vehicleKinds];
Item vehicleItems[mostVehicles];
Page vehiclePages[mostVehicles];

int32_t shownVehicles(const CatalogGroup &group) {
    return clamp(group.entries.size(), 0, mostVehicles);
}

void spawn(const Item &item) {
    spawnVehicle(shownModel, item.context<VehicleLook>().variant);
}

void openVehicle(const Page &page) {
    const auto index = static_cast<int32_t>(&page - vehiclePages);
    const CatalogEntry &entry = shownGroup->entries[index];
    shownModel = vehicleOf(entry);
    vehiclePages[index].items = lookRows(entry.id, LookFilter::All, Action("", spawn).needs(needs<vehicleNeeds>));
}

void openGroup(const Page &page) {
    shownGroup = &groups[static_cast<int32_t>(&page - groupPages)];
    for (int32_t i = 0; i < shownVehicles(*shownGroup); i++) {
        const CatalogEntry &entry = shownGroup->entries[i];
        vehiclePages[i] = {.title = entry.name, .opened = openVehicle};
        vehicleItems[i] = Submenu(entry.name, vehiclePages[i]).with(&entry);
    }
}

void openGroups(const Page & /*page*/) {
    groups = vehicleGroups();
    for (int32_t i = 0; i < groups.size(); i++) {
        const CatalogGroup &group = groups[i];
        groupPages[i] = {
            .title = group.name,
            .items = {vehicleItems, shownVehicles(group)},
            .opened = openGroup,
            .picture = [](const Item &item) { return item.context<CatalogEntry>().picture; },
        };
        groupItems[i] = Submenu(group.name, groupPages[i]).icon(group.icon);
    }
}

} // namespace

const Page looksPage = {.title = "Game Ready Vehicles", .items = groupItems, .opened = openGroups};
