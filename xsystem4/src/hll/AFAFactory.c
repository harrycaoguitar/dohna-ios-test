/* Copyright (C) 2026 kichikuou <KichikuouChrome@gmail.com>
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
#include "system4/string.h"
#include "system4/archive.h"
#include "system4/hashtable.h"
#include "system4/utfsjis.h"
#include "asset_manager.h"
#include "hll.h"
#include "vm/heap.h"
#include "vm/page.h"

static enum asset_type get_asset_type(int type)
{
	switch (type) {
	case 2: return ASSET_CG;
	case 3: return ASSET_FLAT;
	case 5: return ASSET_SOUND;
	default: return -1;
	}
}

HLL_WARN_UNIMPLEMENTED(false, bool, AFAFactory, IsExistArchive, struct string *ArchiveName);

bool AFAFactory_LoadArchive(int type, struct string *archive_name)
{
	enum asset_type t = get_asset_type(type);
	if (t < 0) {
		WARNING("Unknown asset type: %d", type);
		return false;
	}
	return asset_manager_load_archive(t, archive_name->text);
}

//int AFAFactory_GetCountOfData(int Type);
//void AFAFactory_GetTitleByIndex(int Type, int Index, struct string **Name);
//int AFAFactory_SearchTitle(int Type, struct string *Name);
//int AFAFactory_PrefixSearchTitle(int Type, struct string *Name);
//int AFAFactory_SuffixSearchTitle(int Type, struct string *Name);
//int AFAFactory_GetCountOfSearchData(int Type);
//void AFAFactory_GetSearchTitleByIndex(int Type, int Index, struct string **Name);

struct prefix_search {
	const char *prefix;
	size_t length;
	struct hash_table *seen;
	struct page *result;
};

static void prefix_search_name(const char *name, void *user)
{
	struct prefix_search *search = user;
	char *key = archive_basename(name);
	if (strncmp(key, search->prefix, search->length) || ht_get(search->seen, key, NULL)) {
		free(key);
		return;
	}
	ht_put(search->seen, key, search);
	free(key);
	// Titles use the same extension-free names as named sound metadata;
	// preserve the archive's spelling in the returned value.
	const char *dot = strrchr(name, '.');
	int length = dot ? dot - name : strlen(name);
	int slot = heap_alloc_string(make_string(name, length));
	search->result = array_pushback(search->result, (union vm_value){.i=slot}, AIN_ARRAY_STRING, -1);
}

static void AFAFactory_GetPrefixSearchTitleList(int type, struct string *prefix, struct page **result)
{
	char *key = xstrdup(prefix->text);
	sjis_normalize_path(key);
	struct prefix_search search = {.prefix=key, .length=strlen(key), .seen=ht_create(64)};
	enum asset_type asset_type = get_asset_type(type);
	if (asset_type >= 0)
		asset_foreach_name(asset_type, prefix_search_name, &search);
	if (*result) {
		delete_page_vars(*result);
		free_page(*result);
	}
	*result = search.result;
	ht_free(search.seen);
	free(key);
}

HLL_LIBRARY(AFAFactory,
	    HLL_EXPORT(IsExistArchive, AFAFactory_IsExistArchive),
	    HLL_EXPORT(LoadArchive, AFAFactory_LoadArchive),
	    HLL_TODO_EXPORT(GetCountOfData, AFAFactory_GetCountOfData),
	    HLL_TODO_EXPORT(GetTitleByIndex, AFAFactory_GetTitleByIndex),
	    HLL_TODO_EXPORT(SearchTitle, AFAFactory_SearchTitle),
	    HLL_TODO_EXPORT(PrefixSearchTitle, AFAFactory_PrefixSearchTitle),
	    HLL_TODO_EXPORT(SuffixSearchTitle, AFAFactory_SuffixSearchTitle),
	    HLL_TODO_EXPORT(GetCountOfSearchData, AFAFactory_GetCountOfSearchData),
	    HLL_TODO_EXPORT(GetSearchTitleByIndex, AFAFactory_GetSearchTitleByIndex),
	    HLL_EXPORT(GetPrefixSearchTitleList, AFAFactory_GetPrefixSearchTitleList)
	    );
