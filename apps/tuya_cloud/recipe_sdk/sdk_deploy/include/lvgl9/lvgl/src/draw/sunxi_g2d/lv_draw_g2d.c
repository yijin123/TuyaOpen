/**
 * @file lv_draw_g2d.c
 * @brief Allwinner G2D draw unit for LVGL 9
 *
 * Accelerates FILL draw tasks using the Allwinner G2D 2D hardware engine.
 * Uses ION-allocated DMA buffers with dma_buf fd for hardware access.
 *
 * Based on SDK reference code:
 *   - package/gui/littlevgl-8/lv_drivers/display/sunxig2d.c
 *   - package/utils/g2d_demo/src/g2d_fill_dmabuf.c
 */

/*********************
 *      INCLUDES
 *********************/
#include "lv_draw_g2d_private.h"
#if LV_USE_DRAW_G2D

#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include "../sw/lv_draw_sw.h"
#include "../../misc/lv_area_private.h"
#include "../../misc/lv_color.h"
#include "../../display/lv_display.h"

/*********************
 *      DEFINES
 *********************/
#define G2D_DEVICE_PATH  "/dev/g2d"
#define ION_DEVICE_PATH  "/dev/ion"

/**********************
 *  STATIC PROTOTYPES
 **********************/
static int32_t evaluate_cb(lv_draw_unit_t * draw_unit, lv_draw_task_t * task);
static int32_t dispatch_cb(lv_draw_unit_t * draw_unit, lv_layer_t * layer);
static int32_t delete_cb(lv_draw_unit_t * draw_unit);

static int  ion_open_device(void);
static void * ion_alloc(int ion_fd, uint32_t size, int * dma_fd_out);
static int  is_framebuffer(void * virt);
static void cpu_fill(void * buf, int32_t buf_w, int32_t buf_h,
                     lv_color_format_t cf, lv_color_t color,
                     int32_t fill_x, int32_t fill_y,
                     int32_t fill_w, int32_t fill_h);

/**********************
 *  STATIC VARIABLES
 **********************/
static lv_draw_g2d_unit_t * g_g2d_unit = NULL;

/**********************
 *  MACROS
  **********************/
/* 调试日志默认关闭，需要时改为 printf */
#define G2D_PRINTF(fmt, ...)  /* printf("[G2D] " fmt "\n", ##__VA_ARGS__) */

/**********************
 *   GLOBAL FUNCTIONS
  **********************/

void lv_draw_g2d_init(void)
{
    G2D_PRINTF("init: opening %s ...", G2D_DEVICE_PATH);

    int g2d_fd = open(G2D_DEVICE_PATH, O_RDWR);
    if(g2d_fd < 0) {
        G2D_PRINTF("ERROR: cannot open %s: %s", G2D_DEVICE_PATH, strerror(errno));
        return;
    }

    int ion_fd = ion_open_device();
    if(ion_fd < 0) {
        G2D_PRINTF("ERROR: cannot open %s: %s", ION_DEVICE_PATH, strerror(errno));
        close(g2d_fd);
        return;
    }

    G2D_PRINTF("init: g2d_fd=%d ion_fd=%d", g2d_fd, ion_fd);

    lv_draw_g2d_unit_t * u = lv_draw_create_unit(sizeof(lv_draw_g2d_unit_t));
    if(u == NULL) {
        G2D_PRINTF("ERROR: lv_draw_create_unit returned NULL");
        close(g2d_fd);
        close(ion_fd);
        return;
    }

    u->base_unit.evaluate_cb = evaluate_cb;
    u->base_unit.dispatch_cb  = dispatch_cb;
    u->base_unit.delete_cb    = delete_cb;
    u->base_unit.name         = "G2D";
    u->task_act               = NULL;
    u->g2d_fd                 = g2d_fd;
    u->ion_fd                 = ion_fd;
    u->ion_buf_count          = 0;
    memset(u->ion_bufs, 0, sizeof(u->ion_bufs));
    u->fb_virt                = NULL;
    u->fb_phys                = 0;
    u->fb_size                = 0;
    u->fb_stride              = 0;

    g_g2d_unit = u;

    G2D_PRINTF("init: done");
}

