# third_party/ — vendored header-only dependencies

Both single headers are vendored here (`httplib.h` v0.15.3 and `json.hpp`).
Header-only = nothing to install, works identically on MSVC and MinGW.

| File          | Library      | For                        | Get it from (pin a release)                    |
|---------------|--------------|----------------------------|------------------------------------------------|
| `httplib.h`   | cpp-httplib  | HTTP server (`/search`…)   | github.com/yhirose/cpp-httplib releases (v0.15.x) |
| `json.hpp`    | nlohmann/json| JSON serialize/parse       | github.com/nlohmann/json releases (v3.11.x)       |

Usage once present:

```cpp
#include "httplib.h"
#include "json.hpp"
```

These are libraries/tools only — the **indexes themselves are still our own code**
(spec requirement). Keep the downloaded license headers intact.
