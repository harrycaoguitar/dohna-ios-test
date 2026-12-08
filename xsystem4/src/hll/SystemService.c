/* Copyright (C) 2019 Nunuhara Cabbage <nunuhara@haniwa.technology>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, see <http://gnu.org/licenses/>.
 */

#include <string.h>
#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOGDI
#define NOUSER
#define NOMINMAX
#include <windows.h>
#else
#include <sys/utsname.h>
#include <unistd.h>
#endif
#ifdef __linux__
#include <sys/sysinfo.h>
#endif
#include "system4/ain.h"
#include "system4/string.h"
#include "system4/utfsjis.h"

#include "cJSON.h"
#include "input.h"
#include "gfx/gfx.h"
#include "mixer.h"
#include "savedata.h"
#include "vm.h"
#include "xsystem4.h"
#include "hll.h"
#include "system4/file.h"
#include "system4/hashtable.h"
#include "vm/heap.h"
#include "vm/page.h"
#include "iarray.h"

// The game uses these variables to pass a load request across system.Reset.
// Keep the strings outside the VM heap and across module reinitialization.
static struct game_variable {
	struct string *key;
	struct string *value;
} *game_variables;
static int nr_game_variables;

static struct string **backup_save_names;
static size_t nr_backup_save_names;

static void SystemService_AddBackupSaveFileName(struct string *name)
{
	if (!name || !name->size) return;
	for (size_t i = 0; i < nr_backup_save_names; i++)
		if (!strcmp(backup_save_names[i]->text, name->text)) return;
	backup_save_names = xrealloc(backup_save_names, (nr_backup_save_names + 1) * sizeof(*backup_save_names));
	backup_save_names[nr_backup_save_names++] = string_dup(name);
}

static void SystemService_BackupSaveFile(void)
{
	for (size_t i = 0; i < nr_backup_save_names; i++)
		if (!backup_save_file(backup_save_names[i]->text))
			WARNING("Could not back up save file: %s", display_sjis0(backup_save_names[i]->text));
}

static void SystemService_ModuleFini(void)
{
	for (size_t i = 0; i < nr_backup_save_names; i++) free_string(backup_save_names[i]);
	free(backup_save_names); backup_save_names = NULL; nr_backup_save_names = 0;
}

static int game_variable_index(const struct string *key)
{
	for (int i = 0; i < nr_game_variables; i++)
		if (!strcmp(game_variables[i].key->text, key->text))
			return i;
	return -1;
}

static bool SystemService_GameVariable_IsExist(struct string *key)
{
	return game_variable_index(key) >= 0;
}

static void SystemService_GameVariable_Set(struct string *key, struct string *value)
{
	int i = game_variable_index(key);
	if (i < 0) {
		i = nr_game_variables++;
		game_variables = xrealloc(game_variables, nr_game_variables * sizeof(*game_variables));
		game_variables[i].key = string_ref(key);
	} else {
		free_string(game_variables[i].value);
	}
	game_variables[i].value = string_ref(value);
}

static struct string *SystemService_GameVariable_Get(struct string *key)
{
	int i = game_variable_index(key);
	return string_ref(i >= 0 ? game_variables[i].value : &EMPTY_STRING);
}

static int SystemService_GameVariable_NumofKey(void)
{
	return nr_game_variables;
}

static struct string *SystemService_GameVariable_GetKey(int i)
{
	return string_ref(i >= 0 && i < nr_game_variables ? game_variables[i].key : &EMPTY_STRING);
}

static void SystemService_GameVariable_Erase(struct string *key)
{
	int i = game_variable_index(key);
	if (i < 0)
		return;
	free_string(game_variables[i].key);
	free_string(game_variables[i].value);
	nr_game_variables--;
	memmove(game_variables + i, game_variables + i + 1,
		(nr_game_variables - i) * sizeof(*game_variables));
}

#if (defined(__i386__) || defined(__x86_64__)) && defined(__GNUC__)
#include <cpuid.h>
#endif

static int SystemService_GetMixerName(int n, struct string **name)
{
	const char *r = mixer_get_name(n);
	if (!r)
		return 0;
	*name = make_string(r, strlen(r));
	return 1;
}

static bool SystemService_GetMixerDefaultVolume(int n, int *volume)
{
	if (n < 0 || (unsigned)n >= config.mixer_nr_channels)
		return false;
	*volume = config.mixer_volumes[n];
	return true;
}

static bool SystemService_SetMixerName(int n, struct string *name)
{
	return mixer_set_name(n, name->text);
}

