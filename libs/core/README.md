<div align="center">

# core

**C++20 code shared by the Foreshock services and tools.**

</div>

## Highlights

- **Same JSON numbers as before the C++ port.** `json_number` writes the shortest form that reads back to the same `double` or `float`, with the layout of the previous Rust services (`50.0`, `0.00001`, `1e+16`); checked against 40 000 values.
- **Strict number parsing.** `parse_double` and `parse_int` accept a whole field or nothing; parsing errors are values, never exceptions.

## Usage

```cmake
target_link_libraries(my-target PRIVATE foreshock_core)
```

```cpp
#include "foreshock/number.hpp"
#include "foreshock/parse.hpp"
```

## Development

```bash
cmake --preset release && cmake --build build && ctest --preset release -R foreshock-core
```
