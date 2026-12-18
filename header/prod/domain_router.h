#ifndef DOMAIN_ROUTER_H
#define DOMAIN_ROUTER_H

#include "../../ixxc_endpoints.h"

#include <stddef.h>

size_t find_domain_to_route_index(const char *buf, const size_t startLen);

#endif