static int SystemService_GetGameVersion(void)
{
	return ain->game_version;
}

static void SystemService_GetGameName(struct string **game_name)
{
	if (*game_name)
		free_string(*game_name);
	*game_name = cstr_to_string(config.game_name);
}

HLL_WARN_UNIMPLEMENTED(false, bool, SystemService, AddURLMenu, struct string *title, struct string *url);

static bool SystemService_IsFullScreen(void)
{
	return gfx_is_fullscreen();
}

static bool SystemService_ChangeNormalScreen(void)
{
	return gfx_set_fullscreen(false);
}

static bool SystemService_ChangeFullScreen(void)
{
	return gfx_set_fullscreen(true);
}

HLL_WARN_UNIMPLEMENTED(false, bool, SystemService, InitMainWindowPosAndSize);

//static bool SystemService_UpdateView(void);
HLL_QUIET_UNIMPLEMENTED(false, bool, SystemService, UpdateView);

static int SystemService_GetViewWidth(void)
{
	return config.view_width;
}

static int SystemService_GetViewHeight(void)
{
	return config.view_height;
}

static bool SystemService_MoveMouseCursorPosImmediately(int x, int y)
{
	mouse_set_pos(x, y);
	return true;
}

static bool SystemService_SetHideMouseCursorByGame(bool hide)
{
	return mouse_show_cursor(!hide);
}

//bool SystemService_GetHideMouseCursorByGame(void);
HLL_WARN_UNIMPLEMENTED(false, bool, SystemService, SetUsePower2Texture, bool use);
//bool SystemService_GetUsePower2Texture(void);
HLL_WARN_UNIMPLEMENTED(true, bool, SystemService, SetAntiAliasingMode, int mode);
//int SystemService_GetAntiAliasingMode(void);

enum window_settings_asect_ratio {
	ASPECT_RATIO_NORMAL,
	ASPECT_RATIO_FIXED
};

enum window_settings_scaling_type {
	SCALING_NORMAL,
	SCALING_BICUBIC,
};

struct window_settings {
	enum window_settings_asect_ratio aspect_ratio;
	enum window_settings_scaling_type scaling_type;
	bool wait_vsync;
	bool record_pos_size;
	bool minimize_by_full_screen_inactive;
	bool back_to_title_confirm;
	bool close_game_confirm;
};

static struct window_settings window_settings = {
	.aspect_ratio = ASPECT_RATIO_NORMAL,
	.scaling_type = SCALING_NORMAL,
	.wait_vsync = false,
	.record_pos_size = false,
	.minimize_by_full_screen_inactive = true,
	.back_to_title_confirm = true,
	.close_game_confirm = true,
};

enum window_settings_id {
	WINDOW_SETTINGS_ASPECT_RATIO = 0,
	WINDOW_SETTINGS_SCALING_TYPE = 1,
	WINDOW_SETTINGS_WAIT_VSYNC = 2,
	WINDOW_SETTINGS_RECORD_POS_SIZE = 3,
	WINDOW_SETTINGS_MINIMIZE_BY_FULL_SCREEN_INACTIVE = 4,
	WINDOW_SETTINGS_BACK_TO_TITLE_CONFIRM = 5,
	WINDOW_SETTINGS_CLOSE_GAME_CONFIRM = 6,
};

// System 4.3: idle, keyboard/joypad input, and advancing a message.
#define NR_MOUSE_CURSOR_CONFIG 3
static int mouse_cursor_config[NR_MOUSE_CURSOR_CONFIG] = {0};

static bool save_window_settings(void)
{
	cJSON *root = cJSON_CreateObject();
	cJSON_AddBoolToObject(root, "wait_vsync", window_settings.wait_vsync);
	cJSON *cursor = cJSON_AddArrayToObject(root, "cursor_policies");
	for (int i = 0; i < NR_MOUSE_CURSOR_CONFIG; i++)
		cJSON_AddItemToArray(cursor, cJSON_CreateBool(mouse_cursor_config[i] != 0));
	bool saved = save_json("WindowSetting.json", root);
	cJSON_Delete(root);
	return saved;
}

