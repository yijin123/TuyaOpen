/**
 * @file tuya_config.h
 * @brief Product information used by the minimal cloud recipe SDK.
 */

#ifndef TUYA_CONFIG_H_
#define TUYA_CONFIG_H_

#if __has_include("tuya_config_secrets.h")
#include "tuya_config_secrets.h"
#endif

#ifndef TUYA_PRODUCT_ID
//#define TUYA_PRODUCT_ID      "ipo6frhymfzcb2uh"
#define TUYA_PRODUCT_ID      "2tjgn8ybw2i63a6p"
#endif

#ifndef TUYA_OPENSDK_UUID
#define TUYA_OPENSDK_UUID    "uuid9d4331e2bb1a0f5b"
#endif

#ifndef TUYA_OPENSDK_AUTHKEY
#define TUYA_OPENSDK_AUTHKEY "lCkqTMdEjb6L6Ncx93xrT48HpifUwK0g"
#endif

#endif /* TUYA_CONFIG_H_ */
