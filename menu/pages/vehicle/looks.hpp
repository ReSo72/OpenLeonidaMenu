#pragma once

#include "ol/ol.hpp"

struct VehicleLook {
    const char *name = ""; /* without that of the vehicle: "- Clean" for "Emerus - Clean", and none for "Emerus" */
    ol::VehicleVariant variant;
};

enum class LookFilter : uint8_t {
    All,
    Whole, /* the ones with every part */
};

/* A row for each look of a model, with its name and the look as context, and otherwise like `row`. Only one page with
 * looks is open at a time, so the next call writes over them. */
ol::List<const ol::Item> lookRows(uint64_t model, LookFilter filter, const ol::Item &row);
