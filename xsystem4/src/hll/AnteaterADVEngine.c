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

#include <assert.h>
#include "system4/string.h"
#include "system4/utfsjis.h"

#include "vm/page.h"
#include "xsystem4.h"

#include "AnteaterADVEngine.h"
#include "iarray.h"
#include "hll.h"

/*
 * AnteaterADVEngine
 * -----------------
 * This library was first introduced in Shaman's Sanctuary, however the
 * functions existed as part of StoatSpriteEngine before that.
 */

struct adv_text_run {
	unsigned line;
	struct string *text;
	struct string *window_name;
};

struct adv_log {
	unsigned nr_lines;
	struct string **lines;
	unsigned nr_voices;
	int *voices;
	struct string **voice_names;
	struct string **voice_filters;
	unsigned nr_text_runs;
	struct adv_text_run *text_runs;
};

static bool enabled = true;
static bool voice_by_name = false;

// A circular buffer of logs.
#define LOG_BUFFER_SIZE 1000
static struct adv_log *logs = NULL;
static unsigned log_first;
static unsigned log_last;

static void AnteaterADVEngine_PreLink(void);

static void init_log(struct adv_log *log)
{
	log->lines = malloc(sizeof(struct string*));
	log->lines[0] = make_string("", 0);
	log->nr_lines = 1;
}

static void free_log(struct adv_log *log)
{
	for (unsigned i = 0; i < log->nr_lines; i++) {
		free_string(log->lines[i]);
	}
	free(log->lines);
	free(log->voices);
	if (log->voice_names) {
		for (unsigned i = 0; i < log->nr_voices; i++) {
			free_string(log->voice_names[i]);
		}
		free(log->voice_names);
	}
	if (log->voice_filters) {
		for (unsigned i = 0; i < log->nr_voices; i++)
			free_string(log->voice_filters[i]);
		free(log->voice_filters);
	}
	for (unsigned i = 0; i < log->nr_text_runs; i++) {
		free_string(log->text_runs[i].text);
		free_string(log->text_runs[i].window_name);
	}
	free(log->text_runs);
	*log = (struct adv_log){0};
}

// Ensure there is at least one log allocated
static void ensure_log(void)
{
	if (!logs) {
		logs = xcalloc(LOG_BUFFER_SIZE, sizeof(struct adv_log));
		init_log(&logs[0]);
		log_first = log_last = 0;
	}
}

static struct adv_log *current_log()
{
	ensure_log();
	return &logs[log_last];
}

static struct string **current_line(struct adv_log *log)
{
	assert(log->nr_lines);
	return &log->lines[log->nr_lines-1];
}

void ADVLogList_Clear(void)
{
	// XXX: this function works even if logging is disabled
	if (!logs) return;
	for (unsigned i = log_first;; i = (i + 1) % LOG_BUFFER_SIZE) {
		free_log(&logs[i]);
		if (i == log_last)
			break;
	}
	free(logs);
	logs = NULL;
}

void ADVLogList_AddText(struct string **text)
{
	if (!enabled) return;
	struct string **line = current_line(current_log());
	string_append(line, *text);
}

void ADVLogList_AddNewLine(void)
{
	if (!enabled) return;
	struct adv_log *log = current_log();
	log->lines = xrealloc_array(log->lines, log->nr_lines, log->nr_lines+1, sizeof(struct string*));
	log->lines[log->nr_lines++] = make_string("", 0);
}

void ADVLogList_AddNewPage(void)
{
	if (!enabled) return;
	ensure_log();
	log_last = (log_last + 1) % LOG_BUFFER_SIZE;
	if (log_last == log_first) {
		free_log(&logs[log_first]);
		log_first = (log_first + 1) % LOG_BUFFER_SIZE;
	}
	init_log(&logs[log_last]);
}

