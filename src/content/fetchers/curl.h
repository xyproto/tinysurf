/*
 * Copyright 2007 Daniel Silverstone <dsilvers@digital-scurf.org>
 *
 * This file is part of TinySurf.
 *
 * TinySurf is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 2 of the License.
 *
 * TinySurf is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/** \file
 * Fetching of data from a URL (Registration).
 */

#ifndef TINYSURF_CONTENT_FETCHERS_FETCH_CURL_H
#define TINYSURF_CONTENT_FETCHERS_FETCH_CURL_H

#include <stdbool.h>

#include "utils/nsurl.h"

bool fetch_curl_doh_url_valid(const char *doh_url);

/**
 * Register curl scheme handler.
 *
 * \return NSERROR_OK on successful registration or error code on failure.
 */
nserror fetch_curl_register(void);

void *fetch_curl_connection(const nsurl *url);

bool fetch_curl_multiplexes(nsurl *url);

#endif