static void load_window_settings(void)
{
	cJSON *root = load_json("WindowSetting.json");
	if (!root)
		return;
	cJSON *v;
	if ((v = cJSON_GetObjectItem(root, "wait_vsync"))) {
		window_settings.wait_vsync = cJSON_IsTrue(v);
		gfx_set_wait_vsync(window_settings.wait_vsync);
	}
	cJSON *cursor = cJSON_GetObjectItemCaseSensitive(root, "cursor_policies");
	if (cursor) {
		bool valid = cJSON_IsArray(cursor) && cJSON_GetArraySize(cursor) == NR_MOUSE_CURSOR_CONFIG;
		for (int i = 0; valid && i < NR_MOUSE_CURSOR_CONFIG; i++)
			valid = cJSON_IsBool(cJSON_GetArrayItem(cursor, i));
		if (valid) for (int i = 0; i < NR_MOUSE_CURSOR_CONFIG; i++) {
			mouse_cursor_config[i] = cJSON_IsTrue(cJSON_GetArrayItem(cursor, i));
			mouse_set_cursor_config(i, mouse_cursor_config[i] != 0);
		}
		else WARNING("Invalid cursor policies in WindowSetting.json");
	}
	cJSON_Delete(root);
}

static bool SystemService_SetWindowSetting(int type, int value)
{
	switch (type) {
	case WINDOW_SETTINGS_ASPECT_RATIO:
		window_settings.aspect_ratio = value;
		break;
	case WINDOW_SETTINGS_SCALING_TYPE:
		window_settings.scaling_type = value;
		break;
	case WINDOW_SETTINGS_WAIT_VSYNC:
		window_settings.wait_vsync = value;
		gfx_set_wait_vsync(value);
		break;
	case WINDOW_SETTINGS_RECORD_POS_SIZE:
		window_settings.record_pos_size = value;
		break;
	case WINDOW_SETTINGS_MINIMIZE_BY_FULL_SCREEN_INACTIVE:
		window_settings.minimize_by_full_screen_inactive = value;
		break;
	case WINDOW_SETTINGS_BACK_TO_TITLE_CONFIRM:
		window_settings.back_to_title_confirm = value;
		break;
	case WINDOW_SETTINGS_CLOSE_GAME_CONFIRM:
		window_settings.close_game_confirm = value;
		break;
	default:
		WARNING("Invalid window setting type: %d", type);
		return false;
	}
	return save_window_settings();
}

static bool SystemService_GetWindowSetting(int type, int *value)
{
	switch (type) {
	case WINDOW_SETTINGS_ASPECT_RATIO:
		*value = window_settings.aspect_ratio;
		break;
	case WINDOW_SETTINGS_SCALING_TYPE:
		*value = window_settings.scaling_type;
		break;
	case WINDOW_SETTINGS_WAIT_VSYNC:
		*value = window_settings.wait_vsync;
		break;
	case WINDOW_SETTINGS_RECORD_POS_SIZE:
		*value = window_settings.record_pos_size;
		break;
	case WINDOW_SETTINGS_MINIMIZE_BY_FULL_SCREEN_INACTIVE:
		*value = window_settings.minimize_by_full_screen_inactive;
		break;
	case WINDOW_SETTINGS_BACK_TO_TITLE_CONFIRM:
		*value = window_settings.back_to_title_confirm;
		break;
	case WINDOW_SETTINGS_CLOSE_GAME_CONFIRM:
		*value = window_settings.close_game_confirm;
		break;
	default:
		WARNING("Invalid window setting type: %d", type);
		return false;
	}
	return true;
}


static bool SystemService_SetMouseCursorConfig(int type, int value)
{
	if (type < 0 || type >= NR_MOUSE_CURSOR_CONFIG) {
		WARNING("Invalid mouse cursor config type: %d", type);
		return false;
	}
	mouse_cursor_config[type] = value;
	mouse_set_cursor_config(type, value != 0);
	return save_window_settings();
}

static bool SystemService_GetMouseCursorConfig(int type, int *value)
{
	if (type < 0 || type >= NR_MOUSE_CURSOR_CONFIG) {
		WARNING("Invalid mouse cursor config type: %d", type);
		return false;
	}
	// XXX: the value returned here is always 1 or 0
	*value = !!mouse_cursor_config[type];
	return true;
}

#define SYSTEM_SNAPSHOT_MAGIC 0x31565353 /* SSV1 */
#define SYSTEM_SNAPSHOT_VERSION 1
#define SYSTEM_SNAPSHOT_SETTINGS 7

static bool system_snapshot_transport_key(const struct string *key)
{
	// ResetLoadManager consumes these before loading a save. Restoring an old
	// request would make the next reset reopen the previous save again.
	return !strcmp(key->text, "ResetLoadTargetIndex") || !strcmp(key->text, "ResetLoadType");
}

static bool system_snapshot_page(const struct page *page)
{
	return page && page->type == ARRAY_PAGE && page->a_type == AIN_ARRAY_INT &&
		page->array.rank == 1 && page->array.elem_slots <= 1;
}