static void add_log_voice(int voice_no, struct string *name, struct string *filter)
{
	struct adv_log *log = current_log();
	unsigned count = log->nr_voices;
	if (!log->voices)
		log->voices = xcalloc(count + 1, sizeof(*log->voices));
	else
		log->voices = xrealloc_array(log->voices, count, count + 1, sizeof(*log->voices));
	if (!log->voice_names) {
		log->voice_names = xcalloc(count + 1, sizeof(*log->voice_names));
		for (unsigned i = 0; i < count; i++)
			log->voice_names[i] = string_ref(&EMPTY_STRING);
	} else {
		log->voice_names = xrealloc_array(log->voice_names, count, count + 1, sizeof(*log->voice_names));
	}
	if (!log->voice_filters) {
		log->voice_filters = xcalloc(count + 1, sizeof(*log->voice_filters));
		for (unsigned i = 0; i < count; i++)
			log->voice_filters[i] = string_ref(&EMPTY_STRING);
	} else {
		log->voice_filters = xrealloc_array(log->voice_filters, count, count + 1, sizeof(*log->voice_filters));
	}
	log->voices[count] = voice_no;
	log->voice_names[count] = string_ref(name ? name : &EMPTY_STRING);
	log->voice_filters[count] = string_ref(filter ? filter : &EMPTY_STRING);
	log->nr_voices++;
}

void ADVLogList_AddVoice(int voice_no)
{
	if (!enabled) return;
	add_log_voice(voice_no, NULL, NULL);
}

void ADVLogList_SetEnable(bool on)
{
	enabled = on;
}

bool ADVLogList_IsEnable(void)
{
	return enabled;
}

int ADVLogList_GetNumofADVLog(void)
{
	if (!logs) return 1;
	return (log_last - log_first + LOG_BUFFER_SIZE) % LOG_BUFFER_SIZE + 1;
}

static struct adv_log *log_entry(int log_no)
{
	// NOTE: AnteaterADVEngine.dll segfaults on invalid index
	ensure_log();
	if (log_no < 0 || (unsigned)log_no >= ADVLogList_GetNumofADVLog())
		VM_ERROR("Invalid log number: %d", log_no);
	return &logs[(log_first + log_no) % LOG_BUFFER_SIZE];
}

int ADVLogList_GetNumofADVLogText(int log_no)
{
	return log_entry(log_no)->nr_lines;
}

void ADVLogList_GetADVLogText(int log_no, int line_no, struct string **text)
{
	struct adv_log *log = log_entry(log_no);
	// NOTE: AnteaterADVEngine.dll segfaults on invalid index
	if (line_no < 0 || (unsigned)line_no >= log->nr_lines)
		VM_ERROR("Invalid line number: %d", line_no);

	*text = string_ref(log->lines[line_no]);
}

int ADVLogList_GetNumofADVLogVoice(int log_no)
{
	return log_entry(log_no)->nr_voices;
}

int ADVLogList_GetADVLogVoice(int log_no, int voice_no)
{
	struct adv_log *log = log_entry(log_no);
	if (voice_no < 0 || (unsigned)voice_no >= log->nr_voices)
		VM_ERROR("Invalid voice number: %d", voice_no);

	return log->voices[voice_no];
}

int ADVLogList_GetADVLogVoiceLast(int log_no)
{
	struct adv_log *log = log_entry(log_no);
	unsigned nr_voices = log->nr_voices;
	if (!nr_voices)
		return 0;
	return log->voices[nr_voices - 1];
}

bool ADVLogList_Save(struct page **iarray)
{
	// 0x64 <- 'A'
	// 0x68 <- 'D'
	// 0x76 <- 'L'
	// 0x0  <- end of header
	// 0x0  <- ???
	// n    <- number of pages (min 1)
	// n    <- number of lines in page (min 1)
	// ...  <- strings (one per line)
	// n    <- number of voices in page
	// ...  <- integers (one per voice)
	// 0x1  <- ???
	ensure_log();

	// encode log as array of integers
	struct iarray_writer b;
	iarray_init_writer(&b, "ADL");
	iarray_write(&b, 0);
	int nr_logs = ADVLogList_GetNumofADVLog();
	iarray_write(&b, nr_logs);
	for (unsigned i = 0; i < nr_logs; i++) {
		struct adv_log *log = &logs[(log_first + i) % LOG_BUFFER_SIZE];
		iarray_write(&b, log->nr_lines);
		for (unsigned i = 0; i < log->nr_lines; i++) {
			iarray_write_string(&b, log->lines[i]);
		}
		iarray_write(&b, log->nr_voices);
		for (unsigned i = 0; i < log->nr_voices; i++) {
			if (voice_by_name)
				iarray_write_string(&b, log->voice_names[i]);
			else
				iarray_write(&b, log->voices[i]);
		}
	}
	iarray_write(&b, 1);

	// write integers into caller array variable
	if (*iarray) {
		delete_page_vars(*iarray);
		free_page(*iarray);
	}
	*iarray = iarray_to_page(&b);
	iarray_free_writer(&b);
	return true;
}

