# creact-stratus

A [Stratus](https://github.com/Pucas01/Stratus) backend for [creact](https://github.com/getcreact/creact).

## Use

```cmake
add_subdirectory(external/creact-stratus)
target_link_libraries(my_app PRIVATE creact::stratus)
```

```cpp
#include <creact_stratus/creact_stratus.h>

creact_stratus_register();
info.backend = CREACT_RENDER_BACKEND_EXTERNAL;
info.native_device = stratusDevice;

creact_host_render_into(host, commandList, nullptr, width, height);
```

