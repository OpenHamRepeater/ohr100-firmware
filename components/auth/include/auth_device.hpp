/* Auth as it runs on the device: saved in config_store, hashed with PSA. */
#pragma once

#include "auth.hpp"

namespace auth {

/* Call once at startup, after nvs_flash_init() and before other tasks use the
 * config store. The result lives for the life of the program. */
Auth &start();

}  // namespace auth
