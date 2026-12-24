/**
 * @file recipe_sdk.c
 * @brief Minimal Tuya cloud recipe SDK implementation.
 *
 * Provides a library-style API: no main(), no CLI, no DP reporting, no OTA.
 * The SDK owns the tuya_iot_yield() thread and triggers the cloud recipe loop
 * after MQTT is connected.
 */

#include "tuya_recipe_sdk.h"

#include "cloud_recipe.h"
#include "cJSON.h"
#include "mqtt_bind.h"
#include "netmgr.h"
#include "tal_api.h"
#include "tkl_output.h"
#include "tuya_authorize.h"
#include "tuya_config.h"
#include "tuya_iot.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#if defined(ENABLE_QRCODE) && (ENABLE_QRCODE == 1)
#include "qrencode_print.h"
#endif

#ifndef TUYA_RECIPE_SDK_LOG_LEVEL
#define TUYA_RECIPE_SDK_LOG_LEVEL TAL_LOG_LEVEL_NOTICE
#endif

static tuya_iot_client_t s_client;
static tuya_iot_license_t s_license;
static THREAD_HANDLE s_yield_thread = NULL;
static bool s_inited = false;

static void sdk_log_output_cb(const char *str)
{
    tkl_log_output(str);
}

static void sdk_ensure_time(void)
{
    time_t now = time(NULL);
    struct timespec ts;

    if (now > 1704067200) {
        return;
    }

    static const char mon[][4] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    struct tm t = {0};
    char m[4];
    int d, y, hh, mm, ss, i;

    if (sscanf(__DATE__, "%3s %2d %4d", m, &d, &y) == 3 &&
        sscanf(__TIME__, "%2d:%2d:%2d", &hh, &mm, &ss) == 3) {
        for (i = 0; i < 12; i++) {
            if (strcmp(m, mon[i]) == 0) {
                t.tm_mon = i;
                break;
            }
        }
        t.tm_mday = d;
        t.tm_year = y - 1900;
        t.tm_hour = hh;
        t.tm_min  = mm;
        t.tm_sec  = ss;
        ts.tv_sec = mktime(&t);
        ts.tv_nsec = 0;
        clock_settime(CLOCK_REALTIME, &ts);
        PR_NOTICE("System time corrected to compile time: %s %s", __DATE__, __TIME__);
    }
}

static void sdk_event_handler_on(tuya_iot_client_t *client, tuya_event_msg_t *event)
{
    (void)client;

    switch (event->id) {
    case TUYA_EVENT_MQTT_CONNECTED:
        cloud_recipe_auto_start();
        break;

    case TUYA_EVENT_DIRECT_MQTT_CONNECTED: {
#if defined(ENABLE_QRCODE) && (ENABLE_QRCODE == 1)
        char buffer[255];
        snprintf(buffer, sizeof(buffer),
                 "https://smartapp.tuya.com/s/p?p=%s&uuid=%s&v=2.0",
                 TUYA_PRODUCT_ID, s_license.uuid);
        qrcode_string_output(buffer, sdk_log_output_cb, 0);
#endif
    } break;

    default:
        break;
    }
}

static bool sdk_network_check(void)
{
    netmgr_status_e status = NETMGR_LINK_DOWN;

    netmgr_conn_get(NETCONN_AUTO, NETCONN_CMD_STATUS, &status);
    return status == NETMGR_LINK_DOWN ? false : true;
}

static netmgr_type_e sdk_network_type(tuya_recipe_sdk_network_t network)
{
    switch (network) {
    case TUYA_RECIPE_NETWORK_WIFI:
        return NETCONN_WIFI;
    case TUYA_RECIPE_NETWORK_WIRED:
        return NETCONN_WIRED;
    case TUYA_RECIPE_NETWORK_CELLULAR:
        return NETCONN_CELLULAR;
    case TUYA_RECIPE_NETWORK_AUTO:
    default:
        return NETCONN_AUTO;
    }
}

static void sdk_yield_thread(void *arg)
{
    (void)arg;

    for (;;) {
        tuya_iot_yield(&s_client);
    }
}

int tuya_recipe_sdk_init(const tuya_recipe_sdk_config_t *config)
{
    OPERATE_RET rt;

    if (s_inited) {
        if (NULL != config && NULL != config->lang) {
            tuya_recipe_sdk_set_lang(config->lang);
        }
        return OPRT_OK;
    }

    cJSON_InitHooks(&(cJSON_Hooks){.malloc_fn = tal_malloc, .free_fn = tal_free});
    tal_time_service_init();
    tal_log_init(TUYA_RECIPE_SDK_LOG_LEVEL, 1024, (TAL_LOG_OUTPUT_CB)tkl_log_output);
    sdk_ensure_time();

    tal_kv_init(&(tal_kv_cfg_t){
        .seed = "vmlkasdh93dlvlcy",
        .key  = "dflfuap134ddlduq",
    });
    tal_sw_timer_init();
    tal_workq_init();

    if (OPRT_OK != tuya_authorize_read(&s_license)) {
        s_license.uuid    = TUYA_OPENSDK_UUID;
        s_license.authkey = TUYA_OPENSDK_AUTHKEY;
        PR_WARN("license not found, using built-in UUID/AUTHKEY");
    }

    rt = tuya_iot_init(&s_client, &(const tuya_iot_config_t){
                                        .software_ver  = "1.0.0",
                                        .productkey    = TUYA_PRODUCT_ID,
                                        .uuid          = s_license.uuid,
                                        .authkey       = s_license.authkey,
                                        .event_handler = sdk_event_handler_on,
                                        .network_check = sdk_network_check,
                                    });
    if (OPRT_OK != rt) {
        PR_ERR("tuya_iot_init failed: %d", rt);
        return rt;
    }

    tuya_recipe_sdk_network_t network = TUYA_RECIPE_NETWORK_AUTO;
    if (NULL != config) {
        network = config->network;
    }
    netmgr_init(sdk_network_type(network));
    tuya_iot_token_get_port_register(&s_client, mqtt_bind_token_get);
    tuya_iot_start(&s_client);

    if (NULL != config && NULL != config->lang) {
        tuya_recipe_sdk_set_lang(config->lang);
    }

    s_inited = true;
    PR_NOTICE("tuya recipe sdk initialized");
    return OPRT_OK;
}

int tuya_recipe_sdk_start(void)
{
    THREAD_CFG_T thrd_param = {0};

    if (!s_inited) {
        return OPRT_COM_ERROR;
    }
    if (NULL != s_yield_thread) {
        return OPRT_OK;
    }

    thrd_param.stackDepth = 1024 * 8;
    thrd_param.priority   = THREAD_PRIO_1;
    thrd_param.thrdname   = "tuya_recipe_sdk";

    OPERATE_RET rt = tal_thread_create_and_start(&s_yield_thread, NULL, NULL,
                                                 sdk_yield_thread, NULL, &thrd_param);
    if (OPRT_OK != rt) {
        PR_ERR("create tuya_iot_yield thread failed: %d", rt);
        return rt;
    }

    PR_NOTICE("tuya recipe sdk started");
    return OPRT_OK;
}

int tuya_recipe_sdk_run_all(void)
{
    if (!s_inited) {
        return OPRT_COM_ERROR;
    }
    return cloud_recipe_run_all();
}

void tuya_recipe_sdk_set_lang(const char *lang)
{
    cloud_recipe_set_lang(lang);
}
