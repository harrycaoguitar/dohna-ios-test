/* Copyright (C) 2023 kichikuou <KichikuouChrome@gmail.com>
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

/* APEG decoder adapted from TomorrowX6/AliceHub, commit
 * fded17bd504d26338a020548a929f1d3d730fd11 (src/movie_plmpeg.c).
 * Shared by the mutually exclusive movie backends; no separate object file.
 */
#ifndef XSYSTEM4_MOVIE_APEG_H
#define XSYSTEM4_MOVIE_APEG_H
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "system4/file.h"
#include "system4/little_endian.h"
#include "audio.h"
#include "gfx/gfx.h"
#include "mixer.h"
#include "sprite.h"
#include "xsystem4.h"
#ifndef PL_MPEG_IMPLEMENTATION
#define PL_MPEG_IMPLEMENTATION
#endif
#include "pl_mpeg.h"
#include "apeg_vlc.h"

struct apeg_keyframe {
	uint32_t time_ms;
	uint32_t file_offset;
};

struct apeg_context {
	FILE *fp;
	int width;
	int height;
	int end_time_ms;
	uint8_t intra_quant_matrix[64];
	uint8_t non_intra_quant_matrix[64];
	uint32_t keyframe_count;
	struct apeg_keyframe *keyframes;
	uint32_t first_chunk_offset;

	int sound_id;
	int sound_group;
	bool has_audio;
	bool has_sond_chunk;
	bool failed;
	long file_size;
	plm_frame_t *pending_frame;
	GLuint textures[3];
	unsigned tex_w[3], tex_h[3];

	plm_buffer_t *bitbuf;
	plm_video_t *vdec;
	uint8_t *chunk_buf;
	size_t chunk_cap;

	bool has_ref;
	bool has_both_refs;
	bool eof;
	bool playing;
	bool has_rendered_frame;
	int start_time_ms;
	uint32_t start_ticks_ms;
	int current_time_ms;
	int seeked_time_ms;
};

