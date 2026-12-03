<div align="center">

# libs

**C++20 code shared by the Foreshock services and tools.**

</div>

## Highlights

- **`core`: same JSON numbers as before the C++ port.** `json_number` writes the shortest form that reads back to the same `double` or `float`, with the layout the services have always used (`50.0`, `0.00001`, `1e+16`); checked against 40 000 values.
- **`core`: strict number parsing.** `parse_double`, `parse_float` and `parse_int` accept a whole field or nothing; parsing errors are values, never exceptions.
- **`core`: one Postgres handle.** `foreshock/pg.hpp` wraps libpq connections and results so they are always freed.
- **`httplib`: one pinned HTTP server.** [cpp-httplib](https://github.com/yhirose/cpp-httplib) 0.69.0 (MIT, [LICENSE](httplib/LICENSE)), header only and built without TLS or compression, so the API behaves the same on Ubuntu, Debian and the card image whatever their packaged version.

## Usage

```cmake
target_link_libraries(my-target PRIVATE foreshock_core foreshock_pg foreshock_httplib)
```

```cpp
#include "foreshock/number.hpp"
#include "foreshock/parse.hpp"
#include "foreshock/pg.hpp"
#include <httplib.h>
```

## Development

```bash
cmake --preset release && cmake --build build && ctest --preset release -R foreshock-core
```

To update cpp-httplib, replace `httplib/include/httplib.h` and `httplib/LICENSE` with those of the new release tag, change the version above and run the API tests.
