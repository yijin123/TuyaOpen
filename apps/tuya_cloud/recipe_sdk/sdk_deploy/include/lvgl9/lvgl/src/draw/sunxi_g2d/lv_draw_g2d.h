/**
 * @file lv_draw_g2d.h
 * @brief Allwinner G2D hardware acceleration for LVGL 9
 *
 * This draw unit offloads fill operations to the Allwinner G2D 2D engine
 * via /dev/g2d, using ION-allocated DMA buffers.
 *
 * Usage:
 *   1. Enable in lv_conf.h:  #define LV_USE_DRAW_G2D 1
 *   2. After lv_init(), call: lv_draw_g2d_init();
 *   3. Allocate display buffers with: lv_draw_g2d_alloc_buf(size)
 *      instead of malloc() — this gives DMA-capable memory that G2D
 *      can access via the dma_buf fd.
 *   4. Make sure /dev/g2d and /dev/ion exist on the target.
 */

#ifndef LV_DRAW_G2D_H
#define LV_DRAW_G2D_H

#ifdef __cplusplus
extern "C" {
#endif

/*********************
 *      INCLUDES
 *********************/
#include <stdint.h>
#include "../../lv_conf_internal.h"
#if LV_USE_DRAW_G2D

/*********************
 *      DEFINES
 *********************/

/**********************
 *      TYPEDEFS
 **********************/

/**********************
 * GLOBAL PROTOTYPES
 **********************/

/**
 * Initialize the G2D draw unit.
 * Opens /dev/g2d and /dev/ion. Call this once after lv_init().
 */
void lv_draw_g2d_init(void);

/**
 * Deinitialize the G2D draw unit.
 */
void lv_draw_g2d_deinit(void);

/**
 * Allocate a DMA-capable buffer via ION for G2D access.
 * The returned pointer is mmap'd ION memory — both CPU and G2D can access it.
 * The dma_buf fd is stored internally and used by the G2D draw unit.
 *
 * @param size  Buffer size in bytes
 * @return      Pointer to mmap'd buffer, or NULL on failure
 */
void * lv_draw_g2d_alloc_buf(uint32_t size);

/**
 * Register the framebuffer for direct G2D access via physical address.
 * When registered, G2D fills go directly to the framebuffer memory,
 * eliminating the CPU memcpy in the display flush callback.
 *
 * Call this after lv_draw_g2d_init() and before lv_display_set_buffers()
 * with the framebuffer mmap pointer and physical address.
 *
 * @param virt     Framebuffer mmap'd virtual address
 * @param phys     Framebuffer physical address (from fix.smem_start)
 * @param size     Framebuffer total size in bytes
 * @param stride   Framebuffer line length in bytes (from fix.line_length)
 */
void lv_draw_g2d_register_fb(void * virt, uint32_t phys, uint32_t size, uint32_t stride);

/**********************
 *      MACROS
 **********************/

#endif /*LV_USE_DRAW_G2D*/

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*LV_DRAW_G2D_H*/
