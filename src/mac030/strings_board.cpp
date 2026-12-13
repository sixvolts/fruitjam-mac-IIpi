// SPDX-License-Identifier: GPL-2.0-or-later
/* Basilisk II user strings: the common set only.  Replaces Unix/user_strings_unix.cpp. */
#include "sysdeps.h"
#include "user_strings.h"

const user_string_def platform_strings[] = {
	{-1, NULL}
};

const char *GetString(int num)
{
	for (int i = 0; platform_strings[i].num >= 0; i++)
		if (platform_strings[i].num == num)
			return platform_strings[i].str;
	for (int i = 0; common_strings[i].num >= 0; i++)
		if (common_strings[i].num == num)
			return common_strings[i].str;
	return "";
}
