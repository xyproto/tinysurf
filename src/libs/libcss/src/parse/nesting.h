#ifndef css_parse_nesting_h_
#define css_parse_nesting_h_

#include <stddef.h>
#include <stdint.h>

#include <libcss/errors.h>

css_error css__nesting_flatten(const uint8_t *data,
			       size_t len,
			       uint8_t **out,
			       size_t *out_len);

#endif
