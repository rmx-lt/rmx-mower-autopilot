#pragma once


#ifdef __cplusplus
extern "C" {
#endif

/* Replaces with *** each of the secrets, and everything that looks like one. The text does not get longer.
 * A secret can be NULL. One with less than 4 characters stays: it would match normal text. */
void log_filter_clean(char *text, const char *const *secrets, unsigned count);

#ifdef __cplusplus
}
#endif