static void apeg_decode_block(plm_video_t *self, int block)
{
	int n = 0;
	uint8_t *quant_matrix;
	int quantizer_scale = self->quantizer_scale;

	if (self->macroblock_intra) {
		int predictor;
		int plane_index = (block > 3) ? (block - 3) : 0;
		predictor = self->dc_predictor[plane_index];

		int size = plm_buffer_read_vlc(self->buffer,
			block < 4 ? APEG_VLC_DC_LUMA : APEG_VLC_DC_CHROMA);
		if (size < 0) {
			memset(self->block_data, 0, sizeof(self->block_data));
			return;
		}

		if (size > 0) {
			int val = plm_buffer_read(self->buffer, size);
			if ((val & (1 << (size - 1))) == 0) {
				val -= (1 << size) - 1;
			}
			predictor += val;
			self->dc_predictor[plane_index] = predictor;
		}
		self->block_data[0] = predictor << (3 + 5);
		quant_matrix = self->intra_quant_matrix;
		n = 1;
	} else {
		quant_matrix = self->non_intra_quant_matrix;
	}

	int coeff = 0;
	while (TRUE) {
		int run_coeff = plm_buffer_read_vlc(self->buffer,
			n == 0 ? APEG_VLC_DCT_FIRST : APEG_VLC_DCT_NEXT);
		if (run_coeff == -3) {
			break;
		}
		if (run_coeff == -4) {
			memset(self->block_data, 0, sizeof(self->block_data));
			return;
		}

		int run;
		if (run_coeff == -2) {
			run = plm_buffer_read(self->buffer, 6);
			coeff = plm_buffer_read(self->buffer, 8);
			if (coeff == 0) {
				coeff = plm_buffer_read(self->buffer, 8);
			} else if (coeff == 128) {
				coeff = plm_buffer_read(self->buffer, 8) - 256;
			} else if (coeff > 128) {
				coeff -= 256;
			}
		} else {
			if (run_coeff == -1) {
				run = 0;
				coeff = 1;
			} else {
				run = run_coeff >> 8;
				coeff = run_coeff & 0xff;
			}
			if (plm_buffer_read(self->buffer, 1)) {
				coeff = -coeff;
			}
		}

		n += run;
		if (n < 0 || n >= 64) {
			break;
		}

		int de_zig_zagged = PLM_VIDEO_ZIG_ZAG[n];
		n++;

		coeff <<= 1;
		if (!self->macroblock_intra) {
			coeff += (coeff < 0) ? -1 : 1;
		}
		coeff = (coeff * quantizer_scale * quant_matrix[de_zig_zagged]) >> 4;
		if ((coeff & 1) == 0) {
			coeff -= coeff > 0 ? 1 : -1;
		}
		if (coeff > 2047) {
			coeff = 2047;
		} else if (coeff < -2048) {
			coeff = -2048;
		}

		self->block_data[de_zig_zagged] = coeff * PLM_VIDEO_PREMULTIPLIER_MATRIX[de_zig_zagged];
	}

	if (n == 1) {
		int val = (self->block_data[0] + 128) >> 8;
		int clamped = plm_clamp(val);
		uint8_t *d;
		int scan;
		if (block < 4) {
			scan = self->luma_width - 8;
			d = self->frame_current.y.data
				+ ((self->mb_row << 4) + ((block & 2) << 2)) * self->luma_width
				+ (self->mb_col << 4) + ((block & 1) << 3);
		} else {
			scan = self->chroma_width - 8;
			uint8_t *plane = (block == 4) ? self->frame_current.cb.data : self->frame_current.cr.data;
			d = plane + (self->mb_row << 3) * self->chroma_width + (self->mb_col << 3);
		}
		for (int sy = 0; sy < 8; sy++) {
			for (int sx = 0; sx < 8; sx++) {
				if (self->macroblock_intra) {
					*d = clamped;
				} else {
					int s = *d + val;
					*d = plm_clamp(s);
				}
				d++;
			}
			d += scan;
		}
		self->block_data[0] = 0;
		return;
	}

	plm_video_idct(self->block_data);

	uint8_t *d;
	int scan;
	if (block < 4) {
		scan = self->luma_width - 8;
		d = self->frame_current.y.data
			+ ((self->mb_row << 4) + ((block & 2) << 2)) * self->luma_width
			+ (self->mb_col << 4) + ((block & 1) << 3);
	} else {
		scan = self->chroma_width - 8;
		uint8_t *plane = (block == 4) ? self->frame_current.cb.data : self->frame_current.cr.data;
		d = plane + (self->mb_row << 3) * self->chroma_width + (self->mb_col << 3);
	}

	int *s = self->block_data;
	if (self->macroblock_intra) {
		for (int sy = 0; sy < 8; sy++) {
			for (int sx = 0; sx < 8; sx++) {
				*d++ = plm_clamp(*s);
				*s++ = 0;
			}
			d += scan;
		}
	} else {
		for (int sy = 0; sy < 8; sy++) {
			for (int sx = 0; sx < 8; sx++) {
				int val = *d + *s;
				*d++ = plm_clamp(val);
				*s++ = 0;
			}
			d += scan;
		}
	}
}

static int apeg_decode_motion_vector(plm_buffer_t *buf, int r_size, int motion)
{
	int m_code = plm_buffer_read_vlc(buf, APEG_VLC_MOTION);
	if (m_code <= 0) {
		return motion;
	}
	int sign = plm_buffer_read(buf, 1);
	int r = (r_size > 0) ? plm_buffer_read(buf, r_size) : 0;
	int d = ((m_code - 1) << r_size) + r + 1;
	if (sign) {
		d = -d;
	}
	motion += d;
	int max_val = (16 << r_size) - 1;
	int min_val = -(16 << r_size);
	int range = 32 << r_size;
	if (motion > max_val)
		motion -= range;
	else if (motion < min_val)
		motion += range;
	return motion;
}

