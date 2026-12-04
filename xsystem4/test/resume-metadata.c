#include <assert.h>
#include <string.h>
#include "system4/file.h"
#include "system4/savefile.h"

int main(void)
{
	const char *path = "test-resume-metadata.asd";
	const char *temp_path = "test-resume-metadata.asd.tmp";
	struct rsave_heap_frame frame = {
		.tag = RSAVE_LOCALS, .ref = 2, .seq = 17,
		.func = { .name = "Lambda", .id = 12 },
		.struct_ptr = 7, .env_slot = 3,
	};
	struct rsave_heap_array array = {
		.tag = RSAVE_ARRAY, .ref = 1, .seq = 18,
		.rank_minus_1 = 0, .root_rank = 1, .data_type = AIN_ARRAY_INT,
		.struct_type = { .name = "Node" }, .elem_slots = 2, .struct_refs = true,
	};
	void *heap[] = { &frame, &array };
	struct rsave image = {
		.version = RSAVE_XSYS4_AIN14_VERSION, .key = "test",
		.ip = { .return_addr = 120, .caller_func = "Lambda", .local_addr = 14, .func_id = 12 },
		.nr_heap_objs = 2, .heap = heap,
	};

	FILE *fp = fopen(path, "wb");
	assert(fp);
	assert(fputs("previous", fp) >= 0);
	assert(fclose(fp) == 0);

	assert(!replace_file_utf8(temp_path, path));
	fp = fopen(path, "rb");
	assert(fp);
	char old[9];
	assert(fgets(old, sizeof(old), fp) && !strcmp(old, "previous"));
	assert(fclose(fp) == 0);

	fp = fopen(temp_path, "wb");
	assert(fp);
	assert(rsave_write(&image, fp, true, 1) == SAVEFILE_SUCCESS);
	assert(fclose(fp) == 0);
	assert(replace_file_utf8(temp_path, path));
	assert(!file_exists(temp_path));

	enum savefile_error error;
	struct rsave *read = rsave_read(path, RSAVE_READ_ALL, &error);
	assert(read && error == SAVEFILE_SUCCESS);
	assert(read->version == image.version && read->ip.func_id == 12 && read->ip.local_addr == 14);
	assert(read->nr_heap_objs == 2);
	struct rsave_heap_frame *loaded_frame = read->heap[0];
	struct rsave_heap_array *loaded_array = read->heap[1];
	assert(loaded_frame->func.id == 12 && loaded_frame->env_slot == 3 && loaded_frame->struct_ptr == 7);
	assert(loaded_array->elem_slots == 2 && loaded_array->struct_refs);
	rsave_free(read);
	assert(remove(path) == 0);
	return 0;
}
