#pragma once

// The Steinberg ASIO SDK headers (fetched at configure time, include dirs are SYSTEM).

#include <windows.h>

#include "asiosys.h" // platform definitions first
#include "asio.h"
#include "asiodrivers.h"

extern AsioDrivers* asioDrivers; // defined by the SDK (host/asiodrivers.cpp)
bool loadAsioDriver(char* name);
