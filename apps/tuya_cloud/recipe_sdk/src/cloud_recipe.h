#ifndef __CLOUD_RECIPE_H__
#define __CLOUD_RECIPE_H__

#include "tuya_cloud_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Schedule the cloud recipe API loop on the system workqueue.
 *
 * Safe to call from a TuyaOpen event callback. Only the first call after boot
 * actually schedules the job.
 */
void cloud_recipe_auto_start(void);

/**
 * @brief Run the whole cloud recipe API loop synchronously.
 *
 * Must be called from a worker thread or the caller's thread, never from the
 * tuya_iot_yield() event thread.
 */
int cloud_recipe_run_all(void);

/**
 * @brief Set the language used by cloud recipe requests.
 */
void cloud_recipe_set_lang(const char *lang);

#ifdef __cplusplus
}
#endif

#endif /* __CLOUD_RECIPE_H__ */
