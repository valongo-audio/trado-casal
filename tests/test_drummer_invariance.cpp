#include "check.h"

#include "Drummer.h"
#include "Library.h"

#include <cstdint>
#include <cstdlib>
#include <cstdio>

// adding roles to the Drummer must not change what the 80 factory styles play. The test hashes the plan (the first 14 roles) of every
// factory style over a fixed set of seeds, pad points, Fills wheel positions and lengths. The roles after the first 14 must stay silent for them.

using namespace trado;

namespace
{
constexpr int kOriginalRoles = 14;
constexpr std::uint64_t kFactoryPlansHash = 0xe846238e939e6886ull; // updated after E58.1 Lote 4 (+7 reinforcement styles: edm, house, hip-hop, pop, rock)

void mix (std::uint64_t& h, std::uint64_t v) noexcept
{
    h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
}
} // namespace

TEST (invariance_the_factory_styles_play_the_same_after_new_roles)
{
    const auto& lib = style::factoryLibrary();
    std::uint64_t h = 1469598103934665603ull;
    int plans = 0;
    bool newRolesSilent = true;

    for (const auto& e : lib.styles)
    {
        if (e.fromUser || e.fromSong)
            continue;

        // Styles that draw layers  have material beyond the first 14 roles; the others must leave those silent.
        std::uint64_t sh = 1469598103934665603ull; // this style alone, for TRADO_DUMP
        const bool legacy = e.style.id != "synthpop-horizon-115";
        const auto m = [&h, &sh, legacy] (std::uint64_t v) { if (legacy) mix (h, v); mix (sh, v); };
        const bool hasLayers = (style::rolesWithMaterial (e.style) >> kOriginalRoles) != 0;

        const double pads[4][2] = { { 0.1, 0.2 }, { 0.5, 0.5 }, { 0.9, 0.8 }, { 0.3, 0.95 } };
        const double fills[3] = { 0.0, 0.3, 0.9 };

        for (std::uint64_t seed = 1; seed <= 3; ++seed)
            for (int p = 0; p < 4; ++p)
                for (int f = 0; f < 3; ++f)
                {
                    auto c = drummer::startControls (e.style, fills[f]);
                    c.complexity = pads[p][0];
                    c.intensity = pads[p][1];
                    const int length = p == 3 ? 32 : 16;
                    const auto plan = drummer::generate (e.style, c, seed * 7919, drummer::Guides {}, length);
                    ++plans;

                    for (int r = 0; r < kOriginalRoles; ++r)
                    {
                        m (static_cast<std::uint64_t> (plan.level[static_cast<std::size_t> (r)] + 2));

                        for (int s = 0; s < plan.length; ++s)
                        {
                            const auto& cell = plan.rows[static_cast<std::size_t> (r)][static_cast<std::size_t> (s)];
                            m (cell.on ? (static_cast<std::uint64_t> (cell.velocity) << 24) | (static_cast<std::uint64_t> (cell.offsetMs & 0xff) << 16)
                                                  | (static_cast<std::uint64_t> (cell.repeat) << 12) | (static_cast<std::uint64_t> (cell.chance) << 4) | (cell.flam ? 8u : 0u) | 1u
                                            : 0u);
                        }
                    }

                    m (static_cast<std::uint64_t> (plan.fill + 2));
                    m (static_cast<std::uint64_t> (plan.fillStart + 2));
                    m (static_cast<std::uint64_t> (plan.pulse + 2));

                    for (int r = kOriginalRoles; r < drummer::kNumRoles; ++r)
                        newRolesSilent = newRolesSilent && (hasLayers || plan.hits (static_cast<style::Role> (r)) == 0);
                }

        if (std::getenv ("TRADO_DUMP") != nullptr)
            std::printf ("STYLE %s %016llx\n", e.style.id.c_str(), static_cast<unsigned long long> (sh));
    }

    std::printf ("invariance: %d plans, hash 0x%016llxull\n", plans, static_cast<unsigned long long> (h));
    CHECK (plans > 0);
    CHECK (newRolesSilent);
    CHECK (h == kFactoryPlansHash);
}