static void apeg_decode_picture(plm_video_t *self, int pic_type)
{
	self->picture_type = pic_type;
	self->quantizer_scale = 1;
	if (pic_type == PLM_VIDEO_PICTURE_TYPE_PREDICTIVE) {
		self->motion_forward.full_px = plm_buffer_read(self->buffer, 1);
		self->motion_forward.r_size = plm_buffer_read(self->buffer, 3);
		plm_buffer_skip(self->buffer, 4);
	} else if (pic_type == PLM_VIDEO_PICTURE_TYPE_B) {
		self->motion_forward.full_px = plm_buffer_read(self->buffer, 1);
		self->motion_forward.r_size = plm_buffer_read(self->buffer, 3);
		self->motion_backward.full_px = plm_buffer_read(self->buffer, 1);
		self->motion_backward.r_size = plm_buffer_read(self->buffer, 3);
	}

	self->dc_predictor[0] = 128;
	self->dc_predictor[1] = 128;
	self->dc_predictor[2] = 128;
	self->motion_forward.h = 0;
	self->motion_forward.v = 0;
	self->motion_backward.h = 0;
	self->motion_backward.v = 0;
	memset(self->block_data, 0, sizeof(self->block_data));

	if (pic_type == PLM_VIDEO_PICTURE_TYPE_INTRA) {
		for (int ma = 0; ma < self->mb_size; ma++) {
			self->mb_row = ma / self->mb_width;
			self->mb_col = ma % self->mb_width;
			self->macroblock_address = ma;
			self->macroblock_type = 0x01;
			self->macroblock_intra = 1;
			if (plm_buffer_read(self->buffer, 1) != 0) {
				self->quantizer_scale = plm_buffer_read(self->buffer, 5);
			}
			for (int b = 0; b < 6; b++) {
				apeg_decode_block(self, b);
			}
		}
		return;
	}

	int ma = 0;
	while (ma < self->mb_size) {
		self->mb_row = ma / self->mb_width;
		self->mb_col = ma % self->mb_width;
		self->macroblock_address = ma;

		int mb_type = plm_buffer_read_vlc(self->buffer,
			pic_type == PLM_VIDEO_PICTURE_TYPE_PREDICTIVE ? APEG_VLC_MB_TYPE_P : APEG_VLC_MB_TYPE_B);
		if (mb_type < 0)
			return;

		self->macroblock_type = mb_type;
		self->macroblock_intra = (mb_type & 0x01);

		if (self->macroblock_intra) {
			self->motion_forward.h = 0;
			self->motion_forward.v = 0;
			self->motion_backward.h = 0;
			self->motion_backward.v = 0;
			self->motion_forward.is_set = FALSE;
			self->motion_backward.is_set = FALSE;
		} else {
			self->dc_predictor[0] = 128;
			self->dc_predictor[1] = 128;
			self->dc_predictor[2] = 128;
			self->motion_forward.is_set = (mb_type & 0x08) != 0;
			self->motion_backward.is_set = (mb_type & 0x04) != 0;

			if (self->motion_forward.is_set) {
				self->motion_forward.h = apeg_decode_motion_vector(self->buffer, self->motion_forward.r_size, self->motion_forward.h);
				self->motion_forward.v = apeg_decode_motion_vector(self->buffer, self->motion_forward.r_size, self->motion_forward.v);
			} else if (pic_type == PLM_VIDEO_PICTURE_TYPE_PREDICTIVE) {
				self->motion_forward.h = 0;
				self->motion_forward.v = 0;
				self->motion_forward.is_set = TRUE;
			}

			if (self->motion_backward.is_set) {
				self->motion_backward.h = apeg_decode_motion_vector(self->buffer, self->motion_backward.r_size, self->motion_backward.h);
				self->motion_backward.v = apeg_decode_motion_vector(self->buffer, self->motion_backward.r_size, self->motion_backward.v);
			}

			plm_video_predict_macroblock(self);
		}

		int cbp = 0;
		if (self->macroblock_intra) {
			cbp = 0x3f;
		} else if (mb_type & 0x02) {
			cbp = plm_buffer_read_vlc(self->buffer, APEG_VLC_CBP);
			if (cbp < 0)
				return;
		}

		if (mb_type & 0x10) {
			self->quantizer_scale = plm_buffer_read(self->buffer, 5);
		}

		int skip = 0;
		while (TRUE) {
			int v = plm_buffer_read_vlc(self->buffer, APEG_VLC_SKIP);
			if (v == -1) {
				skip += 35;
			} else if (v >= 0) {
				skip += v;
				break;
			} else {
				return;
			}
		}

		for (int b = 0, mask = 0x20; b < 6; b++, mask >>= 1) {
			if (cbp & mask) {
				apeg_decode_block(self, b);
			}
		}

		if (skip > 0) {
			self->dc_predictor[0] = 128;
			self->dc_predictor[1] = 128;
			self->dc_predictor[2] = 128;
			if (pic_type == PLM_VIDEO_PICTURE_TYPE_PREDICTIVE) {
				self->motion_forward.h = 0;
				self->motion_forward.v = 0;
				self->motion_forward.is_set = TRUE;
				self->motion_backward.is_set = FALSE;
			}
			for (int s = 0; s < skip && ma + 1 < self->mb_size; s++) {
				ma++;
				self->mb_row = ma / self->mb_width;
				self->mb_col = ma % self->mb_width;
				self->macroblock_address = ma;
				plm_video_predict_macroblock(self);
			}
		}

		ma++;
	}
}

