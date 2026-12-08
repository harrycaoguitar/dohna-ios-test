#include <assert.h>
#include <limits.h>
#include <stdio.h>
#define SDL_MAIN_HANDLED
#define VM_PRIVATE
#ifndef STRUCT_SAVE_SOURCE
#define STRUCT_SAVE_SOURCE "../src/savedata.c"
#endif


#include STRUCT_SAVE_SOURCE

enum { ROOT = 1, LEGACY = 2, PLAYER = 673, BATTLE = 730, BASE = 732, ACHIEVEMENT = 868 };
static struct ain_type player_ref = { .data = AIN_IFACE_WRAP, .struc = BASE };
static struct ain_type battle_ref = { .data = AIN_STRUCT, .struc = BATTLE };
static struct ain_type iface = { .data = AIN_IFACE_WRAP, .struc = ACHIEVEMENT };
static struct ain_type wrapped_iface = { .data = AIN_WRAP, .array_type = &iface };
static struct ain_type wrapped_battle = { .data = AIN_WRAP, .array_type = &battle_ref };
static struct ain_type text_type = { .data = AIN_STRING, .struc = -1 };
static struct ain_variable players[23], battles[13], roots_members[3], legacy_members[2];
static struct ain_struct types[869];
static struct ain_interface implements[] = { { BASE, 4 }, { ACHIEVEMENT, 9 } };

static int object(int type)
{
	struct page *p = alloc_page(STRUCT_PAGE, type, types[type].nr_members);
	for (int i = 0; i < p->nr_vars; i++)
		p->values[i] = variable_initval(types[type].members[i].type.data);
	return heap_alloc_page(p);
}

static void member_ref(int owner, int member, int target)
{
	heap_get_page(owner)->values[member].i = target;
	heap_ref(target);
}

static void fixture(void)
{
	for (int i = 0; i < 23; i++)
		players[i] = (struct ain_variable){ .name = "value", .type = { .data = AIN_INT, .struc = -1 } };
	players[1].type = text_type;
	players[2].type.data = AIN_DELEGATE;
	for (int i = 0; i < 13; i++)
		battles[i] = (struct ain_variable){ .name = "padding", .type = { .data = AIN_VOID, .struc = -1 } };
	battles[0] = (struct ain_variable){ .name = "m_player", .type = { .data = AIN_WRAP, .array_type = &player_ref } };
	battles[2].type = (struct ain_type){ .data = AIN_STRUCT, .struc = PLAYER };
	battles[3].type = wrapped_iface;
	battles[5].type = (struct ain_type){ .data = AIN_OPTION, .array_type = &wrapped_battle };
	battles[7].type = (struct ain_type){ .data = AIN_OPTION, .array_type = &wrapped_iface };
	battles[10].type = (struct ain_type){ .data = AIN_OPTION, .array_type = &text_type };
	battles[12].type.data = AIN_DELEGATE;
	roots_members[0] = (struct ain_variable){ .name = "battle", .type = { .data = AIN_STRUCT, .struc = BATTLE } };
	roots_members[1] = (struct ain_variable){ .name = "m_achievements", .type = { .data = AIN_ARRAY,
		.struc = ACHIEVEMENT, .rank = 1, .array_type = &wrapped_iface } };
	roots_members[2] = (struct ain_variable){ .name = "counter", .type = { .data = AIN_INT } };
	legacy_members[0] = (struct ain_variable){ .name = "integer", .type = { .data = AIN_INT } };
	legacy_members[1] = (struct ain_variable){ .name = "string", .type = { .data = AIN_STRING } };
	types[ROOT] = (struct ain_struct){ .name = "AchievementCollection", .nr_members = 3, .members = roots_members };
	types[LEGACY] = (struct ain_struct){ .name = "Legacy", .nr_members = 2, .members = legacy_members };
	types[PLAYER] = (struct ain_struct){ .name = "Player", .nr_members = 23, .members = players,
		.nr_interfaces = 2, .interfaces = implements };
	types[BATTLE] = (struct ain_struct){ .name = "BattlePlayer", .nr_members = 13, .members = battles };
	types[BASE] = (struct ain_struct){ .name = "PlayerBase", .is_interface = true };
	types[ACHIEVEMENT] = (struct ain_struct){ .name = "IAchievement", .is_interface = true };
}