static void system_snapshot_free_variables(struct game_variable *variables, int count)
{
	for (int i = 0; i < count; i++) {
		if (variables[i].key)
			free_string(variables[i].key);
		if (variables[i].value)
			free_string(variables[i].value);
	}
	free(variables);
}

static void system_snapshot_write_string(struct iarray_writer *out, const struct string *s)
{
	iarray_write(out, s->size);
	for (int i = 0; i < s->size; i++)
		iarray_write(out, (unsigned char)s->text[i]);
}

static struct string *system_snapshot_read_string(struct iarray_reader *in)
{
	if (in->pos == in->size)
		return NULL;
	int len = iarray_read(in);
	if (len < 0 || (unsigned)len > in->size - in->pos)
		return NULL;
	struct string *s = string_alloc(len);
	for (int i = 0; i < len; i++) {
		int byte = iarray_read(in);
		if (byte < 0 || byte > 255) {
			free_string(s);
			return NULL;
		}
		s->text[i] = byte;
	}
	return s;
}

static bool SystemService_Save(struct page **buffer)
{
	if (!buffer || (*buffer && !system_snapshot_page(*buffer)))
		return false;
	int settings[SYSTEM_SNAPSHOT_SETTINGS] = {
		window_settings.aspect_ratio, window_settings.scaling_type, window_settings.wait_vsync,
		window_settings.record_pos_size, window_settings.minimize_by_full_screen_inactive,
		window_settings.back_to_title_confirm, window_settings.close_game_confirm
	};
	for (int i = 0; i < SYSTEM_SNAPSHOT_SETTINGS; i++)
		if (settings[i] < 0 || settings[i] > 1)
			return false;
	int count = 0;
	size_t words = 7 + SYSTEM_SNAPSHOT_SETTINGS + NR_MOUSE_CURSOR_CONFIG;
	for (int i = 0; i < nr_game_variables; i++) {
		if (system_snapshot_transport_key(game_variables[i].key))
			continue;
		size_t size = (size_t)game_variables[i].key->size + game_variables[i].value->size + 2;
		if (size > INT_MAX || words > INT_MAX - size)
			return false;
		words += size;
		count++;
	}
	struct iarray_writer out;
	iarray_init_writer(&out, NULL);
	iarray_write(&out, SYSTEM_SNAPSHOT_MAGIC);
	iarray_write(&out, SYSTEM_SNAPSHOT_VERSION);
	iarray_write(&out, AIN_STRING);
	iarray_write(&out, AIN_STRING);
	iarray_write(&out, SYSTEM_SNAPSHOT_SETTINGS);
	for (int i = 0; i < SYSTEM_SNAPSHOT_SETTINGS; i++)
		iarray_write(&out, settings[i]);
	iarray_write(&out, NR_MOUSE_CURSOR_CONFIG);
	for (int i = 0; i < NR_MOUSE_CURSOR_CONFIG; i++)
		iarray_write(&out, mouse_cursor_config[i]);
	iarray_write(&out, count);
	for (int i = 0; i < nr_game_variables; i++) {
		if (system_snapshot_transport_key(game_variables[i].key))
			continue;
		system_snapshot_write_string(&out, game_variables[i].key);
		system_snapshot_write_string(&out, game_variables[i].value);
	}
	struct page *saved = iarray_to_page(&out);
	iarray_free_writer(&out);
	if (*buffer) {
		delete_page_vars(*buffer);
		free_page(*buffer);
	}
	*buffer = saved;
	return true;
}

