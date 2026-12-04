#include <assert.h>
#include "system4/string.h"
#include "system4/utfsjis.h"

static void check(const char *text, int expected)
{
	struct string *s = cstr_to_string(text);
	assert(string_to_integer(s) == expected);
	free_string(s);
}

int main(void)
{
	use_gbk = true;
	assert(sjis_count_char("\xa3\xb1" "23") == 3);
	assert(sjis_count_char("12\xa3") == 3);
	check("101", 101);
	check("\xa3\xb0\xa3\xb1\xa3\xb0\xa3\xb1", 101);
	check("\xa3\xb1" "23", 123);
	check("12\xa3", 12);
	use_gbk = false;
	assert(sjis_count_char("\x82\x50" "23") == 3);
	check("\x82\x50" "23", 123);
	check("\x81\x7c\x82\x55\x82\x56", -67);
	return 0;
}
