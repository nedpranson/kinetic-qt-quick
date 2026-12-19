# Kinetic Qt

Momentum scrolling for Qt `QAbstractScrollArea`. Vertical only.

```cpp
#include "kinetic.h"

kinetic::Enable(scrollArea);                           // defaults
kinetic::Enable(scrollArea, {.CoastFriction = 3.5});   // tweak
```

Settings are in `KineticConfig` in `kinetic.h`.

## Requires

Qt 6 Widgets and a C++20 compiler.

## License

MIT