static bool SystemService_Load(struct page **buffer)
{
	if (!buffer || !system_snapshot_page(*buffer))
		return false;
	struct iarray_reader in;
	iarray_init_reader(&in, *buffer, NULL);
	if (in.size < 7 + SYSTEM_SNAPSHOT_SETTINGS + 1 ||
		iarray_read(&in) != SYSTEM_SNAPSHOT_MAGIC ||
		iarray_read(&in) != SYSTEM_SNAPSHOT_VERSION || iarray_read(&in) != AIN_STRING ||
		iarray_read(&in) != AIN_STRING || iarray_read(&in) != SYSTEM_SNAPSHOT_SETTINGS)
		return false;
	int settings[SYSTEM_SNAPSHOT_SETTINGS];
	for (int i = 0; i < SYSTEM_SNAPSHOT_SETTINGS; i++) {
		settings[i] = iarray_read(&in);
		if (settings[i] < 0 || settings[i] > 1)
			return false;
	}
	int nr_cursor = iarray_read(&in);
	// Existing SSV1 snapshots contain only the idle policy. New policies
	// default to disabled when loading those snapshots.
	if ((nr_cursor != 1 && nr_cursor != NR_MOUSE_CURSOR_CONFIG)
			|| in.size - in.pos < (unsigned)nr_cursor + 1)
		return false;
	int cursor[NR_MOUSE_CURSOR_CONFIG] = {0};
	for (int i = 0; i < nr_cursor; i++)
		cursor[i] = iarray_read(&in);
	int count = iarray_read(&in);
	if (count < 0 || (unsigned)count > (in.size - in.pos) / 2)
		return false;
	int transport_count = 0;
	for (int i = 0; i < nr_game_variables; i++)
		transport_count += system_snapshot_transport_key(game_variables[i].key);
	struct game_variable *next = xcalloc(count + transport_count, sizeof(*next));
	struct hash_table *keys = ht_create(64);
	for (int i = 0; i < count; i++) {
		next[i].key = system_snapshot_read_string(&in);
		if (!next[i].key || system_snapshot_transport_key(next[i].key))
			goto invalid;
		void *duplicate;
		if (_ht_get(keys, next[i].key->text, &duplicate))
			goto invalid;
		ht_put(keys, next[i].key->text, (void *)1);
		next[i].value = system_snapshot_read_string(&in);
		if (!next[i].value)
			goto invalid;
	}
	if (in.error || !iarray_end(&in))
		goto invalid;
	int total = count;
	for (int i = 0; i < nr_game_variables; i++) {
		if (system_snapshot_transport_key(game_variables[i].key)) {
			next[total].key = string_ref(game_variables[i].key);
			next[total++].value = string_ref(game_variables[i].value);
		}
	}
	ht_free(keys);
	struct game_variable *old = game_variables;
	int old_count = nr_game_variables;
	game_variables = next;
	nr_game_variables = total;
	window_settings = (struct window_settings) {
		settings[0], settings[1], settings[2], settings[3], settings[4], settings[5], settings[6]
	};
	memcpy(mouse_cursor_config, cursor, sizeof(cursor));
	for (int i = 0; i < NR_MOUSE_CURSOR_CONFIG; i++)
		mouse_set_cursor_config(i, cursor[i] != 0);
	gfx_set_wait_vsync(window_settings.wait_vsync);
	system_snapshot_free_variables(old, old_count);
	return true;
invalid:
	ht_free(keys);
	system_snapshot_free_variables(next, count);
	return false;
}

//bool SystemService_RunProgram(struct string *program_file_name, struct string *parameter);
//bool SystemService_IsOpenedMutex(struct string *mutex_name);

void SystemService_GetGameFolderPath(struct string **folder_path)
{
	char *sjis = utf2sjis(config.game_dir, 0);
	*folder_path = make_string(sjis, strlen(sjis));
	free(sjis);
}

static void SystemService_SetInfoString(struct string **out, const char *text)
{
	struct string *value = cstr_to_string(text);
	if (*out)
		free_string(*out);
	*out = value;
}

static int memory_megabytes(uint64_t amount, unsigned int unit)
{
	const uint64_t megabyte = 1024 * 1024;
	if (unit && amount > (uint64_t)INT_MAX * megabyte / unit)
		return INT_MAX;
	return amount * unit / megabyte;
}

static void SystemService_GetMemoryInfo(int *max, int *use)
{
	*max = SDL_GetSystemRAM();
	*use = 0;
#ifdef __linux__
	struct sysinfo info;
	if (sysinfo(&info) == 0) {
		*max = memory_megabytes(info.totalram, info.mem_unit);
		*use = memory_megabytes(info.totalram - info.freeram, info.mem_unit);
		return;
	}
#elif defined(_WIN32)
	MEMORYSTATUSEX info = { .dwLength = sizeof(info) };
	if (GlobalMemoryStatusEx(&info)) {
		*max = memory_megabytes(info.ullTotalPhys, 1);
		*use = memory_megabytes(info.ullTotalPhys - info.ullAvailPhys, 1);
		return;
	}
#elif defined(_SC_PHYS_PAGES) && defined(_SC_AVPHYS_PAGES)
	long page_size = sysconf(_SC_PAGESIZE);
	long total_pages = sysconf(_SC_PHYS_PAGES);
	long free_pages = sysconf(_SC_AVPHYS_PAGES);
	if (page_size > 0 && total_pages >= 0 && free_pages >= 0 && free_pages <= total_pages) {
		*max = memory_megabytes(total_pages, page_size);
		*use = memory_megabytes(total_pages - free_pages, page_size);
		return;
	}
#endif
}

