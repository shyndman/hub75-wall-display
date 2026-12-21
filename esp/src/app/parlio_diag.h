// PARLIO/AXI-GDMA register sampling and PCNT CLK/LAT/OE pulse diagnostics.
#pragma once

#include <cstdint>

namespace parlio_diag {

void setup();
void sample_and_log(uint32_t underrun_count);

}  // namespace parlio_diag