static plm_frame_t *apeg_decode_next_frame(struct apeg_context *apeg, int skip_b_before_ms)
{
	while (!apeg->eof) {
		uint8_t chdr[8];
		if (fread(chdr, 1, 8, apeg->fp) != 8) {
			apeg->eof = true;
			if (!feof(apeg->fp)) apeg->failed = true;
			if (apeg->has_ref) {
				apeg->has_ref = false;
				return &apeg->vdec->frame_backward;
			}
			return NULL;
		}
		uint32_t csz = LittleEndian_getDW(chdr, 4);
		long payload_offset = ftell(apeg->fp);
		if (payload_offset < 0 || csz > (unsigned long)(apeg->file_size - payload_offset)) {
			apeg->failed = apeg->eof = true;
			return NULL;
		}
		bool is_ipic = !memcmp(chdr, "IPIC", 4);
		bool is_ppic = !memcmp(chdr, "PPIC", 4);
		bool is_bpic = !memcmp(chdr, "BPIC", 4);
		if ((!is_ipic && !is_ppic && !is_bpic) || csz < 4) {
			if (fseek(apeg->fp, csz, SEEK_CUR) != 0)
				apeg->eof = true;
			continue;
		}
		uint8_t ts_buf[4];
		if (fread(ts_buf, 1, 4, apeg->fp) != 4) {
			apeg->eof = true;
			return NULL;
		}
		uint32_t chunk_ts = LittleEndian_getDW(ts_buf, 0);
		uint32_t payload_sz = csz - 4;

		if (is_bpic && (!apeg->has_both_refs || (int)chunk_ts < skip_b_before_ms)) {
			if (fseek(apeg->fp, payload_sz, SEEK_CUR) != 0)
				apeg->eof = true;
			continue;
		}

		size_t needed = (size_t)payload_sz + 8;
		if (needed > apeg->chunk_cap) {
			apeg->chunk_cap = needed * 2;
			apeg->chunk_buf = xrealloc(apeg->chunk_buf, apeg->chunk_cap);
		}
		if (payload_sz > 0 && fread(apeg->chunk_buf, 1, payload_sz, apeg->fp) != payload_sz) {
			apeg->eof = true;
			return NULL;
		}
		memset(apeg->chunk_buf + payload_sz, 0, 8);
		apeg->bitbuf->length = 0;
		apeg->bitbuf->bit_index = 0;
		apeg->bitbuf->has_ended = FALSE;
		plm_buffer_write(apeg->bitbuf, apeg->chunk_buf, needed);

		if (is_ipic || is_ppic) {
			plm_frame_t frame_temp = apeg->vdec->frame_forward;
			apeg->vdec->frame_forward = apeg->vdec->frame_backward;
			apeg_decode_picture(apeg->vdec, is_ipic ? PLM_VIDEO_PICTURE_TYPE_INTRA : PLM_VIDEO_PICTURE_TYPE_PREDICTIVE);
			apeg->vdec->frame_current.time = (double)chunk_ts / 1000.0;
			apeg->vdec->frame_backward = apeg->vdec->frame_current;
			apeg->vdec->frame_current = frame_temp;

			if (apeg->has_ref) {
				apeg->has_both_refs = true;
				return &apeg->vdec->frame_forward;
			}
			apeg->has_ref = true;
		} else {
			apeg_decode_picture(apeg->vdec, PLM_VIDEO_PICTURE_TYPE_B);
			apeg->vdec->frame_current.time = (double)chunk_ts / 1000.0;
			return &apeg->vdec->frame_current;
		}
	}
	return NULL;
}