void lv_draw_g2d_deinit(void)
{
    if(g_g2d_unit) {
        if(g_g2d_unit->g2d_fd >= 0) close(g_g2d_unit->g2d_fd);
        if(g_g2d_unit->ion_fd >= 0) close(g_g2d_unit->ion_fd);
        g_g2d_unit = NULL;
    }
}

void lv_draw_g2d_register_fb(void * virt, uint32_t phys, uint32_t size, uint32_t stride)
{
    if(g_g2d_unit == NULL) {
        G2D_PRINTF("register_fb: G2D not initialized");
        return;
    }
    g_g2d_unit->fb_virt   = virt;
    g_g2d_unit->fb_phys   = phys;
    g_g2d_unit->fb_size   = size;
    g_g2d_unit->fb_stride = stride;
    G2D_PRINTF("register_fb: virt=%p phys=0x%x size=%u stride=%u",
               virt, phys, size, stride);
}

/* Check if a virtual address points into the framebuffer.
 * Returns 1 if it does, 0 otherwise. */
static int is_framebuffer(void * virt)
{
    if(g_g2d_unit == NULL || g_g2d_unit->fb_virt == NULL) return 0;
    return (virt >= g_g2d_unit->fb_virt &&
            (uint8_t *)virt < (uint8_t *)g_g2d_unit->fb_virt + g_g2d_unit->fb_size);
}

/* G2D native buffer (from G2D_CMD_MEM_REQUEST) */
typedef struct {
    int      size;
    uint32_t phys_addr;
    void    *virt_addr;
} g2d_native_buf_t;

void * lv_draw_g2d_alloc_buf(uint32_t size)
{
    if(g_g2d_unit == NULL) {
        G2D_PRINTF("alloc_buf: G2D not initialized, falling back to malloc");
        return malloc(size);
    }

    if(g_g2d_unit->ion_buf_count >= G2D_MAX_ION_BUFS) {
        G2D_PRINTF("alloc_buf: too many buffers, falling back to malloc");
        return malloc(size);
    }

    /* 1) Try G2D native allocator → gives physical address for G2D */
    g2d_native_buf_t nb;
    memset(&nb, 0, sizeof(nb));
    nb.size = (int)size;
    if(ioctl(g_g2d_unit->g2d_fd, G2D_CMD_MEM_REQUEST, &nb) == 0
       && nb.virt_addr != NULL) {
        int idx = g_g2d_unit->ion_buf_count;
        g_g2d_unit->ion_bufs[idx].virt_addr = nb.virt_addr;
        g_g2d_unit->ion_bufs[idx].dma_fd    = -1;  /* G2D-native, use phys_addr */
        g_g2d_unit->ion_bufs[idx].phys_addr  = nb.phys_addr;
        g_g2d_unit->ion_bufs[idx].size      = size;
        g_g2d_unit->ion_buf_count++;
        G2D_PRINTF("alloc_buf: G2D-native #%d: virt=%p phys=0x%x size=%u",
                   idx, nb.virt_addr, nb.phys_addr, size);
        return nb.virt_addr;
    }
    G2D_PRINTF("alloc_buf: G2D native failed (%s), trying ION...", strerror(errno));

    /* 2) Fall back to ION */
    if(g_g2d_unit->ion_fd >= 0) {
        int dma_fd = -1;
        void * virt = ion_alloc(g_g2d_unit->ion_fd, size, &dma_fd);
        if(virt != NULL && dma_fd >= 0) {
            int idx = g_g2d_unit->ion_buf_count;
            g_g2d_unit->ion_bufs[idx].virt_addr = virt;
            g_g2d_unit->ion_bufs[idx].dma_fd    = dma_fd;
            g_g2d_unit->ion_bufs[idx].size      = size;
            g_g2d_unit->ion_buf_count++;
            G2D_PRINTF("alloc_buf: ION #%d: virt=%p dma_fd=%d size=%u",
                       idx, virt, dma_fd, size);
            return virt;
        }
        G2D_PRINTF("alloc_buf: ION failed");
    }

    /* 3) Last resort: malloc */
    G2D_PRINTF("alloc_buf: falling back to malloc");
    return malloc(size);
}