static void SystemService_GetCPUInfo(struct string **vendor_name, int *signature,
		int *cpu_flag, struct string **brand_name)
{
	char vendor[13] = {0};
	char brand[49] = {0};
	*signature = 0;
	*cpu_flag = 0;
#if (defined(__i386__) || defined(__x86_64__)) && defined(__GNUC__)
	unsigned int eax, ebx, ecx, edx;
	if (__get_cpuid(0, &eax, &ebx, &ecx, &edx)) {
		memcpy(vendor, &ebx, 4);
		memcpy(vendor + 4, &edx, 4);
		memcpy(vendor + 8, &ecx, 4);
	}
	if (__get_cpuid(1, &eax, &ebx, &ecx, &edx)) {
		*signature = eax;
		*cpu_flag = edx;
	}
	if (__get_cpuid_max(0x80000000, NULL) >= 0x80000004) {
		for (unsigned int i = 0; i < 3; i++) {
			__get_cpuid(0x80000002 + i, &eax, &ebx, &ecx, &edx);
			memcpy(brand + i * 16, &eax, 4);
			memcpy(brand + i * 16 + 4, &ebx, 4);
			memcpy(brand + i * 16 + 8, &ecx, 4);
			memcpy(brand + i * 16 + 12, &edx, 4);
		}
	}
#endif
	const char *fallback_brand = SDL_GetPlatform();
#ifndef _WIN32
	struct utsname info;
	if (uname(&info) == 0)
		fallback_brand = info.machine;
#endif
	SystemService_SetInfoString(vendor_name, vendor);
	SystemService_SetInfoString(brand_name, brand[0] ? brand : fallback_brand);
}

static void SystemService_GetOSInfo(struct string **text)
{
#ifndef _WIN32
	struct utsname info;
	if (uname(&info) == 0) {
		char description[512];
		snprintf(description, sizeof(description), "%s %s %s %s",
				SDL_GetPlatform(), info.sysname, info.release, info.machine);
		SystemService_SetInfoString(text, description);
		return;
	}
#endif
	SystemService_SetInfoString(text, SDL_GetPlatform());
}

static void SystemService_GetScreenInfo(struct string **text)
{
	SDL_DisplayMode mode;
	if (SDL_GetCurrentDisplayMode(0, &mode) == 0) {
		char description[128];
		snprintf(description, sizeof(description), "%dx%d %dHz %s",
				mode.w, mode.h, mode.refresh_rate, SDL_GetPixelFormatName(mode.format));
		SystemService_SetInfoString(text, description);
		return;
	}
	WARNING("Cannot query display mode: %s", SDL_GetError());
	SystemService_SetInfoString(text, SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "");
}

static void SystemService_GetTime(int *hour, int *min, int *sec)
{
	int ms;
	get_time(hour, min, sec, &ms);
}

static bool SystemService_IsResetOnce(void)
{
	return vm_reset_once;
}

static bool SystemService_IsResetOnce_Drapeko(struct string **text)
{
	*text = cstr_to_string("XXX TTT YYY"); // ???
	return vm_reset_once;
}

static char *get_manual_filename(void) {
	char *manual_path = path_join("Manual", "index.html");
	char *file_path = path_join(config.game_dir, manual_path);
	free(manual_path);
	return file_path;
}

static bool SystemService_IsExistPlayingManual(void) {
	char *filename = get_manual_filename();
	const bool exists = file_exists(filename);
	free(filename);
	return exists;
}

#ifndef _WIN32
static char *percent_encode(const char *str) {
	const char *hex = "0123456789ABCDEF";
	// Worst case all characters are percent-encoded
	char *encoded = xmalloc(strlen(str) * 3 + 1);

	char *p = encoded;
	while (*str) {
		const unsigned char c = *str++;
		if ((c >= 'a' && c <= 'z') ||
			(c >= 'A' && c <= 'Z') ||
			(c >= '0' && c <= '9') ||
			c == '-' || c == '_' || c == '.' || c == '~' || c == '/') {
			*p++ = (char)c;
		} else {
			*p++ = '%';
			*p++ = hex[c >> 4];
			*p++ = hex[c & 15];
		}
	}

	*p = '\0';
	return encoded;
}
#endif