static bool apeg_seek_to(struct apeg_context *apeg, int time_ms)
{
	if (time_ms < 0)
		time_ms = 0;
	if (time_ms > apeg->end_time_ms)
		time_ms = apeg->end_time_ms;

	uint32_t offset = apeg->first_chunk_offset;
	for (uint32_t i = 0; i < apeg->keyframe_count; i++) {
		if ((int)apeg->keyframes[i].time_ms <= time_ms) {
			offset = apeg->keyframes[i].file_offset;
		} else {
			break;
		}
	}

	if (fseek(apeg->fp, offset, SEEK_SET)) return false;
	apeg->failed = false;
	apeg->has_ref = false;
	apeg->has_both_refs = false;
	apeg->eof = false;
	apeg->has_rendered_frame = false;
	apeg->seeked_time_ms = time_ms;

	int skip_b_before_ms = time_ms - 33;
	plm_frame_t *frame = apeg_decode_next_frame(apeg, skip_b_before_ms);
	while (frame && frame->time * 1000.0 + 16.0 < (double)time_ms && !apeg->eof) {
		plm_frame_t *next = apeg_decode_next_frame(apeg, skip_b_before_ms);
		if (!next)
			break;
		frame = next;
	}
	apeg->pending_frame = frame;
	return frame && !apeg->failed;
}

static void apeg_update_clock(struct apeg_context *apeg)
{
	if (!apeg || !apeg->playing)
		return;
	uint32_t elapsed = SDL_GetTicks() - apeg->start_ticks_ms;
	int now_ms = apeg->start_time_ms + (int)elapsed;
	if (now_ms >= apeg->end_time_ms) {
		now_ms = apeg->end_time_ms;
	}
	apeg->current_time_ms = now_ms;
}

static void apeg_movie_free(struct apeg_context *apeg)
{
	if (!apeg) return;
	if (apeg->has_audio) {
		audio_stop(apeg->sound_id);
		audio_unprepare(apeg->sound_id);
	}
	if (apeg->vdec) plm_video_destroy(apeg->vdec);
	if (apeg->textures[0]) glDeleteTextures(3, apeg->textures);
	free(apeg->chunk_buf);
	free(apeg->keyframes);
	if (apeg->fp) fclose(apeg->fp);
	free(apeg);
}

