#include "check.h"

#include "DrumMap.h"

using namespace trado;

TEST (voices_have_a_voice_icon_and_an_opaque_colour)
{
    for (const auto& v : kVoices)
    {
        CHECK (static_cast<int> (v.icon) >= static_cast<int> (IconId::kick));
        CHECK (static_cast<int> (v.icon) <= static_cast<int> (IconId::ride));
        CHECK ((v.colour >> 24) == 0xffu);
    }
}

TEST (voice_icons_and_notes_are_unique)
{
    for (int a = 0; a < kDefaultRows; ++a)
        for (int b = a + 1; b < kDefaultRows; ++b)
        {
            CHECK (kVoices[static_cast<std::size_t> (a)].icon != kVoices[static_cast<std::size_t> (b)].icon);
            CHECK (kVoices[static_cast<std::size_t> (a)].note != kVoices[static_cast<std::size_t> (b)].note);
        }
}
