/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in the top-level LICENSE.gpl file.
 */
#include <u.h>
#include <libc.h>
#include <tos.h>

void (*_abort)(void);
char *argv0;
Tos *_tos;
void **_privates;
int _nprivates;