static struct page *list(int a, int b)
{
	struct page *p = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, b < 0 ? 1 : 2);
	p->array.rank = 1;
	p->values[0].i = a;
	if (b >= 0)
		p->values[1].i = b;
	return p;
}

static size_t live_slots(void)
{
	size_t count = 0;
	for (size_t i = 1; i < heap_size; i++)
		count += heap[i].ref > 0;
	return count;
}

static void write_bytes(const char *path, const void *data, size_t len)
{
	assert(struct_save_path_write(path, data, len));
}

#ifndef STRUCT_SAVE_BASELINE
static int read32(const uint8_t *p)
{
	return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
}

static void reject_change(const char *path, uint8_t *bytes, size_t size, size_t offset,
		int value, bool byte, struct page *roots, int player)
{
	uint8_t *bad = xmalloc(size);
	memcpy(bad, bytes, size);
	for (int j = 0; j < (byte ? 1 : 4); j++)
		bad[offset + j] = (uint32_t)value >> (j * 8);
	size_t count = live_slots();
	int refs = heap[player].ref;
	write_bytes(path, bad, size);
	assert(!struct_save_file("graph.asd", roots, true, true));
	assert(heap_get_page(player)->values[0].i == 77 && heap[player].ref == refs && live_slots() == count);
	free(bad);
}

static void check_corrupt_schema(const char *path, uint8_t *bytes, size_t size,
		struct page *roots, int player)
{
	int root_count = read32(bytes + 6), nodes = read32(bytes + 10), checks = 0;
	size_t cursor = 14 + 4 * root_count;
	for (int node = 0; node < nodes; node++) {
		int kind = bytes[cursor++];
		if (kind == SG_STRING) {
			int len = read32(bytes + cursor);
			reject_change(path, bytes, size, cursor, INT_MAX, false, roots, player); checks++;
			cursor += 4 + len;
			continue;
		}
		if (kind == SG_NULL)
			continue;
		int index = read32(bytes + cursor), count;
		if (kind == SG_ARRAY) {
			if (index == AIN_ARRAY_STRUCT) {
				reject_change(path, bytes, size, cursor + 12, 1, false, roots, player); checks++;
				reject_change(path, bytes, size, cursor + 16, 2, false, roots, player); checks++;
			}
			count = read32(bytes + cursor + 20);
			cursor += 24;
		} else {
			count = read32(bytes + cursor + 4);
			if (index == PLAYER) {
				reject_change(path, bytes, size, cursor, LEGACY, false, roots, player); checks++;
			}
			cursor += 8;
			if (index == BATTLE) {
				reject_change(path, bytes, size, cursor + 1, nodes, false, roots, player); checks++;
				reject_change(path, bytes, size, cursor, SG_INT, true, roots, player); checks++;
				reject_change(path, bytes, size, cursor + 6, 999, false, roots, player); checks++;
				reject_change(path, bytes, size, cursor + 31, 2, false, roots, player); checks++;
			}
		}
		cursor += count * 5;
	}
	assert(cursor == size && checks >= 8);
	write_bytes(path, bytes, size);
	puts("PASS: incompatible types, object IDs, reference tags, interface offsets, optional tags and packed layouts reject atomically");
}
#endif

