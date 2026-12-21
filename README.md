# Kinetic Qt Quick

Momentum scrolling for Qt Quick `Flickable`. Vertical only.

## QML use

```qml
import KineticQt 1.0

Flickable {
    Kinetic.enabled: true
    Kinetic.coastFriction: 4.0   // optional
}
```

All `KineticConfig` fields are available as camelCase attached properties.

## C++ use

```cpp
#include "kinetic.h"

kinetic::Enable(flickable);                           // defaults
kinetic::Enable(flickable, {.CoastFriction = 3.5});   // tweak
```

Settings are in `KineticConfig` in `kinetic.h`.

## Requires

Qt 6 Quick and Qml, and a C++20 compiler.

## License

MIT
