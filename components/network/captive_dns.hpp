#pragma once

#include <cstdint>

#include "esp_err.h"

namespace net {

/* A DNS server that points every name at the access point, which is what makes
 * phones open the portal. It only answers clients on the access point. */
esp_err_t captive_dns_start(uint32_t ap_address);
void captive_dns_set_active(bool active);

}  // namespace net