int lv_draw_g2d_lookup_fd(void * virt_addr)
{
    if(g_g2d_unit == NULL) return -1;

    for(int i = 0; i < g_g2d_unit->ion_buf_count; i++) {
        g2d_ion_buf_t * b = &g_g2d_unit->ion_bufs[i];
        if(virt_addr >= b->virt_addr &&
           (uint8_t *)virt_addr < (uint8_t *)b->virt_addr + b->size) {
            return b->dma_fd;
        }
    }
    return -1;
}

/* Look up physical address for a G2D-native buffer.
 * Returns 0 if not found (physical address 0 is invalid). */
static uint32_t lookup_phys(void * virt_addr)
{
    if(g_g2d_unit == NULL) return 0;
    for(int i = 0; i < g_g2d_unit->ion_buf_count; i++) {
        g2d_ion_buf_t * b = &g_g2d_unit->ion_bufs[i];
        if(virt_addr >= b->virt_addr &&
           (uint8_t *)virt_addr < (uint8_t *)b->virt_addr + b->size) {
            return b->phys_addr;
        }
    }
    return 0;
}

void lv_draw_g2d_sync_buf(int dma_fd, int before_begin)
{
    if(dma_fd < 0) return;

    struct dma_buf_sync sync;
    memset(&sync, 0, sizeof(sync));

    if(before_begin) {
        /* Called BEFORE G2D access: end CPU access, flush dirty cache */
        sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_RW;
    }
    else {
        /* Called AFTER G2D access: begin CPU access, invalidate cache */
        sync.flags = DMA_BUF_SYNC_START | DMA_BUF_SYNC_RW;
    }

    ioctl(dma_fd, DMA_BUF_IOCTL_SYNC, &sync);
}

g2d_fmt_enh lv_draw_g2d_cf_to_g2d(lv_color_format_t cf)
{
    switch(cf) {
        case LV_COLOR_FORMAT_ARGB8888:  return G2D_FORMAT_ARGB8888;
        case LV_COLOR_FORMAT_XRGB8888:  return G2D_FORMAT_XRGB8888;
        case LV_COLOR_FORMAT_RGB565:    return G2D_FORMAT_RGB565;
        case LV_COLOR_FORMAT_RGB888:    return G2D_FORMAT_RGB888;
        default:                        return G2D_FORMAT_MAX;  /* unsupported */
    }
}

/**********************
 *   STATIC FUNCTIONS
  **********************/

/* ------------------------------------------------------------------------- */
/*  ION helpers                                                               */
/* ------------------------------------------------------------------------- */

static int ion_open_device(void)
{
    int fd = open(ION_DEVICE_PATH, O_RDONLY | O_CLOEXEC);
    if(fd < 0) {
        G2D_PRINTF("ion_open: cannot open %s: %s", ION_DEVICE_PATH, strerror(errno));
    }
    return fd;
}