static struct apeg_context *apeg_movie_load(const char *filename, int sound_id, int sound_group)
{
	if (!filename || !*filename) return NULL;
	char *path = gamedir_path_icase(filename);
	if (!path) return NULL;
	FILE *fp = file_open_utf8(path, "rb");
	free(path);
	if (!fp) return NULL;
	struct apeg_context *apeg = xcalloc(1, sizeof(*apeg));
	apeg->fp = fp;
	apeg->sound_id = sound_id;
	apeg->sound_group = sound_group;
	uint8_t *hdr = NULL, *audio = NULL;
	size_t audio_size = 0;
	if (fseek(fp, 0, SEEK_END) || (apeg->file_size = ftell(fp)) < 8 || fseek(fp, 0, SEEK_SET)) goto fail;
	uint8_t pre[8];
	if (fread(pre, 1, 8, fp) != 8 || memcmp(pre, "APEG", 4)) goto fail;
	uint32_t hdr_size = LittleEndian_getDW(pre, 4);
	if (hdr_size < 0x90 || hdr_size > 16 * 1024 * 1024 || hdr_size > (unsigned long)apeg->file_size - 8) goto fail;
	hdr = xmalloc(hdr_size);
	if (fread(hdr, 1, hdr_size, fp) != hdr_size) goto fail;
	apeg->width = LittleEndian_getW(hdr, 4);
	apeg->height = LittleEndian_getW(hdr, 6);
	GLint max_texture_size;
	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture_size);
	if (apeg->width <= 0 || apeg->height <= 0 ||
			apeg->width > max_texture_size || apeg->height > max_texture_size) goto fail;
	uint32_t duration = LittleEndian_getDW(hdr, 0x88);
	if (!duration || duration > INT_MAX) goto fail;
	apeg->end_time_ms = duration;
	apeg->keyframe_count = LittleEndian_getDW(hdr, 0x8c);
	if (apeg->keyframe_count > (hdr_size - 0x90) / 8) goto fail;
	apeg->keyframes = xcalloc(apeg->keyframe_count, sizeof(*apeg->keyframes));
	for (uint32_t i = 0; i < apeg->keyframe_count; i++) {
		struct apeg_keyframe *key = &apeg->keyframes[i];
		key->time_ms = LittleEndian_getDW(hdr, 0x90 + i * 8);
		key->file_offset = LittleEndian_getDW(hdr, 0x94 + i * 8);
		if (key->time_ms > duration || key->file_offset < hdr_size + 8 ||
				key->file_offset > (unsigned long)apeg->file_size - 8 ||
				(i && key->time_ms < apeg->keyframes[i-1].time_ms)) goto fail;
	}
	memcpy(apeg->intra_quant_matrix, hdr + 0x08, 64);
	memcpy(apeg->non_intra_quant_matrix, hdr + 0x48, 64);
	free(hdr); hdr = NULL;
	for (;;) {
		long offset = ftell(fp);
		uint8_t chunk[8];
		if (fread(chunk, 1, 8, fp) != 8) goto fail;
		uint32_t size = LittleEndian_getDW(chunk, 4);
		if (size > (unsigned long)(apeg->file_size - offset - 8)) goto fail;
		if (!memcmp(chunk, "IPIC", 4)) {
			apeg->first_chunk_offset = offset;
			if (fseek(fp, offset, SEEK_SET)) goto fail;
			break;
		}
		if (!memcmp(chunk, "SOND", 4) && size) {
			if (apeg->has_sond_chunk) goto fail;
			apeg->has_sond_chunk = true;
			if (sound_id > 0) {
				audio = xmalloc(size);
				audio_size = size;
				if (fread(audio, 1, size, fp) != size) goto fail;
				continue;
			}
		}
		if (fseek(fp, size, SEEK_CUR)) goto fail;
	}
	apeg->bitbuf = plm_buffer_create_with_capacity(64 * 1024);
	apeg->vdec = plm_video_create_with_buffer(apeg->bitbuf, TRUE);
	plm_video_t *vdec = apeg->vdec;
	vdec->width = apeg->width;
	vdec->height = apeg->height;
	vdec->mb_width = (apeg->width + 15) >> 4;
	vdec->mb_height = (apeg->height + 15) >> 4;
	vdec->mb_size = vdec->mb_width * vdec->mb_height;
	vdec->luma_width = vdec->mb_width << 4;
	vdec->luma_height = vdec->mb_height << 4;
	vdec->chroma_width = vdec->mb_width << 3;
	vdec->chroma_height = vdec->mb_height << 3;
	size_t frame_size = (size_t)vdec->mb_size * 384;
	vdec->frames_data = xcalloc(3, frame_size);
	plm_video_init_frame(vdec, &vdec->frame_current, vdec->frames_data);
	plm_video_init_frame(vdec, &vdec->frame_forward, vdec->frames_data + frame_size);
	plm_video_init_frame(vdec, &vdec->frame_backward, vdec->frames_data + 2 * frame_size);
	memcpy(vdec->intra_quant_matrix, apeg->intra_quant_matrix, 64);
	memcpy(vdec->non_intra_quant_matrix, apeg->non_intra_quant_matrix, 64);
	vdec->has_sequence_header = TRUE;
	if (!apeg_seek_to(apeg, 0)) goto fail;
	if (audio) {
		bool prepared = audio_prepare_from_memory(sound_id, audio, audio_size, sound_group);
		audio = NULL; // The audio layer consumes the payload on success and failure.
		if (!prepared) goto fail;
		apeg->has_audio = true;
	}
	glGenTextures(3, apeg->textures);
	for (int i = 0; i < 3; i++) {
		glBindTexture(GL_TEXTURE_2D, apeg->textures[i]);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	}
	return apeg;