static void SystemService_OpenPlayingManual(void) {
	if (!SystemService_IsExistPlayingManual()) {
		return;
	}
#ifdef __ANDROID__
	const int COMMAND_OPEN_PLAYING_MANUAL = 0x8000;
	SDL_AndroidSendMessage(COMMAND_OPEN_PLAYING_MANUAL, 0);
#else
	char *filename = get_manual_filename();

	char *real_path = realpath_utf8(filename);
	free(filename);
	if (!real_path) {
		return;
	}

#ifdef _WIN32
	const char *prefix = "file:///";
	char *path_component = real_path;
#else
	const char *prefix = "file://";
	char *path_component = percent_encode(real_path);
	free(real_path);
#endif
	char *url = xmalloc(strlen(prefix) + strlen(path_component) + 1);
	strcpy(url, prefix);
	strcat(url, path_component);

	if (SDL_OpenURL(url) < 0) {
		WARNING("Failed to open manual at '%s': %s", url, SDL_GetError());
	}

	free(url);
	free(path_component);
#endif
}

//static bool SystemService_IsExistSystemMessage(void);
HLL_QUIET_UNIMPLEMENTED(false, bool, SystemService, IsExistSystemMessage);
//static bool SystemService_PopSystemMessage(int *message);

static void SystemService_RestrainScreensaver(void) { }

//static int SystemService_Debug_GetUseVideoMemorySize(void);

// Rance 01
static void SystemService_Rance0123456789(struct string **text)
{
	*text = cstr_to_string("-RANCE010ECNAR-");
}

// Rance 01 trial edition
static void SystemService_XXXXX01XXXXXXXX(struct string **text)
{
	*text = cstr_to_string("RANCE01RANCEKAKKOII");
}

// Drapeko
static void SystemService_Test(struct string **text)
{
	*text = cstr_to_string("DELETE ALL 758490275489207548093");
}

// Drapeko trial edition
static void SystemService_DRPKT(struct string **text)
{
	*text = cstr_to_string("DRPKT QWERTY NUFUAUEO 75849027582754829");
}

// Rance 9
static void SystemService_Rance96161988(struct string **text) {
	*text = cstr_to_string("=Rance99/RANCE99=");
}

// Pascha3 Plus Contents
static void SystemService_XXX(struct string **text) {
	*text = cstr_to_string("FORMAT HDD ERASE 578205024758284076520478254092784789752384758204687293");
}

// Busou Shoujotai Blade Briders
static void SystemService_GetSystemBufferName(struct string **text) {
	*text = cstr_to_string("xxx4wxx:xxxx-xxxxxfx5x3");
}

static void SystemService_PreLink(void);

static void SystemService_ModuleInit(void)
{
	load_window_settings();
}