static void * ion_alloc(int ion_fd, uint32_t size, int * dma_fd_out)
{
    struct ion_allocation_data data;
    memset(&data, 0, sizeof(data));

    /* T113 ION: heap type 0=DMA/CMA, 1=SYSTEM (these are types, not IDs) */
    __u32 heap_masks[] = {
        ION_DMA_HEAP_MASK,      /* (1<<0) — CMA/reserved */
        ION_SYSTEM_HEAP_MASK,   /* (1<<1) — system */
    };
    __u32 flag_sets[] = {
        0,                       /* uncached first (consistent with G2D DMA) */
        ION_FLAG_CACHED,         /* cached fallback */
    };

    for(int hi = 0; hi < 2; hi++) {
        for(int fi = 0; fi < 2; fi++) {
            memset(&data, 0, sizeof(data));
            data.len          = size;
            data.heap_id_mask = heap_masks[hi];
            data.flags        = flag_sets[fi];

            if(ioctl(ion_fd, ION_IOC_ALLOC, &data) < 0) {
                G2D_PRINTF("ion_alloc: try heap=0x%x flags=%d -> %s",
                           heap_masks[hi], flag_sets[fi], strerror(errno));
                continue;
            }

            /* T113: ION_IOC_ALLOC sets data.fd directly (ION_IOC_SHARE not supported) */
            int dma_fd = data.fd;
            if(dma_fd < 0) {
                G2D_PRINTF("ion_alloc: no fd from ION_IOC_ALLOC");
                struct ion_handle_data hd;
                hd.handle = data.handle;
                ioctl(ion_fd, ION_IOC_FREE, &hd);
                continue;
            }

            void * virt2 = mmap(NULL, size, PROT_READ | PROT_WRITE,
                                MAP_SHARED, dma_fd, 0);
            if(virt2 == MAP_FAILED) {
                G2D_PRINTF("ion_alloc: mmap failed heap=0x%x flags=%d dma_fd=%d: %s",
                           heap_masks[hi], flag_sets[fi], dma_fd, strerror(errno));
                close(dma_fd);
                struct ion_handle_data hd;
                hd.handle = data.handle;
                ioctl(ion_fd, ION_IOC_FREE, &hd);
                continue;
            }

            *dma_fd_out = dma_fd;
            G2D_PRINTF("ion_alloc: OK dma_fd=%d virt=%p size=%u (heap=0x%x flags=%d)",
                       dma_fd, virt2, size, data.heap_id_mask, data.flags);
            return virt2;
        }
    }

    G2D_PRINTF("ion_alloc: all heaps+mmap combos failed for size=%u", size);
    *dma_fd_out = -1;
    return NULL;
}

/* ------------------------------------------------------------------------- */
/*  CPU fallback fill (when buffer is not DMA-capable)                       */
/* ------------------------------------------------------------------------- */

static void cpu_fill(void * buf, int32_t buf_w, int32_t buf_h,
                     lv_color_format_t cf, lv_color_t color,
                     int32_t fill_x, int32_t fill_y,
                     int32_t fill_w, int32_t fill_h)
{
    LV_UNUSED(buf_h);

    uint8_t * row_start = (uint8_t *)buf +
                          ((int32_t)(fill_y * buf_w + fill_x)) * (int32_t)lv_color_format_get_size(cf);

    if(cf == LV_COLOR_FORMAT_RGB565) {
        uint16_t c = (uint16_t)(((color.red >> 3) << 11) |
                                ((color.green >> 2) << 5) |
                                (color.blue >> 3));
        for(int32_t row = 0; row < fill_h; row++) {
            uint16_t * p = (uint16_t *)(row_start + row * buf_w * 2);
            for(int32_t col = 0; col < fill_w; col++) {
                p[col] = c;
            }
        }
    }
    else if(cf == LV_COLOR_FORMAT_RGB888) {
        for(int32_t row = 0; row < fill_h; row++) {
            uint8_t * p = row_start + row * buf_w * 3;
            for(int32_t col = 0; col < fill_w; col++) {
                p[0] = color.blue;
                p[1] = color.green;
                p[2] = color.red;
                p += 3;
            }
        }
    }
    else {
        /* ARGB8888, XRGB8888 — 4 bytes per pixel */
        uint32_t c = lv_color_to_u32(color);
        for(int32_t row = 0; row < fill_h; row++) {
            uint32_t * p = (uint32_t *)(row_start + row * buf_w * 4);
            for(int32_t col = 0; col < fill_w; col++) {
                p[col] = c;
            }
        }
    }

    G2D_PRINTF("cpu_fill: %dx%d at (%d,%d) cf=%d", fill_w, fill_h, fill_x, fill_y, cf);
}

/* ------------------------------------------------------------------------- */
/*  Fill operation                                                            */
/* ------------------------------------------------------------------------- */