bool ADVLogList_Load(struct page **data)
{
	if (!(*data))
		return false;
	struct iarray_reader r;
	iarray_init_reader(&r, *data, "ADL");
	if (iarray_read(&r))
		return false;

	ADVLogList_Clear();

	int nr_pages = iarray_read(&r);
	if (nr_pages < 0 || nr_pages > 10000) {
		WARNING("Invalid value for nr_pages: %d", nr_pages);
		goto error;
	}

	// XXX: For whatever reason this function always creates a blank page 0,
	//      and then loads the input pages after that. So a consecutive save
	//      and load will increase all page numbers by 1.
	ensure_log();

	for (int i = 1; i < nr_pages + 1; i++) {
		ADVLogList_AddNewPage();
		struct adv_log *log = current_log();
		int nr_lines = iarray_read(&r);
		if (nr_lines <= 0 || nr_lines > 10000) {
			WARNING("Invalid value for nr_lines[%d]: %d", i, nr_lines);
			goto error;
		}

		free_log(log);
		log->lines = xcalloc(nr_lines, sizeof(struct string*));
		for (int i = 0; i < nr_lines; i++) {
			log->lines[i] = iarray_read_string(&r);
		}
		log->nr_lines = nr_lines;

		int nr_voices = iarray_read(&r);
		if (nr_voices < 0 || nr_voices > 10000) {
			WARNING("Invalid value for nr_voices[%d]: %d", i, nr_voices);
			goto error;
		}

		if (voice_by_name) {
			log->voice_names = xcalloc(nr_voices, sizeof(struct string*));
			for (int i = 0; i < nr_voices; i++) {
				log->voice_names[i] = iarray_read_string(&r);
			}
		} else {
			log->voices = xcalloc(nr_voices, sizeof(int));
			for (int i = 0; i < nr_voices; i++) {
				log->voices[i] = iarray_read(&r);
			}
		}
		log->nr_voices = nr_voices;
	}

	if (iarray_read(&r) != 1 || r.error)
		goto error;
	return true;
error:
	ADVLogList_Clear();
	return false;
}

#define SCENE_BUFFER_SIZE 500  // Maximum in Rance 02
static struct page **scenes = NULL;
static unsigned scene_first = 0;
static unsigned scene_last = 0;


static int scene_struct_no(void)
{
	static int no = -1;
	if (no < 0) {
		char *s = utf2sjis("画面保管_t", 0);
		no = ain_get_struct(ain, s);
		free(s);
		if (no < 0)
			VM_ERROR("Missing definition for struct 画面保管_t");
	}
	return no;
}

bool ADVSceneKeeper_AddADVScene(struct page **page)
{
	assert(*page);
	assert((*page)->type == STRUCT_PAGE);
	if ((*page)->index != scene_struct_no()) {
		WARNING("Invalid struct type: %d", (*page)->index);
		return false;
	}

	if (!scenes) {
		scenes = xcalloc(SCENE_BUFFER_SIZE, sizeof(struct page*));
		scene_first = 0;
		scene_last = 0;
	} else {
		scene_last = (scene_last + 1) % SCENE_BUFFER_SIZE;
		if (scene_last == scene_first) {
			free_page(scenes[scene_first]);
			scenes[scene_first] = NULL;
			scene_first = (scene_first + 1) % SCENE_BUFFER_SIZE;
		}
	}

	// serialize
	struct iarray_writer out;
	iarray_init_writer(&out, "SCN");
	iarray_write_struct(&out, *page, false);
	scenes[scene_last] = iarray_to_page(&out);
	iarray_free_writer(&out);

	return true;
}

int ADVSceneKeeper_GetNumofADVScene(void)
{
	if (!scenes)
		return 0;
	return (scene_last - scene_first + SCENE_BUFFER_SIZE) % SCENE_BUFFER_SIZE + 1;
}