#ifndef STRUCT_SAVE_BASELINE
static void check_game_metadata(const char *path)
{
	int error;
	struct ain *game = ain_open(path, &error);
	assert(game);
	ain = game;
	assert(game->nr_structures > 1208 && !strcmp(game->structures[PLAYER].name, "Player"));
	int player = alloc_struct(PLAYER), battle = alloc_struct(BATTLE);
	int collection = alloc_struct(865), achievement = alloc_struct(869), parameter = alloc_struct(866);
	member_ref(battle, 0, player);
	heap_get_page(battle)->values[1].i = 0;
	member_ref(achievement, 1, parameter);
	struct page *array = alloc_page(ARRAY_PAGE, AIN_ARRAY_STRUCT, 130);
	array->array.struct_type = ACHIEVEMENT;
	array->array.rank = 1;
	array->array.elem_slots = 2;
	array->array.struct_refs = true;
	for (int i = 0; i < 130; i += 2) {
		array->values[i].i = achievement;
		array->values[i + 1].i = 0;
		heap_ref(achievement);
	}
	sg_unref(heap_get_page(collection)->values[1].i);
	heap_get_page(collection)->values[1].i = heap_alloc_page(array);
	struct page *roots = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, 3);
	roots->array.rank = 1;
	roots->values[0].i = battle;
	roots->values[1].i = collection;
	roots->values[2].i = player;
	heap_get_page(player)->values[1].i = 55;
	assert(struct_save_file("real-shapes.asd", roots, true, false));
	int refs = heap[achievement].ref;
	size_t count = live_slots();
	heap_get_page(player)->values[1].i = -8;
	assert(struct_save_file("real-shapes.asd", roots, true, true));
	assert(heap_get_page(player)->values[1].i == 55 && heap_get_page(battle)->values[0].i == player);
	assert(heap[achievement].ref == refs && live_slots() == count);
	array = heap_get_page(heap_get_page(collection)->values[1].i);
	for (int i = 0; i < 130; i += 2)
		assert(array->values[i].i == achievement && array->values[i + 1].i == 0);
	sg_unref(battle); sg_unref(collection); sg_unref(player); sg_unref(achievement); sg_unref(parameter);
	assert(live_slots() == 0);
	free_page(roots);

	int configuration = alloc_struct(502);
	heap_get_page(configuration)->values[32].i = alloc_struct(892);
	struct page *game_config = heap_get_page(heap_get_page(configuration)->values[32].i);
	game_config->values[1].i = alloc_struct(893);
	heap_get_page(game_config->values[1].i)->values[0].i = alloc_struct(1209);
	game_config->values[2].i = alloc_struct(801);
	struct page *shortcuts = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, 4);
	shortcuts->array.rank = 1;
	shortcuts->array.struct_type = 113;
	for (int i = 0; i < 4; i++)
		shortcuts->values[i].i = i == 3 ? 4 : i;
	sg_unref(game_config->values[4].i);
	game_config->values[4].i = heap_alloc_page(shortcuts);
	roots = list(configuration, -1);
	assert(struct_save_file("config-enum.asd", roots, true, false));
	heap_get_page(configuration)->values[1].f = 0.25f;
	shortcuts->values[3].i = 1;
	assert(struct_save_file("config-enum.asd", roots, true, true));
	assert(heap_get_page(configuration)->values[1].f == 0.0f);
	game_config = heap_get_page(heap_get_page(configuration)->values[32].i);
	shortcuts = heap_get_page(game_config->values[4].i);
	assert(shortcuts->values[3].i == 4 && shortcuts->array.struct_type == 113);
	shortcuts->array.struct_type = 112;
	assert(!struct_save_file("config-enum.asd", roots, true, false));
	shortcuts->array.struct_type = 113;
	sg_unref(configuration);
	free_page(roots);
	assert(live_slots() == 0);
	puts("PASS: actual AFConfig enum shortcut array saves and restores; mismatched enum identity rejects");
	ain_free(game);
	puts("PASS: actual game AIN metadata BattlePlayer, Player, AchievementCollection, interface array and wrapped AchievementParam round-trip with all owners balanced");
}
#endif

