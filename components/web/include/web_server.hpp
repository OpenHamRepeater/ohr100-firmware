#pragma once

#include "auth.hpp"
#include "esp_err.h"
#include "execution_lock.hpp"

namespace web {

/* Start the HTTP server. The network stack must already be up. The API checks
 * users, holding lock. Both must live as long as the server. */
esp_err_t start(auth::Auth &users, nexus::ExecutionLock &lock);

}  // namespace web