bool ADVSceneKeeper_GetADVScene(int index, struct page **page)
{
	if (!scenes || index < 0 || (unsigned)index >= ADVSceneKeeper_GetNumofADVScene())
		return false;

	unsigned i = (scene_first + index) % SCENE_BUFFER_SIZE;

	// deserialize
	struct iarray_reader in;
	if (!iarray_init_reader(&in, scenes[i], "SCN"))
		return false;

	if (*page) {
		delete_page_vars(*page);
		free_page(*page);
	}

	*page = iarray_read_struct(&in, scene_struct_no(), false);
	return !in.error;
}

void ADVSceneKeeper_Clear(void)
{
	if (!scenes)
		return;
	for (unsigned i = scene_first;; i = (i + 1) % SCENE_BUFFER_SIZE) {
		if (scenes[i])
			free_page(scenes[i]);
		if (i == scene_last)
			break;
	}
	free(scenes);
	scenes = NULL;
}

bool ADVSceneKeeper_Save(struct page **iarray)
{
	if (*iarray) {
		delete_page_vars(*iarray);
		free_page(*iarray);
	}
	// NOTE: AnteaterADVEngine.dll knows about the structure of the input;
	//       this implementation just serializes whatever it's given. Note
	//       also that the structure of 画面保管_t objects differs between games.
	struct iarray_writer w;
	iarray_init_writer(&w, "SCS");
	iarray_write(&w, 0); // version
	int nr_scenes = ADVSceneKeeper_GetNumofADVScene();
	iarray_write(&w, nr_scenes);
	for (int i = 0; i < nr_scenes; i++) {
		unsigned idx = (scene_first + i) % SCENE_BUFFER_SIZE;
		iarray_write_array(&w, scenes[idx]);
	}
	*iarray = iarray_to_page(&w);
	iarray_free_writer(&w);
	return true;
}

bool ADVSceneKeeper_Load(struct page **iarray)
{
	if (!(*iarray))
		return false;

	ADVSceneKeeper_Clear();

	struct iarray_reader r;
	iarray_init_reader(&r, *iarray, "SCS");

	if (iarray_read(&r) != 0) {
		WARNING("Unsupported version of ADVSceneKeeper 'SCS' data");
		goto error;
	}

	int nr_scenes = iarray_read(&r);
	if (nr_scenes < 0 || nr_scenes > 10000)
		goto error;

	if (nr_scenes == 0)
		return true;

	int start_offset = 0;
	if (nr_scenes > SCENE_BUFFER_SIZE) {
		start_offset = nr_scenes - SCENE_BUFFER_SIZE;
	}

	struct ain_type type = { .data = AIN_ARRAY_INT, .struc = 0, .rank = 0 };
	for (int i = 0; i < start_offset; i++) {
		struct page *p = iarray_read_array(&r, &type);
		if (r.error)
			goto error;
		free_page(p);
	}

	int scenes_to_load = nr_scenes - start_offset;
	if (scenes_to_load > 0) {
		scenes = xcalloc(SCENE_BUFFER_SIZE, sizeof(struct page*));
		scene_first = 0;
		scene_last = scenes_to_load - 1;

		for (int i = 0; i < scenes_to_load; i++) {
			scenes[i] = iarray_read_array(&r, &type);
			if (r.error)
				goto error;
		}
	}

	return true;
error:
	ADVSceneKeeper_Clear();
	return false;
}

static void AnteaterADVEngine_ModuleFini(void)
{
	ADVLogList_Clear();
	ADVSceneKeeper_Clear();
}

static void AnteaterADVEngine_ADVLogList_AddText_with_window(struct string **text, possibly_unused int window_no)
{
	ADVLogList_AddText(text);
}

// Signature changes in Evenicle.
static void AnteaterADVEngine_ADVLogList_AddText_by_value(struct string *text, int window_no)
{
	ADVLogList_AddText(&text);
}

static void AnteaterADVEngine_ADVLogList_AddVoice_by_name(struct string *voice)
{
	if (!enabled) return;
	add_log_voice(0, voice, NULL);
}

static void AnteaterADVEngine_ADVLogList_GetADVLogVoice_by_name(int log_no, int voice_no, struct string **voice)
{
	struct adv_log *log = log_entry(log_no);
	if (voice_no < 0 || (unsigned)voice_no >= log->nr_voices)
		VM_ERROR("Invalid voice number: %d", voice_no);

	if (*voice)
		free_string(*voice);
	*voice = string_ref(log->voice_names[voice_no]);
}