static void write_original9(const char *path, struct buffer *raw)
{
    FILE *fp=file_open_utf8(path,"wb");assert(fp);
    struct savefile file={.buf=raw->buf,.len=raw->index,.compression_level=1};
    assert(savefile_write(&file,fp)==SAVEFILE_SUCCESS);assert(!fclose(fp));
}

static void check_original9_format(int target, struct page *roots)
{
    struct buffer w={0};
    buffer_write_cstringz(&w,"serialize_struct");
    buffer_write_int32(&w,1000);buffer_write_int32(&w,9);buffer_write_int32(&w,64);buffer_write_int32(&w,1);
    size_t table=w.index;for(int i=0;i<12;i++)buffer_write_int32(&w,0);
    buffer_write_cstringz(&w,"serialize_struct");
    buffer_write_int32_at(&w,table,w.index);buffer_write_int32_at(&w,table+4,2);
    buffer_write_int32(&w,-1);buffer_write_int32(&w,1);buffer_write_int32(&w,0);
    buffer_write_int32(&w,0);buffer_write_int32(&w,2);buffer_write_int32(&w,0);buffer_write_int32(&w,1);
    buffer_write_int32_at(&w,table+8,w.index);buffer_write_int32_at(&w,table+12,2);
    buffer_write_int32(&w,AIN_STRUCT);buffer_write_int32(&w,AIN_STRUCT);buffer_write_int32(&w,1);buffer_write_cstringz(&w,"");buffer_write_int32(&w,0);
    buffer_write_int32(&w,AIN_VOID);buffer_write_int32(&w,AIN_VOID);buffer_write_int32(&w,0);buffer_write_cstringz(&w,"");buffer_write_int32(&w,0);
    buffer_write_int32_at(&w,table+16,w.index);buffer_write_int32_at(&w,table+20,1);
    buffer_write_cstringz(&w,"original-event");
    buffer_write_int32_at(&w,table+24,w.index);
    buffer_write_int32_at(&w,table+32,w.index);buffer_write_int32_at(&w,table+36,2);
    size_t integer=w.index;buffer_write_int32(&w,2468);buffer_write_int32(&w,0);
    buffer_write_int32(&w,1);buffer_write_cstringz(&w,"Legacy");buffer_write_int32(&w,2);
    buffer_write_int32(&w,AIN_INT);buffer_write_int32(&w,AIN_INT);buffer_write_cstringz(&w,"integer");
    buffer_write_int32(&w,AIN_STRING);buffer_write_int32(&w,AIN_STRING);buffer_write_cstringz(&w,"string");
    buffer_write_int32_at(&w,table+40,w.index);
    char *path=savedir_path("original9.asd");write_original9(path,&w);
    size_t before=live_slots();
    assert(struct_save_file("original9.asd",roots,true,true));
    assert(heap_get_page(target)->values[0].i==2468);
    assert(!strcmp(heap_get_string(heap_get_page(target)->values[1].i)->text,"original-event"));
    size_t size;uint8_t *bytes=file_read(path,&size);assert(bytes && !memcmp(bytes,"GD\1\1",4));free(bytes);
    assert(struct_save_file("imported9.asd",roots,true,false));
    heap_get_page(target)->values[0].i=-8;
    assert(struct_save_file("imported9.asd",roots,true,true));assert(heap_get_page(target)->values[0].i==2468);
    for(int i=0;i<30;i++)assert(struct_save_file("original9.asd",roots,true,true));
    assert(live_slots()==before);
    // Every truncation must fail without touching a live object or leaking.
    size_t full=w.index;
    for(size_t length=0;length<full;length++){
        w.index=length;write_original9(path,&w);
        assert(!struct_save_file("original9.asd",roots,true,true));
        assert(heap_get_page(target)->values[0].i==2468 && live_slots()==before);
    }
    w.index=full;buffer_write_int32_at(&w,integer+4,2);write_original9(path,&w);
    assert(!struct_save_file("original9.asd",roots,true,true));
    assert(heap_get_page(target)->values[0].i==2468 && live_slots()==before);
    free(path);free(w.buf);
    puts("PASS: original GD SerializeStruct v9 imports by schema, migrates to native graph, repeats without leaks and rejects all truncations/invalid references atomically");
}

