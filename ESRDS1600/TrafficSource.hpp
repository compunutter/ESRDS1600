#pragma once

#include "Traffic.hpp"

#include <windows.h>

#include "EuroScopePlugIn.h"

namespace ESRDS1600
{

// Copies the aircraft within reach of the display.
Traffic CollectTraffic(EuroScopePlugIn::CPlugIn& plugin, const GeoPoint& centre);

} // namespace ESRDS1600
