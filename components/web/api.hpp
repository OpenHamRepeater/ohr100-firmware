/* The REST API under /api/v1. See README.md. */
#pragma once

#include "esp_err.h"
#include "auth.hpp"
#include "esp_http_server.h"
#include "execution_lock.hpp"

namespace web {

/* Needs a server using httpd_uri_match_wildcard. */
esp_err_t register_api(httpd_handle_t server, auth::Auth &users, nexus::ExecutionLock &lock);

/* Send {"error": message} with an HTTP status such as "404 Not Found". */
esp_err_t send_error(httpd_req_t *req, const char *status, const char *message);

}  // namespace web