fail:
	WARNING("%s: invalid or unsupported APEG video/audio", filename);
	free(hdr);
	free(audio);
	apeg_movie_free(apeg);
	return NULL;
}

static bool apeg_movie_play_at(struct apeg_context *apeg, int time_ms)
{
	time_ms = max(0, min(time_ms, apeg->end_time_ms));
	if ((apeg->seeked_time_ms != time_ms || apeg->has_rendered_frame) && !apeg_seek_to(apeg, time_ms)) return false;
	if (apeg->has_audio) {
		if (!audio_stop(apeg->sound_id) || !audio_seek(apeg->sound_id, time_ms) ||
				(time_ms < apeg->end_time_ms && !audio_play(apeg->sound_id))) return false;
	}
	apeg->start_time_ms = apeg->current_time_ms = time_ms;
	apeg->start_ticks_ms = SDL_GetTicks();
	apeg->playing = true;
	return true;
}

static bool apeg_movie_set_time(struct apeg_context *apeg, int time_ms)
{
	time_ms = max(0, min(time_ms, apeg->end_time_ms));
	if (apeg->has_audio) audio_stop(apeg->sound_id);
	apeg->playing = false;
	if (!apeg_seek_to(apeg, time_ms)) return false;
	apeg->start_time_ms = apeg->current_time_ms = time_ms;
	return true;
}

static Shader apeg_movie_shader;

static void apeg_prepare_shader(struct gfx_render_job *job, void *data)
{
	struct apeg_context *apeg = data;
	for (int i = 0; i < 3; i++) {
		glActiveTexture(GL_TEXTURE0 + i);
		glBindTexture(GL_TEXTURE_2D, apeg->textures[i]);
	}
	glActiveTexture(GL_TEXTURE0);
}