static void do_fill(lv_draw_g2d_unit_t * u, lv_draw_task_t * t,
                    void * first_pixel, int32_t buf_w, int32_t buf_h,
                    int32_t fill_x, int32_t fill_y,
                    int32_t fill_w, int32_t fill_h)
{
    lv_draw_fill_dsc_t * dsc = t->draw_dsc;
    lv_color_format_t cf = dsc->base.layer->color_format;

    /* Convert LVGL color to 32-bit value */
    uint32_t color = lv_color_to_u32(dsc->color);
    g2d_fmt_enh g2d_fmt = lv_draw_g2d_cf_to_g2d(cf);

    /* Setup G2D fillrect (old API, T113 compatible) */
    g2d_fillrect info;
    memset(&info, 0, sizeof(info));

    /* Get destination physical address */
    uint32_t phys = 0;
    if(is_framebuffer(first_pixel)) {
        phys = g_g2d_unit->fb_phys;
    } else {
        phys = lookup_phys(first_pixel);
    }
    if(phys == 0) {
        /* No physical address available, fall back to CPU */
        cpu_fill(first_pixel, buf_w, buf_h, cf, dsc->color,
                 fill_x, fill_y, fill_w, fill_h);
        return;
    }

    /* Map LVGL color format to G2D data format */
    g2d_data_fmt g2d_data;
    switch(cf) {
        case LV_COLOR_FORMAT_ARGB8888: g2d_data = G2D_FMT_ARGB_AYUV8888; break;
        case LV_COLOR_FORMAT_XRGB8888: g2d_data = G2D_FMT_XRGB8888; break;
        case LV_COLOR_FORMAT_RGB565:   g2d_data = G2D_FMT_RGB565; break;
        default: g2d_data = G2D_FMT_XRGB8888; break;
    }

    info.flag              = G2D_FIL_PIXEL_ALPHA;
    info.dst_image.addr[0] = phys;
    info.dst_image.addr[1] = 0;
    info.dst_image.addr[2] = 0;
    info.dst_image.w       = buf_w;
    info.dst_image.h       = buf_h;
    info.dst_image.format  = g2d_data;
    info.dst_image.pixel_seq = G2D_SEQ_NORMAL;
    info.dst_rect.x        = fill_x;
    info.dst_rect.y        = fill_y;
    info.dst_rect.w        = fill_w;
    info.dst_rect.h        = fill_h;
    info.color             = color;
    info.alpha             = 0xff;

    G2D_PRINTF("fill(old): %dx%d at (%d,%d) phys=0x%x color=0x%x",
               fill_w, fill_h, fill_x, fill_y, phys, color);

    int ret = ioctl(u->g2d_fd, G2D_CMD_FILLRECT, &info);
    if(ret < 0) {
        G2D_PRINTF("fill: ioctl FAILED: %s", strerror(errno));
    }
}

/* ------------------------------------------------------------------------- */
/*  Evaluate & Dispatch                                                       */
/* ------------------------------------------------------------------------- */

static int32_t evaluate_cb(lv_draw_unit_t * draw_unit, lv_draw_task_t * task)
{
    LV_UNUSED(draw_unit);

    if(task == NULL || task->draw_dsc == NULL) return 0;

    switch(task->type) {
        case LV_DRAW_TASK_TYPE_FILL: {
                lv_draw_fill_dsc_t * dsc = task->draw_dsc;
                if(dsc->base.layer == NULL) return 0;

                /* Only handle opaque fills (no radius, no gradient, no alpha) */
                if(dsc->radius != 0
                   || dsc->grad.dir != LV_GRAD_DIR_NONE
                   || dsc->opa < LV_OPA_MAX) {
                    return 0;
                }

                /* Check color format is supported */
                if(lv_draw_g2d_cf_to_g2d(dsc->base.layer->color_format) == G2D_FORMAT_MAX) {
                    return 0;
                }

                /* Check minimum area size */
                int32_t w = lv_area_get_width(&task->area);
                int32_t h = lv_area_get_height(&task->area);
                if(w * h < G2D_MIN_FILL_AREA) {
                    return 0;  /* too small, CPU is faster */
                }
            }
            break;

        default:
            return 0;
    }

    task->preferred_draw_unit_id = DRAW_UNIT_ID_G2D;
    task->preference_score       = 0;
    return 0;
}