int main(int argc, char **argv)
{
	assert(argc == 2 || argc == 3);
	setvbuf(stdout, NULL, _IONBF, 0);
	config.save_dir = argv[1];
	fixture();
	struct ain program = { .version = 14, .minor_version = 1, .nr_structures = 869, .structures = types };
	ain = &program;
	heap_init();
	int root = object(ROOT), battle = object(BATTLE), player = object(PLAYER);
	member_ref(root, 0, battle);
	member_ref(battle, 0, player);
	heap_get_page(battle)->values[1].i = 4;
	member_ref(battle, 2, player);
	member_ref(battle, 3, player);
	heap_get_page(battle)->values[4].i = 9;
	member_ref(battle, 5, battle); // Some(self), a genuine reference cycle
	heap_get_page(battle)->values[6].i = 0;
	member_ref(battle, 7, player);
	heap_get_page(battle)->values[8].i = 9;
	heap_get_page(battle)->values[9].i = 0;
	heap_get_page(battle)->values[10].i = -1;
	heap_get_page(battle)->values[11].i = 1; // None<string>
	struct page *achievements = alloc_page(ARRAY_PAGE, AIN_ARRAY_STRUCT, 130);
	achievements->array.struct_type = ACHIEVEMENT;
	achievements->array.rank = 1;
	achievements->array.elem_slots = 2;
	achievements->array.struct_refs = true;
	for (int i = 0; i < 130; i += 2) {
		achievements->values[i].i = player;
		achievements->values[i + 1].i = 9;
		heap_ref(player);
	}
	int array = heap_alloc_page(achievements);
	heap_unref(heap_get_page(root)->values[1].i);
	heap_get_page(root)->values[1].i = array;
	heap_get_page(root)->values[2].i = 123;
	heap_get_page(player)->values[0].i = 77;
	int callback = heap_get_page(player)->values[2].i;
	struct page *method = alloc_page(DELEGATE_PAGE, 0, 3);
	method->values[0].i = player;
	method->values[1].i = 123;
	method->values[2].i = heap_get_seq(player);
	heap_set_page(callback, method);
	struct page *saved_roots = list(root, player);
	assert(struct_save_file("graph.asd", saved_roots, true, false));
	struct page *one_root = list(root, -1);
	assert(struct_save_file("embedded.asd", one_root, true, false));
	puts("PASS: SaveData m_player derived reference and 130-slot owned interface array serialize");
	int player_refs = heap[player].ref, battle_refs = heap[battle].ref;
	size_t count = live_slots();
	for (int i = 0; i < 100; i++) {
		heap_get_page(player)->values[0].i = -7;
		heap_get_page(root)->values[2].i = -3;
		assert(struct_save_file("graph.asd", saved_roots, true, true));
		assert(heap_get_page(root)->values[0].i == battle);
		assert(heap_get_page(root)->values[1].i == array);
		assert(heap_get_page(root)->values[2].i == 123);
		assert(heap_get_page(battle)->values[0].i == player);
		assert(heap_get_page(battle)->values[1].i == 4);
		assert(heap_get_page(battle)->values[2].i == player);
		assert(heap_get_page(battle)->values[5].i == battle);
		assert(heap_get_page(player)->values[0].i == 77);
		assert(heap_get_page(player)->values[2].i == callback);
		assert(heap_get_page(callback) == method && method->values[1].i == 123);
		assert(heap[player].ref == player_refs && heap[battle].ref == battle_refs);
		assert(heap_get_page(array)->array.elem_slots == 2 && heap_get_page(array)->array.struct_refs);
		for (int j = 0; j < 130; j += 2) {
			assert(heap_get_page(array)->values[j].i == player);
			assert(heap_get_page(array)->values[j + 1].i == 9);
		}
		assert(live_slots() == count);
	}
	puts("PASS: 100 loads preserve roots, embedded identities, aliases, cycles, interface offsets, callbacks and refcounts");
	char *path = savedir_path("graph.asd");
	size_t size;
	uint8_t *bytes = file_read(path, &size);
	assert(bytes && size > 6);
	for (size_t i = 0; i < size; i++) {
		write_bytes(path, bytes, i);
		assert(!struct_save_file("graph.asd", saved_roots, true, true));
		assert(heap_get_page(player)->values[0].i == 77 && heap[player].ref == player_refs && live_slots() == count);
	}
	uint8_t *bad = xmalloc(size + 1);
	memcpy(bad, bytes, size);
	bad[size] = 0;
	write_bytes(path, bad, size + 1);
	assert(!struct_save_file("graph.asd", saved_roots, true, true));
	memcpy(bad, bytes, size);
	memset(bad + 10, 255, 4); // negative graph count
	write_bytes(path, bad, size);
	assert(!struct_save_file("graph.asd", saved_roots, true, true));
	assert(heap_get_page(player)->values[0].i == 77 && live_slots() == count);
	write_bytes(path, bytes, size);
	puts("PASS: every truncation, trailing data and negative counts reject without VM mutation or allocation leaks");
#ifndef STRUCT_SAVE_BASELINE
	check_corrupt_schema(path, bytes, size, saved_roots, player);
#endif
	free(bad); free(bytes); free(path);
	// Transition Some/interface and None/string in both directions.
	heap_unref(heap_get_page(battle)->values[7].i);
	heap_get_page(battle)->values[7].i = -1;
	heap_get_page(battle)->values[8].i = 0;
	heap_get_page(battle)->values[9].i = 1;
	heap_get_page(battle)->values[10].i = heap_alloc_string(make_string("Some", 4));
	heap_get_page(battle)->values[11].i = 0;
	heap_unref(heap_get_page(battle)->values[5].i);
	heap_get_page(battle)->values[5].i = -1;
	heap_get_page(battle)->values[6].i = 1;
	assert(struct_save_file("options.asd", saved_roots, true, false));
	assert(struct_save_file("graph.asd", saved_roots, true, true));
	assert(heap_get_page(battle)->values[7].i == player && heap_get_page(battle)->values[9].i == 0);
	assert(heap_get_page(battle)->values[5].i == battle && heap_get_page(battle)->values[6].i == 0);
	assert(heap_get_page(battle)->values[10].i == -1 && heap_get_page(battle)->values[11].i == 1);
	assert(struct_save_file("options.asd", saved_roots, true, true));
	assert(heap_get_page(battle)->values[7].i == -1 && heap_get_page(battle)->values[9].i == 1);
	assert(heap_get_page(battle)->values[5].i == -1 && heap_get_page(battle)->values[6].i == 1);
	assert(!strcmp(heap_get_string(heap_get_page(battle)->values[10].i)->text, "Some"));
	puts("PASS: Some/None class, interface and string payload ownership restores in both directions");
	// An independently constructed target has no saved VM indices to reuse.
	int fresh = object(ROOT), fresh_player = object(PLAYER);
	struct page *fresh_roots = list(fresh, fresh_player);
	int fresh_callback = heap_get_page(fresh_player)->values[2].i;
	assert(struct_save_file("graph.asd", fresh_roots, true, true));
	int fresh_battle = heap_get_page(fresh)->values[0].i;
	assert(fresh_battle != battle && heap_get_page(fresh_battle)->values[0].i == fresh_player);
	assert(heap_get_page(fresh_battle)->values[2].i == fresh_player);
	assert(heap_get_page(fresh_player)->values[2].i == fresh_callback);
	assert(heap_get_page(fresh_player)->values[0].i == 77);
	puts("PASS: fresh-state graph reconstruction remaps all shared references and keeps destination callbacks");
	int divergent = object(ROOT), divergent_battle = object(BATTLE);
	int canonical = object(PLAYER), old_alias = object(PLAYER);
	member_ref(divergent, 0, divergent_battle);
	member_ref(divergent_battle, 0, old_alias);
	heap_get_page(divergent_battle)->values[1].i = 4;
	member_ref(divergent_battle, 2, canonical);
	heap_get_page(divergent_battle)->values[6].i = 1;
	heap_get_page(divergent_battle)->values[9].i = 1;
	heap_get_page(divergent_battle)->values[11].i = 1;
	int canonical_callback = heap_get_page(canonical)->values[2].i;
	struct page *divergent_roots = list(divergent, -1);
	assert(struct_save_file("embedded.asd", divergent_roots, true, true));
	assert(heap_get_page(divergent_battle)->values[0].i == canonical);
	assert(heap_get_page(divergent_battle)->values[2].i == canonical);
	assert(heap_get_page(canonical)->values[2].i == canonical_callback);
	assert(heap_get_page(old_alias)->values[0].i == 0 && heap[old_alias].ref == 1);
	puts("PASS: embedded value identity takes priority over a divergent earlier Wrap alias");
	int legacy = object(LEGACY);
	struct page *legacy_roots = list(legacy, -1);
	struct buffer v1 = {0};
	buffer_write_bytes(&v1, (const uint8_t *)"XS4S\1", 6);
	buffer_write_int32(&v1, 1);
	buffer_write_int8(&v1, SV_STRUCT); buffer_write_int32(&v1, LEGACY); buffer_write_int32(&v1, 2);
	buffer_write_int8(&v1, SV_INT); buffer_write_int32(&v1, 4321);
	buffer_write_int8(&v1, SV_STRING); buffer_write_int32(&v1, 6); buffer_write_bytes(&v1, (const uint8_t *)"legacy", 6);
	path = savedir_path("legacy.asd"); write_bytes(path, v1.buf, v1.index); free(path); free(v1.buf);
	assert(struct_save_file("legacy.asd", legacy_roots, true, true));
	assert(heap_get_page(legacy)->values[0].i == 4321);
	assert(!strcmp(heap_get_string(heap_get_page(legacy)->values[1].i)->text, "legacy"));
	puts("PASS: existing XS4S1 scalar/string saves remain readable");
	check_original9_format(legacy, legacy_roots);
#ifndef STRUCT_SAVE_BASELINE
	// Break the fixture's explicit self-cycle, then verify every graph owner.
	heap_unref(heap_get_page(fresh_battle)->values[5].i);
	heap_get_page(fresh_battle)->values[5].i = -1;
	heap_get_page(fresh_battle)->values[6].i = 1;
	heap_unref(heap_get_page(divergent_battle)->values[5].i);
	heap_get_page(divergent_battle)->values[5].i = -1;
	heap_get_page(divergent_battle)->values[6].i = 1;
	sg_unref(root); sg_unref(battle); sg_unref(player);
	sg_unref(fresh); sg_unref(fresh_player); sg_unref(legacy);
	sg_unref(divergent); sg_unref(divergent_battle); sg_unref(canonical); sg_unref(old_alias);
	assert(live_slots() == 0);
	puts("PASS: discarding restored graphs releases all owned references and string/delegate resources");
#endif
	free_page(saved_roots); free_page(fresh_roots); free_page(legacy_roots);
	free_page(one_root); free_page(divergent_roots);
#ifndef STRUCT_SAVE_BASELINE
	if (argc == 3)
		check_game_metadata(argv[2]);
#endif
	return 0;
}
