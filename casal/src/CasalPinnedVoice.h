#pragma once

// A pinned voice  outlives the song it was taken from, and a voice names its voicing, strum and passing chord by their place in the
// library's tables, which another song can fill differently. Before the library changes, the pin takes its blocks along: it gets the
// place of the same content in the new tables, and a block they lack is added to them. Message thread only (allocates).
#include "CasalBlocks.h"
#include "CasalPattern.h"

namespace casal
{
struct CarriedVoice
{
    std::shared_ptr<const Library> library; // `to`, or `to` with the blocks the pin brought
    VoiceLock pin;                          // with the places of its blocks in `library`
};

inline CarriedVoice carryPinnedVoice (VoiceLock pin, const Library& from, std::shared_ptr<const Library> to)
{
    if (! pin.on || to == nullptr || to.get() == &from)
        return { to, pin };

    // `none` is what a strum or a passing chord of 0 means: those two are one past their place in the table.
    const auto carry = [&] (blocks::Kind kind, int& value, int none)
    {
        const int at = value - none;
        const auto& had = blocks::namesOf (kind, from.music);
        if (at < 0 || at >= had.size)
            return;
        const auto block = blocks::blockOf (kind, from.music, from.qualities, at);
        // The same key with the same content first: two entries can say the same under two names.
        if (const int same = blocks::namesOf (kind, to->music).indexOf (had.id[(size_t) at]);
            same >= 0 && blocks::signature (kind, blocks::blockOf (kind, to->music, to->qualities, same)) == blocks::signature (kind, block))
        {
            value = same + none;
            return;
        }
        if (const auto id = blocks::idOfContent (kind, to->music, to->qualities, block); id.isNotEmpty())
        {
            value = blocks::namesOf (kind, to->music).indexOf (id.toStdString()) + none;
            return;
        }

        value = 0; // what stays if the new tables cannot take it: the first voicing, no strum, no passing chord
        auto data = to->custom.isEmpty() ? juce::var (new juce::DynamicObject()) : juce::JSON::parse (to->custom);
        if (data.getDynamicObject() == nullptr)
            return;
        const auto add = [&data] (const char* table, const juce::var& entry)
        {
            auto list = data.getProperty (table, juce::var (juce::Array<juce::var>()));
            if (auto* array = list.getArray())
            {
                array->add (entry);
                data.getDynamicObject()->setProperty (table, list);
            }
        };
        if (kind == blocks::PassingKind) // its chord quality may be one only the old song had
            if (const auto quality = block["quality"].toString(); quality != "same" && quality != "auto" && to->qualities.indexOf (quality.toStdString()) < 0)
                add ("qualities", blocks::customEntry (from, "qualities", quality));
        std::set<juce::String> taken;
        const auto& names = blocks::namesOf (kind, to->music);
        for (int i = 0; i < names.size; ++i)
            taken.insert (juce::String (names.id[(size_t) i]));
        const auto id = blocks::freshId (block["name"].toString(), taken);
        auto entry = juce::JSON::parse (juce::JSON::toString (block, true));
        entry.getDynamicObject()->setProperty ("id", id);
        entry.getDynamicObject()->setProperty ("category", "song");
        add (blocks::kKindKeys[kind], entry);
        if (auto built = buildLibrary (juce::JSON::toString (data, true)))
        {
            to = built;
            value = blocks::namesOf (kind, to->music).indexOf (id.toStdString()) + none;
        }
    };
    carry (blocks::VoicingKind, pin.voicing, 0);
    carry (blocks::StrumKind, pin.strum, 1);
    carry (blocks::PassingKind, pin.passing, 1);
    return { to, pin };
}
} // namespace casal
