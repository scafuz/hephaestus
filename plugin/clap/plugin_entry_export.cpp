// The exported CLAP entry; clap-wrapper compiles this file once per format.

#include "plugin_entry.hpp"

#include <clap/clap.h>

extern "C" {
CLAP_EXPORT const clap_plugin_entry_t clap_entry = {CLAP_VERSION_INIT, hep_entry_init, hep_entry_deinit,
                                                    hep_entry_get_factory};
}
