/**
 * @file ion_head.h
 * @brief Linux ION allocator interface for Allwinner T113
 *
 * Copied from SDK: package/utils/g2d_demo/src/include/ion_head.h
 * Used to allocate DMA-capable memory for G2D hardware access.
 */

#ifndef _ION_HEAD_H
#define _ION_HEAD_H

#include <linux/ioctl.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int ion_user_handle_t;

struct ion_allocation_data {
    size_t len;
    size_t align;
    __u32 heap_id_mask;
    __u32 flags;
    ion_user_handle_t handle;
    int fd;
};

struct ion_fd_data {
    int fd;
    ion_user_handle_t handle;
};

struct ion_handle_data {
    ion_user_handle_t handle;
};

#define ION_IOC_MAGIC       'I'
#define ION_IOC_ALLOC       _IOWR(ION_IOC_MAGIC, 0, struct ion_allocation_data)
#define ION_IOC_FREE        _IOWR(ION_IOC_MAGIC, 1, struct ion_handle_data)
#define ION_IOC_MAP         _IOWR(ION_IOC_MAGIC, 2, struct ion_fd_data)
#define ION_IOC_SHARE       _IOWR(ION_IOC_MAGIC, 4, struct ion_fd_data)
#define ION_IOC_IMPORT      _IOWR(ION_IOC_MAGIC, 5, struct ion_fd_data)
#define ION_IOC_SYNC        _IOWR(ION_IOC_MAGIC, 7, struct ion_fd_data)

/* Heap types */
#define ION_HEAP_TYPE_DMA       0
#define ION_HEAP_TYPE_SYSTEM    1

/* Heap masks */
#define ION_DMA_HEAP_MASK       (1 << ION_HEAP_TYPE_DMA)
#define ION_SYSTEM_HEAP_MASK    (1 << ION_HEAP_TYPE_SYSTEM)

/* Flags */
#define ION_FLAG_CACHED         1
#define ION_FLAG_CACHED_NEEDS_SYNC  2

/* dma_buf sync (for cache coherency) */
struct dma_buf_sync {
    __u64 flags;
};

#define DMA_BUF_SYNC_READ      (1 << 0)
#define DMA_BUF_SYNC_WRITE     (2 << 0)
#define DMA_BUF_SYNC_RW        (DMA_BUF_SYNC_READ | DMA_BUF_SYNC_WRITE)
#define DMA_BUF_SYNC_START     (0 << 2)
#define DMA_BUF_SYNC_END       (1 << 2)

#define DMA_BUF_BASE           'b'
#define DMA_BUF_IOCTL_SYNC     _IOW(DMA_BUF_BASE, 0, struct dma_buf_sync)

#ifdef __cplusplus
}
#endif

#endif /* _ION_HEAD_H */
