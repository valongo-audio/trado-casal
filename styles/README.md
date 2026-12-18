# Factory Drummer Styles

Every `*.json` file in this directory **and its subdirectories** (`schema` 1; see [docs/style.schema.json](../docs/style.schema.json) and the authoring guide in Pazo's `skills/trado/references/STYLE-AUTHORING.md`) is embedded into the binary at CMake configure time (`cmake/GenerateFactoryStyles.cmake` generates `FactoryStyles.h` in the build directory). File stems identify styles and must be unique across folders. Validate changes with `trado_stylecheck` (`make test`).

**80 original styles across 20 genres.** Every file is original musical material licensed under `CC-BY-4.0` ([NOTICE.md](../NOTICE.md)), carries a single genre tag, and lives in its genre folder:

| Folder | Styles | Folder | Styles |
|---|---:|---|---:|
| `ballad/` | 3 | `blues/` | 3 |
| `breakbeat/` | 3 | `country/` | 3 |
| `disco/` | 3 | `edm/` | 4 |
| `electro/` | 5 | `funk/` | 3 |
| `hip-hop/` | 5 | `house/` | 5 |
| `jazz/` | 4 | `latin/` | 4 |
| `metal/` | 9 | `pop/` | 4 |
| `punk/` | 4 | `reggae/` | 3 |
| `rnb/` | 4 | `rock/` | 5 |
| `soul/` | 3 | `techno/` | 3 |

78 of the 80 styles include layer roles (`kick_sub`, `snare_alt`, `clap_room`, `clap_click`, `shaker`, `perc`) and carry the `layers` tag; `rock` and `house` remain layer-free baseline fixtures for tests.

User styles go in `~/Library/Application Support/Valongo Audio/Trado/Styles/` (sub-folders allowed), not here. The installer copies this folder's JSON files to `/Library/Application Support/Valongo Audio/Trado/Styles/`.
