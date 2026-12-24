APP_ABI := arm64-v8a
APP_PLATFORM := android-26
APP_STL := c++_static
APP_CFLAGS := -Wall -Wextra -O2 -fvisibility=hidden -fno-rtti
APP_CPPFLAGS := -std=c++17 -Wall -Wextra -O2 -fvisibility=hidden -fno-rtti
APP_LDFLAGS := -Wl,--hash-style=both -Wl,--exclude-libs,ALL -Wl,--gc-sections
