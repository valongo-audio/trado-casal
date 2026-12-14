#include "check.h"

#include "NoteNames.h"

using namespace trado;

TEST (note_names_studio_one_convention)
{
    CHECK (noteName (36) == "C1");
    CHECK (noteName (37) == "C#1");
    CHECK (noteName (60) == "C3");
    CHECK (noteName (0) == "C-2");
    CHECK (noteName (127) == "G8");
    CHECK (noteName (-1) == "-");
    CHECK (noteName (128) == "-");
}

TEST (note_parse_round_trips_every_note)
{
    for (int n = 0; n <= 127; ++n)
        CHECK (parseNote (noteName (n)) == n);
}

TEST (note_parse_accepts_flats_numbers_and_spaces)
{
    CHECK (parseNote ("c1") == 36);
    CHECK (parseNote (" C#1 ") == 37);
    CHECK (parseNote ("Db1") == 37);
    CHECK (parseNote ("B1") == 47);
    CHECK (parseNote ("36") == 36);
    CHECK (parseNote ("127") == 127);
}

TEST (note_parse_rejects_garbage)
{
    CHECK (parseNote ("") == -1);
    CHECK (parseNote ("H1") == -1);
    CHECK (parseNote ("C") == -1);
    CHECK (parseNote ("C#") == -1);
    CHECK (parseNote ("128") == -1);
    CHECK (parseNote ("G9") == -1);   // 135
    CHECK (parseNote ("Cb-2") == -1); // -1
    CHECK (parseNote ("C1x") == -1);
    CHECK (parseNote ("1000") == -1);
}
