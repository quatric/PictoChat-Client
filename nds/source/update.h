#pragma once
#include <stddef.h>

/* The update prompt: asks GitHub whether the app has a newer release, like the update checks on the other
 * consoles. The answer is kept in fat:/<dir>/update.txt so the DS only goes online for it once a day; the
 * check itself is one secure connection to api.github.com, which blocks for a few seconds. */

/* 1 when a and b are version numbers and a is newer than b ("1.10.0" is newer than "1.9.2", a leading "v" is
 * ignored), else 0. */
int update_newer(const char *a, const char *b);

/* Returns 1 when a release newer than `current` exists (its version goes to latest), 0 when there is none, and
 * -1 when it could not find out (no network, no card, no answer): failures stay quiet. `dir` is the app's folder
 * on the card, such as "PictoCard". `now` is the date from the console's clock (seconds since 1970). */
int update_check(const char *owner, const char *repo, const char *dir, const char *current, long now,
                 char *latest, size_t latest_len);
