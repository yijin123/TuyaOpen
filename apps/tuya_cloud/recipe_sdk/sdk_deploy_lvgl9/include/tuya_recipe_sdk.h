/**
 * @file tuya_recipe_sdk.h
 * @brief Public API of the minimal Tuya cloud recipe SDK.
 *
 * Return values follow the TuyaOpen convention: 0 means success, non-zero
 * means failure. The header intentionally has no TuyaOpen dependency so it
 * can be included by any C/C++ application.
 */

#ifndef TUYA_RECIPE_SDK_H
#define TUYA_RECIPE_SDK_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    TUYA_RECIPE_NETWORK_AUTO = 0,
    TUYA_RECIPE_NETWORK_WIFI,
    TUYA_RECIPE_NETWORK_WIRED,
    TUYA_RECIPE_NETWORK_CELLULAR,
} tuya_recipe_sdk_network_t;

typedef struct {
    const char *lang;
    tuya_recipe_sdk_network_t network;
} tuya_recipe_sdk_config_t;

/**
 * @brief Initialize TuyaOpen runtime and the cloud recipe client.
 *
 * Call once before tuya_recipe_sdk_start(). The network field selects the
 * platform network manager; zero selects automatic platform selection.
 */
int tuya_recipe_sdk_init(const tuya_recipe_sdk_config_t *config);

/**
 * @brief Start the internal tuya_iot_yield() thread.
 *
 * After this call, the cloud recipe loop is triggered automatically when
 * MQTT is connected.
 */
int tuya_recipe_sdk_start(void);

/**
 * @brief Run the whole cloud recipe Atop loop synchronously.
 *
 * Must be called from a worker thread or the caller's own thread, never from
 * a TuyaOpen event callback.
 */
int tuya_recipe_sdk_run_all(void);

/**
 * @brief Set the language used by cloud recipe requests.
 */
void tuya_recipe_sdk_set_lang(const char *lang);

#ifdef __cplusplus
}
#endif

#endif /* TUYA_RECIPE_SDK_H */
