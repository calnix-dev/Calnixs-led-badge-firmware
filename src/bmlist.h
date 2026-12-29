/* Changed for Calnix's firmware, see CHANGELOG.md */
#ifndef __BMLIST_H__
#define __BMLIST_H__

#include <stdint.h>
#include <stdlib.h>

typedef struct bm_st {
	uint8_t    is_shaded; // frames of three planes, see SHADE_FRAME_COLS
	uint16_t   *buf;      // NULL for bitmaps read from flash, see bm_col()
	uint32_t    flash_offs; // in the store, see data.h
	int32_t     width;     // of one band; signed, as it's compared with negative positions
	uint8_t     bands;     // 11-row bands stacked vertically; 0 or 1 for normal bitmaps
	uint8_t     modes;
	uint8_t     border_style; // see data_legacy_t
	uint8_t     border_size;
	uint16_t    content_width; // tall images: up to the last lit column
	int         is_flash;
	int         is_marquee;
	int         is_inverted;
	// TODO: feat: Brightness for each bm
	int         brightness;
	// TODO: feat: Timeout for each bm to switch to next bm
	uint32_t    timeout; // zero mean no timeout
	uint32_t    anim_step; // Animation step, zero means restart animation

	struct bm_st *next;
	struct bm_st *prev;
} bm_t;

bm_t *bm_new(uint16_t width);
static inline void bm_free(bm_t *bm) 
{
	free(bm->buf);
	free(bm);
}

bm_t *bmlist_insert(bm_t *at, bm_t *new);
bm_t *bmlist_append(bm_t *new);
bm_t *bmlist_drop(bm_t *bm);

bm_t *bmlist_gonext();
bm_t *bmlist_goprev() ;
bm_t *bmlist_gohead();
bm_t *bmlist_current();

bm_t *bmlist_head();

void bmlist_init(uint16_t first_bm_width);

#endif /* __BMLIST_H__ */
