#define SDL_MAIN_HANDLED
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifndef STRING_SPLIT_FFI_SOURCE
#define STRING_SPLIT_FFI_SOURCE "../src/ffi.c"
#endif
#include STRING_SPLIT_FFI_SOURCE

enum {SPLIT, TO_INT, REPLACE_REGEX, TO_LOWER};

static void replace_regex(const char *text, const char *pattern, const char *replacement, const char *expected)
{
	int self=heap_alloc_string(make_string(text,strlen(text)));
	int regex=heap_alloc_string(make_string(pattern,strlen(pattern)));
	int replace=heap_alloc_string(make_string(replacement,strlen(replacement)));
	stack_push(self);stack_push(regex);stack_push(replace);
	hll_call(0,REPLACE_REGEX,0,-1);
	int result=stack_pop().i;
	assert(stack_ptr==0 && heap[self].ref==1);
	assert((regex==result || heap[regex].ref==0) && (replace==result || heap[replace].ref==0));
	assert(!strcmp(heap_get_string(self)->text,text));
	assert(!strcmp(heap_get_string(result)->text,expected));
	heap_unref(result);heap_unref(self);
}

static int split(const char *text, const char *separators, int mode)
{
	int self=heap_alloc_string(make_string(text,strlen(text)));
	stack_push(self);
	stack_push(heap_alloc_string(make_string(separators,strlen(separators))));
	stack_push(mode);
	hll_call(0,SPLIT,0,-1);
	int result=stack_pop().i;
	assert(stack_ptr==0 && heap[self].ref==1);
	assert(!strcmp(heap_get_string(self)->text,text));
	heap_unref(self);
	return result;
}

static const char *token(struct page *page, int index)
{
	return heap_get_string(page->values[index].i)->text;
}

static void expect(const char *text, const char *separators, int mode,
		int count, const char **expected)
{
	int slot=split(text,separators,mode);
	struct page *page=heap_get_page(slot);
	if (page->nr_vars!=count) {
		fprintf(stderr,"Split mode=%d: expected %d tokens, got %d\n",mode,count,page->nr_vars);
		for (int i=0;i<page->nr_vars;i++) {
			struct string *s=heap_get_string(page->values[i].i);
			fprintf(stderr,"token[%d] bytes=",i);
			for (int j=0;j<s->size;j++) fprintf(stderr,"%02x",(uint8_t)s->text[j]);
			fputc('\n',stderr);
		}
	}
	assert(page->type==ARRAY_PAGE && page->a_type==AIN_ARRAY_STRING && page->array.rank==1);
	assert(page->nr_vars==count);
	for (int i=0;i<count;i++) assert(!strcmp(token(page,i),expected[i]));
	heap_unref(slot);
}

static int number(const char *text)
{
	int self=heap_alloc_string(make_string(text,strlen(text)));
	stack_push(self);hll_call(0,TO_INT,0,-1);
	int value=stack_pop().i;
	assert(stack_ptr==0 && heap[self].ref==1);
	heap_unref(self);
	return value;
}

/* Exact token-count branches from ConditionMatcher@InnerMatchIntFlag:
 * three items for < or >, four for =/<=/>=/!=, six for [low-high]. */
static bool condition(const char *text, int flag)
{
	int slot=split(text,"[]!<-=> ",1);
	struct page *page=heap_get_page(slot);
	const char *tokens[16];int count=0;
	for (int i=0;i<page->nr_vars;i++) {
		if (!strcmp(token(page,i)," ")) continue;
		assert(count<16);tokens[count++]=token(page,i);
	}
	bool result=false;
	if (count==3) {
		int rhs=number(tokens[2]);
		if (!strcmp(tokens[1],"<")) result=flag<rhs;
		if (!strcmp(tokens[1],">")) result=flag>rhs;
	} else if (count==4 && !strcmp(tokens[2],"=")) {
		int rhs=number(tokens[3]);
		if (!strcmp(tokens[1],"=")) result=flag==rhs;
		if (!strcmp(tokens[1],"<")) result=flag<=rhs;
		if (!strcmp(tokens[1],">")) result=flag>=rhs;
		if (!strcmp(tokens[1],"!")) result=flag!=rhs;
	} else if (count==6 && !strcmp(tokens[1],"[") &&
		!strcmp(tokens[3],"-") && !strcmp(tokens[5],"]")) {
		result=number(tokens[2])<=flag && flag<=number(tokens[4]);
	}
	heap_unref(slot);
	return result;
}