static bool apeg_movie_draw(struct apeg_context *apeg, struct sact_sprite *sprite)
{
	apeg_update_clock(apeg);
	// A manually selected frame stays fixed until Play or SetMovieTime changes it.
	if (!apeg->playing && apeg->has_rendered_frame) return !apeg->failed;
	double now = apeg->current_time_ms / 1000.0;
	plm_frame_t *frame = apeg->pending_frame;
	apeg->pending_frame = NULL;
	if (!frame) frame = apeg_decode_next_frame(apeg, apeg->current_time_ms - 33);
	if (!frame) return apeg->eof && !apeg->failed;
	if (frame->time > now && apeg->has_rendered_frame) {
		apeg->pending_frame = frame;
		return true;
	}
	for (int skipped = 0; frame->time + 0.035 < now && !apeg->eof && skipped < 8; skipped++) {
		plm_frame_t *next = apeg_decode_next_frame(apeg, apeg->current_time_ms - 33);
		if (!next) break;
		frame = next;
	}
	if (apeg->failed) return false;
	if (!apeg_movie_shader.program) {
		gfx_load_shader(&apeg_movie_shader, "shaders/render.v.glsl", "shaders/movie.f.glsl");
		glUseProgram(apeg_movie_shader.program);
		glUniform1i(glGetUniformLocation(apeg_movie_shader.program, "texture_y"), 0);
		glUniform1i(glGetUniformLocation(apeg_movie_shader.program, "texture_cb"), 1);
		glUniform1i(glGetUniformLocation(apeg_movie_shader.program, "texture_cr"), 2);
		apeg_movie_shader.prepare = apeg_prepare_shader;
	}
	plm_plane_t *planes[3] = { &frame->y, &frame->cb, &frame->cr };
	GLint unpack_alignment;
	glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpack_alignment);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	for (int i = 0; i < 3; i++) {
		plm_plane_t *plane = planes[i];
		glActiveTexture(GL_TEXTURE0 + i);
		glBindTexture(GL_TEXTURE_2D, apeg->textures[i]);
		if (apeg->tex_w[i] == plane->width && apeg->tex_h[i] == plane->height)
			glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, plane->width, plane->height, GL_RED, GL_UNSIGNED_BYTE, plane->data);
		else {
			glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, plane->width, plane->height, 0, GL_RED, GL_UNSIGNED_BYTE, plane->data);
			apeg->tex_w[i] = plane->width;
			apeg->tex_h[i] = plane->height;
		}
	}
	glPixelStorei(GL_UNPACK_ALIGNMENT, unpack_alignment);
	glActiveTexture(GL_TEXTURE0);
	float w = config.view_width, h = config.view_height;
	GLuint fbo = 0;
	if (sprite) {
		Texture *target = sprite_get_texture(sprite);
		w = target->w; h = target->h;
		fbo = gfx_set_framebuffer(GL_DRAW_FRAMEBUFFER, target, 0, 0, w, h);
	} else gfx_clear();
	mat4 world = WORLD_TRANSFORM(w, h, 0, 0);
	mat4 view = WV_TRANSFORM(w, h);
	struct gfx_render_job job = {
		.shader = &apeg_movie_shader, .shape = GFX_RECTANGLE,
		.world_transform = world[0], .view_transform = view[0], .data = apeg
	};
	// The movie supplies opaque pixels, regardless of the caller's blend mode.
	GLint src_rgb, dst_rgb, src_alpha, dst_alpha;
	glGetIntegerv(GL_BLEND_SRC_RGB, &src_rgb);
	glGetIntegerv(GL_BLEND_DST_RGB, &dst_rgb);
	glGetIntegerv(GL_BLEND_SRC_ALPHA, &src_alpha);
	glGetIntegerv(GL_BLEND_DST_ALPHA, &dst_alpha);
	glBlendFuncSeparate(GL_ONE, GL_ZERO, GL_ONE, GL_ZERO);
	gfx_render(&job);
	glBlendFuncSeparate(src_rgb, dst_rgb, src_alpha, dst_alpha);
	if (sprite) {
		gfx_reset_framebuffer(GL_DRAW_FRAMEBUFFER, fbo);
		sprite_dirty(sprite);
	} else gfx_swap();
	apeg->has_rendered_frame = true;
	return true;
}

#endif /* XSYSTEM4_MOVIE_APEG_H */

