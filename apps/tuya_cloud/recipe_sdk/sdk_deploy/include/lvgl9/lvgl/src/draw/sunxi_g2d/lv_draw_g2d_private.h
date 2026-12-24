/**
 * @file lv_draw_g2d_private.h
 * @brief Private structures for the G2D draw unit
 */

#ifndef LV_DRAW_G2D_PRIVATE_H
#define LV_DRAW_G2D_PRIVATE_H

#ifdef __cplusplus
extern "C" {
#endif

/*********************
 *      INCLUDES
 *********************/
#include "lv_draw_g2d.h"
#if LV_USE_DRAW_G2D

#include "../lv_draw_private.h"
#include "g2d_driver_enh.h"
#include "ion_head.h"

/*********************
 *      DEFINES
 *********************/

/* Draw unit ID — must not conflict with SW (1), NXP PXP (2),
 * NXP VGLite (3), DMA2D (5), etc. */
#define DRAW_UNIT_ID_G2D  6

/* Maximum number of registered ION buffers (typically 1-2 display buffers) */
#define G2D_MAX_ION_BUFS  4

/* Minimum area size (in pixels) for G2D acceleration.
 * Smaller areas use CPU (faster due to no ioctl overhead). */
#define G2D_MIN_FILL_AREA  (100 * 100)

/**********************
 *      TYPEDEFS
 **********************/

/* Buffer registration entry */
typedef struct {
    void   * virt_addr;    /* mmap'd virtual address           */
    int      dma_fd;       /* dma_buf fd (ION) or -1 if native */
    uint32_t phys_addr;    /* physical address (G2D-native)    */
    uint32_t size;         /* buffer size in bytes             */
} g2d_ion_buf_t;

typedef struct {
    lv_draw_unit_t   base_unit;
    lv_draw_task_t * task_act;
    int              g2d_fd;         /* /dev/g2d fd            */
    int              ion_fd;         /* /dev/ion fd            */
    g2d_ion_buf_t    ion_bufs[G2D_MAX_ION_BUFS];  /* registered DMA buffers */
    int              ion_buf_count;
    /* Framebuffer direct-access support (DIRECT render mode).
     * When set, G2D fills the framebuffer directly via physical address,
     * eliminating the CPU memcpy in flush_cb. */
    void   * fb_virt;        /* framebuffer mmap address       */
    uint32_t fb_phys;        /* framebuffer physical address   */
    uint32_t fb_size;        /* framebuffer total size (bytes) */
    uint32_t fb_stride;      /* framebuffer line length (bytes)*/
} lv_draw_g2d_unit_t;

/**********************
 * GLOBAL PROTOTYPES
 **********************/

/* Look up dma_buf fd for a given virtual address.
 * Returns the fd, or -1 if not found. */
int lv_draw_g2d_lookup_fd(void * virt_addr);

/* Sync CPU cache for a dma_buf fd.
 * call before_begin = true before G2D access (flush CPU writes)
 * call before_begin = false after G2D access (invalidate CPU cache) */
void lv_draw_g2d_sync_buf(int dma_fd, int before_begin);

/* Map LVGL color format to G2D format */
g2d_fmt_enh lv_draw_g2d_cf_to_g2d(lv_color_format_t cf);

/**********************
 * MACROS
 **********************/

#endif /*LV_USE_DRAW_G2D*/

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*LV_DRAW_G2D_PRIVATE_H*/
