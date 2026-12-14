#include "check.h"

#include "CasalWindowSize.h"

TEST (casal_window_default_width_follows_the_screen)
{
    using namespace casal::windowsize;
    CHECK (startWidth (0, 2560) == 1640 && startWidth (0, 1920) == 1640 && startWidth (0, 1640) == 1640);
    CHECK (startWidth (0, 1512) == 1260 && startWidth (0, 1440) == 1260 && startWidth (0, 1000) == 1260); // narrower: the old width
    CHECK (startWidth (0, 0) == 1640);                                                                       // screen not known
}

TEST (casal_window_remembered_width_is_kept_within_limits_and_the_screen)
{
    using namespace casal::windowsize;
    CHECK (startWidth (1500, 2560) == 1500 && startWidth (1260, 2560) == 1260 && startWidth (2000, 2560) == 2000);
    CHECK (startWidth (3000, 2560) == 2000);  // never above the maximum
    CHECK (startWidth (1900, 1700) == 1700);  // nor wider than this screen
    CHECK (startWidth (1900, 1100) == 1260);  // ... but never below the minimum
    CHECK (startWidth (900, 2560) == 1640);   // a value below the minimum is not a width the user chose: default
}