static void AnteaterADVLogList_AddText(struct string *text, struct string *window_name)
{
	if (!enabled)
		return;
	struct adv_log *log = current_log();
	ADVLogList_AddText(&text);
	log->text_runs = xrealloc_array(log->text_runs, log->nr_text_runs,
		log->nr_text_runs + 1, sizeof(*log->text_runs));
	log->text_runs[log->nr_text_runs++] = (struct adv_text_run){
		.line = log->nr_lines - 1,
		.text = string_ref(text),
		.window_name = string_ref(window_name)
	};
}

static void AnteaterADVLogList_AddVoice(struct string *voice, struct string *filter)
{
	if (!enabled)
		return;
	add_log_voice(0, voice, filter);
}

static struct string *AnteaterADVLogList_GetADVLogText(int log_no, int line_no)
{
	struct string *text;
	ADVLogList_GetADVLogText(log_no, line_no, &text);
	return text;
}

static struct string *AnteaterADVLogList_GetADVLogVoice(int log_no, int voice_no)
{
	struct adv_log *log = log_entry(log_no);
	if (voice_no < 0 || (unsigned)voice_no >= log->nr_voices)
		VM_ERROR("Invalid voice number: %d", voice_no);
	return string_ref(log->voice_names ? log->voice_names[voice_no] : &EMPTY_STRING);
}

static struct string *AnteaterADVLogList_GetADVLogVoiceFilter(int log_no, int voice_no)
{
	struct adv_log *log = log_entry(log_no);
	if (voice_no < 0 || (unsigned)voice_no >= log->nr_voices)
		VM_ERROR("Invalid voice number: %d", voice_no);
	return string_ref(log->voice_filters ? log->voice_filters[voice_no] : &EMPTY_STRING);
}

static bool advlog_snapshot_array(struct page *data)
{
	return data && data->type == ARRAY_PAGE && data->a_type == AIN_ARRAY_INT &&
		data->array.rank == 1 && data->array.elem_slots <= 1 && data->nr_vars >= 0;
}

/* Length-prefixed bytes retain GBK/SJIS text and names without interpreting glyphs. */
static void advlog_write_string(struct iarray_writer *w, struct string *text)
{
	if (!text)
		text = &EMPTY_STRING;
	iarray_write(w, text->size);
	for (int i = 0; i < text->size; i++)
		iarray_write(w, (uint8_t)text->text[i]);
}

static struct string *advlog_read_string(struct iarray_reader *r)
{
	int length = iarray_read(r);
	if (r->error || length < 0 || (unsigned)length > r->size - r->pos) {
		r->error = 1;
		return make_string("", 0);
	}
	struct string *text = string_alloc(length);
	for (int i = 0; i < length; i++) {
		int byte = iarray_read(r);
		if (byte < 0 || byte > 255)
			r->error = 1;
		text->text[i] = byte;
	}
	return text;
}

static bool AnteaterADVLogList_Save(struct page **data)
{
	if (!data || (*data && !advlog_snapshot_array(*data)))
		return false;
	ensure_log();
	struct iarray_writer w;
	iarray_init_writer(&w, "ADL");
	iarray_write(&w, 1); // independent library: text windows and voice filters
	iarray_write(&w, enabled);
	unsigned count = ADVLogList_GetNumofADVLog();
	iarray_write(&w, count);
	for (unsigned i = 0; i < count; i++) {
		struct adv_log *log = &logs[(log_first + i) % LOG_BUFFER_SIZE];
		iarray_write(&w, log->nr_lines);
		for (unsigned j = 0; j < log->nr_lines; j++)
			advlog_write_string(&w, log->lines[j]);
		iarray_write(&w, log->nr_voices);
		for (unsigned j = 0; j < log->nr_voices; j++) {
			iarray_write(&w, log->voices ? log->voices[j] : 0);
			advlog_write_string(&w, log->voice_names ? log->voice_names[j] : NULL);
			advlog_write_string(&w, log->voice_filters ? log->voice_filters[j] : NULL);
		}
		iarray_write(&w, log->nr_text_runs);
		for (unsigned j = 0; j < log->nr_text_runs; j++) {
			struct adv_text_run *run = &log->text_runs[j];
			iarray_write(&w, run->line);
			advlog_write_string(&w, run->text);
			advlog_write_string(&w, run->window_name);
		}
	}
	iarray_write(&w, 1);
	struct page *snapshot = iarray_to_page(&w);
	iarray_free_writer(&w);
	if (*data) {
		delete_page_vars(*data);
		free_page(*data);
	}
	*data = snapshot;
	return true;
}

