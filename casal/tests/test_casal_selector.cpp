#include "check.h"

#include "CasalSelectorMath.h"

TEST (casal_selector_arrows_walk_the_list_and_wrap)
{
    using casal::ui::steppedId;
    CHECK (steppedId (3, 10, 1) == 4 && steppedId (3, 10, -1) == 2);
    CHECK (steppedId (10, 10, 1) == 1 && steppedId (1, 10, -1) == 10); // wraps at both ends
    CHECK (steppedId (1, 1, 1) == 1 && steppedId (1, 1, -1) == 1);
}

TEST (casal_selector_arrows_with_nothing_chosen_go_to_an_end)
{
    using casal::ui::steppedId;
    CHECK (steppedId (0, 5, 1) == 1 && steppedId (0, 5, -1) == 5);
    CHECK (steppedId (9, 5, 1) == 1);                  // an id outside the list counts as nothing chosen
    CHECK (steppedId (1, 0, 1) == 0 && steppedId (0, 0, -1) == 0); // an empty list gives nothing to select
}
