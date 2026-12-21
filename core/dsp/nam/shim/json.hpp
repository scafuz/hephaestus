#pragma once

// NeuralAmpModelerCore includes "json.hpp" from its own Dependencies folder.
// This shim points it at the project's single, pinned nlohmann/json instead,
// so one copy of the library is compiled into the program.
#include <nlohmann/json.hpp>