static bool AnteaterADVLogList_Load(struct page **data)
{
	if (!data || !advlog_snapshot_array(*data))
		return false;
	struct iarray_reader r;
	if (!iarray_init_reader(&r, *data, "ADL") || iarray_read(&r) != 1)
		return false;
	int saved_enabled = iarray_read(&r);
	int count = iarray_read(&r);
	if (r.error || (saved_enabled != 0 && saved_enabled != 1) || count < 1 ||
		count > LOG_BUFFER_SIZE || (unsigned)count > (r.size - r.pos) / 4)
		return false;
	struct adv_log *restored = xcalloc(LOG_BUFFER_SIZE, sizeof(*restored));
	for (int i = 0; i < count; i++) {
		struct adv_log *log = &restored[i];
		int lines = iarray_read(&r);
		if (r.error || lines < 1 || (unsigned)lines > r.size - r.pos)
			goto error;
		log->lines = xcalloc(lines, sizeof(*log->lines));
		for (int j = 0; j < lines; j++) {
			log->lines[j] = advlog_read_string(&r);
			log->nr_lines++;
		}
		int voices = iarray_read(&r);
		if (r.error || voices < 0 || (unsigned)voices > (r.size - r.pos) / 3)
			goto error;
		log->voices = xcalloc(voices, sizeof(*log->voices));
		log->voice_names = xcalloc(voices, sizeof(*log->voice_names));
		log->voice_filters = xcalloc(voices, sizeof(*log->voice_filters));
		for (int j = 0; j < voices; j++) {
			log->voices[j] = iarray_read(&r);
			log->voice_names[j] = advlog_read_string(&r);
			log->voice_filters[j] = advlog_read_string(&r);
			log->nr_voices++;
		}
		int runs = iarray_read(&r);
		if (r.error || runs < 0 || (unsigned)runs > (r.size - r.pos) / 3)
			goto error;
		log->text_runs = xcalloc(runs, sizeof(*log->text_runs));
		for (int j = 0; j < runs; j++) {
			int line = iarray_read(&r);
			if (r.error || line < 0 || line >= lines)
				goto error;
			log->text_runs[j].line = line;
			log->text_runs[j].text = advlog_read_string(&r);
			log->text_runs[j].window_name = advlog_read_string(&r);
			log->nr_text_runs++;
		}
	}
	if (iarray_read(&r) != 1 || r.error || r.pos != r.size)
		goto error;
	ADVLogList_Clear();
	logs = restored;
	log_first = 0;
	log_last = count - 1;
	enabled = saved_enabled;
	return true;
error:
	for (int i = 0; i < count; i++)
		free_log(&restored[i]);
	free(restored);
	return false;
}

HLL_LIBRARY(AnteaterADVLogList,
	    HLL_EXPORT(_ModuleFini, ADVLogList_Clear),
	    HLL_EXPORT(Clear, ADVLogList_Clear),
	    HLL_EXPORT(AddText, AnteaterADVLogList_AddText),
	    HLL_EXPORT(AddNewLine, ADVLogList_AddNewLine),
	    HLL_EXPORT(AddNewPage, ADVLogList_AddNewPage),
	    HLL_EXPORT(AddVoice, AnteaterADVLogList_AddVoice),
	    HLL_EXPORT(SetEnable, ADVLogList_SetEnable),
	    HLL_EXPORT(IsEnable, ADVLogList_IsEnable),
	    HLL_EXPORT(GetNumofADVLog, ADVLogList_GetNumofADVLog),
	    HLL_EXPORT(GetNumofADVLogText, ADVLogList_GetNumofADVLogText),
	    HLL_EXPORT(GetADVLogText, AnteaterADVLogList_GetADVLogText),
	    HLL_EXPORT(GetNumofADVLogVoice, ADVLogList_GetNumofADVLogVoice),
	    HLL_EXPORT(GetADVLogVoice, AnteaterADVLogList_GetADVLogVoice),
	    HLL_EXPORT(GetADVLogVoiceFilter, AnteaterADVLogList_GetADVLogVoiceFilter),
	    HLL_EXPORT(Save, AnteaterADVLogList_Save),
	    HLL_EXPORT(Load, AnteaterADVLogList_Load)
	);