int main(void)
{
	setvbuf(stdout,NULL,_IONBF,0);
	struct ain_type string_type={.data=AIN_STRING};
	struct ain_hll_argument split_args[]={
		{.name="self",.type={.data=AIN_REF_STRING}},
		{.name="separators",.type={.data=AIN_STRING}},
		{.name="containsMode",.type={.data=AIN_INT}}
	};
	struct ain_hll_argument regex_args[]={
		{.name="self",.type={.data=AIN_REF_STRING}},
		{.name="pattern",.type={.data=AIN_STRING}},
		{.name="replacement",.type={.data=AIN_STRING}}
	};
	struct ain_hll_function functions[]={
		{.name="Split",.nr_arguments=3,.arguments=split_args,.return_type={.data=AIN_ARRAY,.array_type=&string_type}},
		{.name="ToInt",.nr_arguments=1,.arguments=split_args,.return_type={.data=AIN_INT}},
		{.name="ReplaceRegex",.nr_arguments=3,.arguments=regex_args,.return_type={.data=AIN_STRING}},
		{.name="ToLower",.nr_arguments=1,.arguments=split_args,.return_type={.data=AIN_STRING}}
	};
	struct ain_library library={.name="String",.nr_functions=4,.functions=functions};
	struct ain program={.version=14,.minor_version=1,.nr_libraries=1,.libraries=&library};
	ain=&program;stack=calloc(256,sizeof(*stack));assert(stack);heap_init();
	use_gbk=true;
	init_libraries();
	replace_regex("\xd6\xd0\xce\xc4${voice=123}MEN${color=red}\xb6\xd4\xbb\xb0", "\\$\\{[^\\}]+\\}", "", "\xd6\xd0\xce\xc4MEN\xb6\xd4\xbb\xb0");
	replace_regex("enemy123 enemy45", "\\d+", "", "enemy enemy");
	replace_regex("\xc3\xfb\xb3\xc6\xa3\xa8\xb1\xb8\xd7\xa2\xa3\xa9", "\xa3\xa8.*\xa3\xa9", "", "\xc3\xfb\xb3\xc6");
	replace_regex("AB12 CD34", "([A-Z]+)(\\d+)", "$2-$1", "12-AB 34-CD");
	replace_regex("\xd6\xd0\xce\xc4", "(?=.)", "|", "|\xd6\xd0|\xce\xc4");
	replace_regex("\xd6\xd0\xce\xc4", "[0-9]+", "", "\xd6\xd0\xce\xc4");
	puts("PASS: actual game backlog tags, enemy digits and fullwidth editor suffix regex replacements preserve GBK text and owners");
	const char *simple[]={"\xd6\xf7\xd2\xaa","<","0135"};
	expect("\xd6\xf7\xd2\xaa<0135","[]!<-=> ",1,3,simple);
	const char *operators[]={"v","<","<","=","w"};
	expect("v<<=w","[]!<-=> ",1,5,operators);
	const char *range[]={"v","[","0100","-","0135","]"};
	expect("v[0100-0135]","[]!<-=> ",1,6,range);
	const char *spaces[]={" ","v"," ","<","="," ","0135"," "};
	expect(" v <= 0135 ","[]!<-=> ",1,8,spaces);
	const char *only_ops[]={"<","<","=","]"};
	expect("<<=]","[]!<-=> ",1,4,only_ops);
	expect("","[]!<-=> ",1,0,NULL);
	puts("PASS: actual HLL mode 1 retains each operator and range delimiter without inserting empty operands");
	const char *plain[]={"a","b"};
	expect(",,a,,b,",",",0,2,plain);
	expect("",",",0,0,NULL);
	const char *csv[]={"","","a","","b",""};
	expect(",,a,,b,",",",2,6,csv);
	const char *empty[]={""};
	expect("",",",2,1,empty);
	const char *empty_seps[]={"a","b"};
	expect("a,b","",0,2,empty_seps);
	puts("PASS: mode 0 discards empty fragments; Footer mode 2 preserves empty positional fields");
	const char *full_condition[]={"\xd6\xf7\xd2\xaa<\xa3\xb0\xa3\xb1\xa3\xb3\xa3\xb5"};
	expect(full_condition[0],",\xa3\xac",0,1,full_condition);
	const char *wide_comma[]={"A","\xa3\xac","B",",","C"};
	expect("A\xa3\xac" "B,C",",\xa3\xac",1,5,wide_comma);
	const char *gbk_trail[]={"\x81\x5d","<","0135"};
	expect("\x81\x5d<0135","[]!<-=> ",1,3,gbk_trail);
	const char *gbk_backslash[]={"X\x81\x5c","Y"};
	expect("X\x81\x5c,Y","\\,",0,2,gbk_backslash);
	const char *dangling[]={"\x81"};
	expect("\x81",",",0,1,dangling);
	const char *invalid_trail[]={"\x81","A"};
	expect("\x81,A",",",0,2,invalid_trail);
	assert(number("0135")==135 && number("\xa3\xb0\xa3\xb1\xa3\xb3\xa3\xb5")==135);
	assert(condition("\xd6\xf7\xd2\xaa<0135",131));
	assert(!condition("\xd6\xf7\xd2\xaa<0135",135));
	assert(condition("v <= 0135",135) && condition("v >= 0135",135));
	assert(condition("v != 0135",131) && !condition("v != 0135",135));
	assert(condition("v[0100-0135]",131) && !condition("v[0100-0135]",136));
	puts("PASS: GBK tokens remain complete and the authored 131 < 0135 ConditionMatcher path evaluates true");
	use_gbk=false;
	replace_regex("\x83\x5c${tag}\x82\xa0", "\\$\\{[^\\}]+\\}", "", "\x83\x5c\x82\xa0");
	use_gbk=true;
	int lower_self=heap_alloc_string(make_string("ABC\x81\x41Z",6));
	stack_push(lower_self);hll_call(0,TO_LOWER,0,-1);int lower=stack_pop().i;
	assert(stack_ptr==0 && heap[lower_self].ref==1);
	assert(!memcmp(heap_get_string(lower)->text,"abc\x81\x41z",6));
	heap_unref(lower);heap_unref(lower_self);
	use_gbk=false;
	const char *sjis_trail[]={"\x83\x5c","A"};
	expect("\x83\x5c\\A","\\",0,2,sjis_trail);
	const char *sjis_comma[]={"A","\x81\x43","B",",","C"};
	expect("A\x81\x43" "B,C",",\x81\x43",1,5,sjis_comma);
	const char *sjis_shared_lead[]={"\x81\x7c","\x82\x4f"};
	expect("\x81\x7c,\x82\x4f",",\x81\x43",0,2,sjis_shared_lead);
	const char *half_width[]={"\xb6","A"};
	expect("\xb6,A",",",0,2,half_width);
	assert(number("\x82\x4f\x82\x50\x82\x52\x82\x54")==135);
	for (int i=0;i<100;i++) expect("a<=b","[]!<-=> ",1,4,(const char*[]){"a","<","=","b"});
	for (size_t i=1;i<heap_size;i++) assert(heap[i].ref==0);
	free(stack);
	puts("PASS: SJIS full/half-width characters and trail bytes remain intact; repeated HLL calls balance all VM owners");
	return 0;
}
