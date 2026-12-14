/*
 * Copyright 2003-7 John M Bell <jmb202@ecs.soton.ac.uk>
 *
 * This file is part of TinySurf, https://github.com/xyproto/tinysurf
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

#ifndef TINYSURF_UTILS_CONFIG_H_
#define TINYSURF_UTILS_CONFIG_H_

#include <stddef.h>

#if defined(__NetBSD__)
#include <sys/param.h>
#if (defined(__NetBSD_Version__) && __NetBSD_Prereq__(8, 0, 0))
#define NetBSD_v8
#endif
#endif

#if defined(__GLIBC__)
#if __GLIBC_PREREQ(2, 38)
#define NS_NEW_GLIBC
#endif
#endif

/* Try to detect which features the target OS supports */

#if (defined(_GNU_SOURCE) && !defined(__APPLE__) ||                            \
     (defined(_POSIX_C_SOURCE) && ((_POSIX_C_SOURCE - 0) >= 200809L)))
#define HAVE_STRNDUP
#else
#undef HAVE_STRNDUP
char *strndup(const char *s, size_t n);
#endif

#if (defined(_GNU_SOURCE) || defined(NS_NEW_GLIBC) || defined(__APPLE__) ||    \
     defined(__NetBSD__) || defined(__OpenBSD__))
#define HAVE_STRCASESTR
#else
#undef HAVE_STRCASESTR
char *strcasestr(const char *haystack, const char *needle);
#endif

/* Windows might have strftime or strptime, but appears not to support the
 *  time_t seconds format specifier.
 */
#if defined(_WIN32)
#undef HAVE_STRPTIME
#undef HAVE_STRFTIME
#else
#define HAVE_STRPTIME
#define HAVE_STRFTIME
#endif

#if ((defined(_GNU_SOURCE) && !defined(__APPLE__)) || defined(NS_NEW_GLIBC) || \
     defined(NetBSD_v8))
#define HAVE_STRCHRNUL
#else
#undef HAVE_STRCHRNUL
char *strchrnul(const char *s, int c);
#endif

#if defined(_WIN32)
#undef HAVE_SYS_SELECT
#undef HAVE_POSIX_INET_HEADERS
#undef HAVE_INETATON
#undef HAVE_UTSNAME
#undef HAVE_REALPATH
char *realpath(const char *path, char *resolved_path);
#undef HAVE_MKDIR
#undef HAVE_SIGPIPE
#undef HAVE_STDOUT
#undef HAVE_MMAP
#undef HAVE_SCANDIR
#undef HAVE_DIRFD
#undef HAVE_UNLINKAT
#undef HAVE_FSTATAT
#else
#define HAVE_SYS_SELECT
#define HAVE_POSIX_INET_HEADERS
#define HAVE_INETATON
#define HAVE_UTSNAME
#define HAVE_REALPATH
#define HAVE_MKDIR
#define HAVE_SIGPIPE
#define HAVE_STDOUT
#define HAVE_MMAP
#define HAVE_SCANDIR
#define HAVE_DIRFD
#define HAVE_UNLINKAT
#define HAVE_FSTATAT
#endif

/* execinfo available for backtrace */
#if ((defined(__linux__) && defined(__GLIBC__) && !defined(__UCLIBC__)) ||     \
     defined(__APPLE__))
#define HAVE_EXECINFO
#endif

#define WITH_MMAP

#endif
