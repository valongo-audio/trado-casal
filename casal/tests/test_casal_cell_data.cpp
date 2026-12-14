#include "check.h"

#include "CasalCellData.h"

#include <array>

TEST (casal_cell_data_gate_strip_and_contour_follow_the_gate)
{
    std::array<uint8_t, 32> gate {}, pitch {};
    for (int i = 0; i < 8; ++i)
        gate[(size_t) i] = (i % 2 == 0) ? 1 : 0;
    for (int i = 0; i < 8; ++i)
        pitch[(size_t) i] = (uint8_t) (10 + i);
    casal::ui::SongViewCell c;
    casal::ui::fillCellLanes (c, gate.data(), 8, pitch.data(), 8);
    CHECK (c.gateLen == 8);
    CHECK (c.gateBits == 0x55u);                 // steps 0, 2, 4, 6
    CHECK (c.contour.size() == 4);               // Pitch A where the Gate plays
    CHECK (c.contour[0] == 10 && c.contour[3] == 16);
}

TEST (casal_cell_data_contour_falls_back_to_every_step)
{
    std::array<uint8_t, 32> gate {}, pitch {};
    gate[0] = 1; // one hit only: a line of one point is no line
    for (int i = 0; i < 4; ++i)
        pitch[(size_t) i] = (uint8_t) (5 + i);
    casal::ui::SongViewCell c;
    casal::ui::fillCellLanes (c, gate.data(), 4, pitch.data(), 4);
    CHECK (c.contour.size() == 4);
}

TEST (casal_cell_data_clamps_lengths_and_handles_no_pitch)
{
    std::array<uint8_t, 32> gate {}, pitch {};
    gate.fill (1);
    casal::ui::SongViewCell c;
    casal::ui::fillCellLanes (c, gate.data(), 32, pitch.data(), 0);
    CHECK (c.gateLen == 16 && c.gateBits == 0xffffu); // the strip shows the first 16 steps
    CHECK (c.contour.empty());
    casal::ui::fillCellLanes (c, gate.data(), 0, pitch.data(), 99);
    CHECK (c.gateLen == 1 && c.contour.size() == 32);
}
