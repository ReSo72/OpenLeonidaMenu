#include "check.hpp"

#include "ol/ol.hpp"
#include "vehicle/looks.hpp"

/* The rows for the looks of a vehicle. */

using namespace ol;

namespace {

/* Whether one of them is for this look. */
bool hasRow(List<const Item> rows, const char *name, const char *variant) {
    for (const Item &row : rows) {
        if (sameText(row.label(), name)) {
            return row.context<VehicleLook>().variant.variant == textKeyOf(variant);
        }
    }
    return false;
}

TEST(aLookHasTheNameOfItsVehicle) {
    const List<const Item> rows = lookRows(hashOf("emerus"), LookFilter::All, Action("", nullptr));
    CHECK_EQUAL(rows.size(), 17);
    CHECK(hasRow(rows, "Emerus", "emerus_base_spec_preset0"));
    CHECK(hasRow(rows, "Emerus - Clean", "emerus_clean"));
}

TEST(aLookWithANameOfItsOwnKeepsIt) {
    const List<const Item> rows = lookRows(hashOf("landstalker2"), LookFilter::All, Action("", nullptr));
    CHECK(hasRow(rows, "Capri 3 Stars", "landstalker2_police_main"));
}

TEST(wholeLooksAreWithoutTheOthers) {
    for (const Item &row : lookRows(hashOf("emerus"), LookFilter::Whole, Action("", nullptr))) {
        CHECK_EQUAL(row.context<VehicleLook>().variant.detail, VehicleVariant::whole);
    }
}

} // namespace