HLL_LIBRARY(SystemService,
	    HLL_EXPORT(_PreLink, SystemService_PreLink),
	    HLL_EXPORT(Save, SystemService_Save),
	    HLL_EXPORT(Load, SystemService_Load),
	    HLL_EXPORT(GameVariable_IsExist, SystemService_GameVariable_IsExist),
	    HLL_EXPORT(GameVariable_Set, SystemService_GameVariable_Set),
	    HLL_EXPORT(GameVariable_Get, SystemService_GameVariable_Get),
	    HLL_EXPORT(GameVariable_NumofKey, SystemService_GameVariable_NumofKey),
	    HLL_EXPORT(GameVariable_GetKey, SystemService_GameVariable_GetKey),
	    HLL_EXPORT(GameVariable_Erase, SystemService_GameVariable_Erase),
	    HLL_EXPORT(_ModuleInit, SystemService_ModuleInit),
	    HLL_EXPORT(_ModuleFini, SystemService_ModuleFini),
	    HLL_EXPORT(AddBackupSaveFileName, SystemService_AddBackupSaveFileName),
	    HLL_EXPORT(BackupSaveFile, SystemService_BackupSaveFile),
	    HLL_EXPORT(GetMixerNumof, mixer_get_numof),
	    HLL_EXPORT(GetMixerName, SystemService_GetMixerName),
	    HLL_EXPORT(GetMixerVolume, mixer_get_volume),
	    HLL_EXPORT(GetMixerDefaultVolume, SystemService_GetMixerDefaultVolume),
	    HLL_EXPORT(GetMixerMute, mixer_get_mute),
	    HLL_EXPORT(SetMixerName, SystemService_SetMixerName),
	    HLL_EXPORT(SetMixerVolume, mixer_set_volume),
	    HLL_EXPORT(SetMixerMute, mixer_set_mute),
	    HLL_EXPORT(GetGameVersion, SystemService_GetGameVersion),
	    HLL_EXPORT(GetGameName, SystemService_GetGameName),
	    HLL_EXPORT(AddURLMenu, SystemService_AddURLMenu),
	    HLL_EXPORT(IsFullScreen, SystemService_IsFullScreen),
	    HLL_EXPORT(ChangeNormalScreen, SystemService_ChangeNormalScreen),
	    HLL_EXPORT(ChangeFullScreen, SystemService_ChangeFullScreen),
	    HLL_EXPORT(InitMainWindowPosAndSize, SystemService_InitMainWindowPosAndSize),
	    HLL_EXPORT(UpdateView, SystemService_UpdateView),
	    HLL_EXPORT(GetViewWidth, SystemService_GetViewWidth),
	    HLL_EXPORT(GetViewHeight, SystemService_GetViewHeight),
	    HLL_EXPORT(MoveMouseCursorPosImmediately, SystemService_MoveMouseCursorPosImmediately),
	    HLL_EXPORT(SetHideMouseCursorByGame, SystemService_SetHideMouseCursorByGame),
	    HLL_EXPORT(GetHideMouseCursorByGame, mouse_is_hidden_by_game),
	    HLL_EXPORT(SetUsePower2Texture, SystemService_SetUsePower2Texture),
	    HLL_TODO_EXPORT(GetUsePower2Texture, SystemService_GetUsePower2Texture),
	    HLL_EXPORT(SetAntiAliasingMode, SystemService_SetAntiAliasingMode),
	    HLL_TODO_EXPORT(GetAntiAliasingMode, SystemService_GetAntiAliasingMode),
	    HLL_EXPORT(SetWindowSetting, SystemService_SetWindowSetting),
	    HLL_EXPORT(GetWindowSetting, SystemService_GetWindowSetting),
	    HLL_EXPORT(SetMouseCursorConfig, SystemService_SetMouseCursorConfig),
	    HLL_EXPORT(GetMouseCursorConfig, SystemService_GetMouseCursorConfig),
	    HLL_TODO_EXPORT(RunProgram, SystemService_RunProgram),
	    HLL_TODO_EXPORT(IsOpenedMutex, SystemService_IsOpenedMutex),
	    HLL_EXPORT(GetGameFolderPath, SystemService_GetGameFolderPath),
	    HLL_EXPORT(GetDate, get_date),
	    HLL_EXPORT(GetTime, SystemService_GetTime),
	    HLL_EXPORT(IsResetOnce, SystemService_IsResetOnce),
	    HLL_EXPORT(OpenPlayingManual, SystemService_OpenPlayingManual),
	    HLL_EXPORT(IsExistPlayingManual, SystemService_IsExistPlayingManual),
	    HLL_EXPORT(IsExistSystemMessage, SystemService_IsExistSystemMessage),
	    HLL_TODO_EXPORT(PopSystemMessage, SystemService_PopSystemMessage),
	    HLL_EXPORT(GetCPUInfo, SystemService_GetCPUInfo),
	    HLL_EXPORT(GetMemoryInfo, SystemService_GetMemoryInfo),
	    HLL_EXPORT(GetOSInfo, SystemService_GetOSInfo),
	    HLL_EXPORT(GetScreenInfo, SystemService_GetScreenInfo),
	    HLL_EXPORT(RestrainScreensaver, SystemService_RestrainScreensaver),
	    HLL_TODO_EXPORT(Debug_GetUseVideoMemorySize, SystemService_Debug_GetUseVideoMemorySize),
	    HLL_EXPORT(Rance0123456789, SystemService_Rance0123456789),
	    HLL_EXPORT(XXXXX01XXXXXXXX, SystemService_XXXXX01XXXXXXXX),
	    HLL_EXPORT(GetSystemBufferName, SystemService_GetSystemBufferName),
	    HLL_EXPORT(XXX, SystemService_XXX),
	    HLL_EXPORT(Test, SystemService_Test),
	    HLL_EXPORT(DRPKT, SystemService_DRPKT),
	    HLL_EXPORT(Rance96161988, SystemService_Rance96161988)
	);

static struct ain_hll_function *get_fun(int libno, const char *name)
{
	int fno = ain_get_library_function(ain, libno, name);
	return fno >= 0 ? &ain->libraries[libno].functions[fno] : NULL;
}

static void SystemService_PreLink(void)
{
	struct ain_hll_function *fun;
	int libno = ain_get_library(ain, "SystemService");
	assert(libno >= 0);

	fun = get_fun(libno, "IsResetOnce");
	if (fun && fun->nr_arguments == 1) {
		static_library_replace(&lib_SystemService, "IsResetOnce",
				SystemService_IsResetOnce_Drapeko);
	}
}