HLL_LIBRARY(AnteaterADVEngine,
	    HLL_EXPORT(_PreLink, AnteaterADVEngine_PreLink),
	    HLL_EXPORT(_ModuleFini, AnteaterADVEngine_ModuleFini),
	    HLL_EXPORT(ADVLogList_Clear, ADVLogList_Clear),
	    HLL_EXPORT(ADVLogList_AddText, ADVLogList_AddText),
	    HLL_EXPORT(ADVLogList_AddNewLine, ADVLogList_AddNewLine),
	    HLL_EXPORT(ADVLogList_AddNewPage, ADVLogList_AddNewPage),
	    HLL_EXPORT(ADVLogList_AddVoice, ADVLogList_AddVoice),
	    HLL_EXPORT(ADVLogList_SetEnable, ADVLogList_SetEnable),
	    HLL_EXPORT(ADVLogList_IsEnable, ADVLogList_IsEnable),
	    HLL_EXPORT(ADVLogList_GetNumofADVLog, ADVLogList_GetNumofADVLog),
	    HLL_EXPORT(ADVLogList_GetNumofADVLogText, ADVLogList_GetNumofADVLogText),
	    HLL_EXPORT(ADVLogList_GetADVLogText, ADVLogList_GetADVLogText),
	    HLL_EXPORT(ADVLogList_GetNumofADVLogVoice, ADVLogList_GetNumofADVLogVoice),
	    HLL_EXPORT(ADVLogList_GetADVLogVoice, ADVLogList_GetADVLogVoice),
	    HLL_EXPORT(ADVLogList_Save, ADVLogList_Save),
	    HLL_EXPORT(ADVLogList_Load, ADVLogList_Load),
	    HLL_EXPORT(ADVSceneKeeper_AddADVScene, ADVSceneKeeper_AddADVScene),
	    HLL_EXPORT(ADVSceneKeeper_GetNumofADVScene, ADVSceneKeeper_GetNumofADVScene),
	    HLL_EXPORT(ADVSceneKeeper_GetADVScene, ADVSceneKeeper_GetADVScene),
	    HLL_EXPORT(ADVSceneKeeper_Clear, ADVSceneKeeper_Clear),
	    HLL_EXPORT(ADVSceneKeeper_Save, ADVSceneKeeper_Save),
	    HLL_EXPORT(ADVSceneKeeper_Load, ADVSceneKeeper_Load)
	);

static struct ain_hll_function *get_fun(int libno, const char *name)
{
	int fno = ain_get_library_function(ain, libno, name);
	return fno >= 0 ? &ain->libraries[libno].functions[fno] : NULL;
}

static void AnteaterADVEngine_PreLink(void)
{
	struct ain_hll_function *fun;
	int libno = ain_get_library(ain, "AnteaterADVEngine");
	assert(libno >= 0);

	fun = get_fun(libno, "ADVLogList_AddText");
	if (fun && fun->nr_arguments == 2) {
		static_library_replace(&lib_AnteaterADVEngine, "ADVLogList_AddText",
			fun->arguments[0].type.data == AIN_STRING
			? (void*)AnteaterADVEngine_ADVLogList_AddText_by_value
			: (void*)AnteaterADVEngine_ADVLogList_AddText_with_window);
	}

	fun = get_fun(libno, "ADVLogList_AddVoice");
	if (fun && fun->nr_arguments == 1 && fun->arguments[0].type.data == AIN_STRING) {
		static_library_replace(&lib_AnteaterADVEngine, "ADVLogList_AddVoice",
			AnteaterADVEngine_ADVLogList_AddVoice_by_name);
		voice_by_name = true;
	}

	fun = get_fun(libno, "ADVLogList_GetADVLogVoice");
	if (fun && fun->nr_arguments == 3 && fun->arguments[2].type.data == AIN_REF_STRING) {
		static_library_replace(&lib_AnteaterADVEngine, "ADVLogList_GetADVLogVoice",
			AnteaterADVEngine_ADVLogList_GetADVLogVoice_by_name);
	}
}