static int32_t dispatch_cb(lv_draw_unit_t * draw_unit, lv_layer_t * layer)
{
    lv_draw_g2d_unit_t * u = (lv_draw_g2d_unit_t *) draw_unit;

    /* G2D is synchronous — if we have a task, it's already done */
    if(u->task_act) {
        u->task_act->state = LV_DRAW_TASK_STATE_READY;
        u->task_act = NULL;
    }

    lv_draw_task_t * t = lv_draw_get_next_available_task(layer, NULL, DRAW_UNIT_ID_G2D);
    if(t == NULL) {
        return LV_DRAW_UNIT_IDLE;
    }

    void * buf = lv_draw_layer_alloc_buf(layer);
    if(buf == NULL) {
        return LV_DRAW_UNIT_IDLE;
    }

    /* Check if this buffer is G2D-accessible:
     * 1. Framebuffer (DIRECT mode) — via physical address
     * 2. ION-allocated (PARTIAL mode) — via dma_buf fd
     * 3. Neither — fall back to CPU fill */
    int is_fb  = is_framebuffer(buf);
    int dma_fd = is_fb ? 0 : lv_draw_g2d_lookup_fd(buf);

    if(!is_fb && dma_fd < 0) {
        /* Not G2D-accessible — fall back to CPU fill */
        G2D_PRINTF("dispatch: buf %p not FB/ION, using CPU fill", buf);

        if(t->type == LV_DRAW_TASK_TYPE_FILL) {
            lv_draw_fill_dsc_t * dsc = t->draw_dsc;
            const lv_area_t * coords = &t->area;
            lv_area_t clipped;
            if(lv_area_intersect(&clipped, coords, &t->clip_area)) {
                int32_t buf_w  = lv_area_get_width(&layer->buf_area);
                int32_t buf_h  = lv_area_get_height(&layer->buf_area);
                int32_t fill_x = clipped.x1 - layer->buf_area.x1;
                int32_t fill_y = clipped.y1 - layer->buf_area.y1;
                int32_t fill_w = lv_area_get_width(&clipped);
                int32_t fill_h = lv_area_get_height(&clipped);
                lv_color_format_t cf = dsc->base.layer->color_format;

                cpu_fill(buf, buf_w, buf_h, cf, dsc->color,
                         fill_x, fill_y, fill_w, fill_h);
            }
        }

        t->state = LV_DRAW_TASK_STATE_READY;
        u->task_act = NULL;
        lv_draw_dispatch_request();
        return 1;
    }

    t->state = LV_DRAW_TASK_STATE_IN_PROGRESS;
    u->task_act = t;

    if(t->type == LV_DRAW_TASK_TYPE_FILL) {
        lv_draw_fill_dsc_t * dsc = t->draw_dsc;
        const lv_area_t * coords = &t->area;
        lv_area_t clipped;
        if(!lv_area_intersect(&clipped, coords, &t->clip_area)) {
            u->task_act = NULL;
            return LV_DRAW_UNIT_IDLE;
        }

        /* Calculate buffer dimensions and fill position */
        int32_t buf_w = lv_area_get_width(&layer->buf_area);
        int32_t buf_h = lv_area_get_height(&layer->buf_area);
        int32_t fill_x = clipped.x1 - layer->buf_area.x1;
        int32_t fill_y = clipped.y1 - layer->buf_area.y1;
        int32_t fill_w = lv_area_get_width(&clipped);
        int32_t fill_h = lv_area_get_height(&clipped);

        do_fill(u, t, buf, buf_w, buf_h, fill_x, fill_y, fill_w, fill_h);
    }

    /* G2D ioctl is blocking — task is already complete */
    u->task_act->state = LV_DRAW_TASK_STATE_READY;
    u->task_act = NULL;

    lv_draw_dispatch_request();
    return 1;
}

static int32_t delete_cb(lv_draw_unit_t * draw_unit)
{
    lv_draw_g2d_unit_t * u = (lv_draw_g2d_unit_t *) draw_unit;
    if(u) {
        if(u->g2d_fd >= 0) {
            close(u->g2d_fd);
            u->g2d_fd = -1;
        }
        if(u->ion_fd >= 0) {
            close(u->ion_fd);
            u->ion_fd = -1;
        }
    }
    return 0;
}

#endif /*LV_USE_DRAW_G2D*/
