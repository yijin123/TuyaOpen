/**
 * @file cloud_recipe.c
 * @brief Device-side Tuya cloud recipe (Atop) API calling loop.
 *
 * Implements the APIs described in the Tuya cloud recipe device integration guide:
 * categories, recipe list/detail, custom recipe CRUD, favorites, score,
 * banner, languages, search model, cook-time condition and sync APIs.
 */

#include "cloud_recipe.h"

#include "cJSON.h"
#include "tal_api.h"
#include "tuya_config.h"
#include "tuya_iot.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#define CLOUD_RECIPE_DEFAULT_LANG "en"

static char s_lang[16] = CLOUD_RECIPE_DEFAULT_LANG;
static bool s_auto_started = false;

static int cloud_recipe_ready(void)
{
    tuya_iot_client_t *client = tuya_iot_client_get();

    if (NULL == client || !tuya_iot_activated(client)) {
        PR_WARN("[cloud_recipe] device not activated");
        return OPRT_COM_ERROR;
    }
    if (NULL != client->config.network_check && !client->config.network_check()) {
        PR_WARN("[cloud_recipe] network is down");
        return OPRT_COM_ERROR;
    }
    if (time(NULL) < 1704067200) {
        PR_WARN("[cloud_recipe] system time is not set");
        return OPRT_COM_ERROR;
    }

    return OPRT_OK;
}

static void cloud_recipe_log_result(const char *name, cJSON *result)
{
    char *text = cJSON_PrintUnformatted(result);

    if (NULL == text) {
        PR_DEBUG("[cloud_recipe] %s => null", name);
        return;
    }
    PR_DEBUG("[cloud_recipe] %s => %s", name, text);
    cJSON_free(text);
}

static int cloud_recipe_post(const char *name, const char *api, const char *version,
                             cJSON *params, cJSON **result)
{
    int rt;
    char *body;

    if (NULL == params || NULL == result) {
        return OPRT_INVALID_PARM;
    }

    *result = NULL;
    body = cJSON_PrintUnformatted(params);
    if (NULL == body) {
        PR_ERR("[cloud_recipe] %s: build body failed", name);
        cJSON_Delete(params);
        return OPRT_COM_ERROR;
    }

    /* atop_service_comm_post_simple() appends "t" before the final '}'. */
    rt = atop_service_comm_post_simple(api, version, body, NULL, result);
    if (OPRT_OK != rt) {
        PR_ERR("[cloud_recipe] %s failed: %d", name, rt);
    } else {
        cloud_recipe_log_result(name, *result);
    }

    cJSON_free(body);
    cJSON_Delete(params);
    return rt;
}

static cJSON *cloud_recipe_new_params(void)
{
    return cJSON_CreateObject();
}

static cJSON *cloud_recipe_new_query(cJSON *params)
{
    cJSON *query = cJSON_CreateObject();

    if (NULL != query) {
        cJSON_AddItemToObject(params, "queryJson", query);
    }
    return query;
}

static int cloud_recipe_result_first_id(cJSON *result, long *id)
{
    cJSON *array = NULL;
    cJSON *item;
    cJSON *id_item;

    if (NULL == result || NULL == id) {
        return OPRT_INVALID_PARM;
    }

    if (cJSON_IsNumber(result)) {
        *id = (long)result->valuedouble;
        return OPRT_OK;
    }

    if (cJSON_IsArray(result)) {
        array = result;
    } else if (cJSON_IsObject(result)) {
        array = cJSON_GetObjectItem(result, "data");
        if (!cJSON_IsArray(array)) {
            array = cJSON_GetObjectItem(result, "result");
        }
    }

    if (!cJSON_IsArray(array) || 0 == cJSON_GetArraySize(array)) {
        return OPRT_COM_ERROR;
    }

    item = cJSON_GetArrayItem(array, 0);
    if (!cJSON_IsObject(item)) {
        return OPRT_COM_ERROR;
    }
    id_item = cJSON_GetObjectItem(item, "id");
    if (!cJSON_IsNumber(id_item)) {
        return OPRT_COM_ERROR;
    }

    *id = (long)id_item->valuedouble;
    return OPRT_OK;
}

static int cloud_recipe_call_simple(const char *name, const char *api, const char *version,
                                    cJSON *params)
{
    cJSON *result = NULL;
    int rt = cloud_recipe_post(name, api, version, params, &result);

    if (NULL != result) {
        cJSON_Delete(result);
    }
    return rt;
}

static int cloud_recipe_category_list(int level)
{
    cJSON *params = cloud_recipe_new_params();
    char name[48];

    if (NULL == params) {
        return OPRT_COM_ERROR;
    }
    cJSON_AddStringToObject(params, "lang", s_lang);
    snprintf(name, sizeof(name), "category_list_%d", level);

    if (1 == level) {
        return cloud_recipe_call_simple(name, "tuya.device.menu.category.list", "1.0", params);
    }
    return cloud_recipe_call_simple(name, "tuya.device.menu.category.list", "2.0", params);
}

static int cloud_recipe_menu_list(long *first_id)
{
    cJSON *params = cloud_recipe_new_params();
    cJSON *query;
    cJSON *result = NULL;
    int rt;

    if (NULL == params) {
        return OPRT_COM_ERROR;
    }
    query = cloud_recipe_new_query(params);
    if (NULL == query) {
        cJSON_Delete(params);
        return OPRT_COM_ERROR;
    }
    cJSON_AddStringToObject(query, "lang", s_lang);
    cJSON_AddNumberToObject(query, "pageNo", 0);
    /* Menu items are large enough to overflow the 8 KB HTTP response buffer
     * with pageSize=20; only the first id is needed for the detail call. */
    cJSON_AddNumberToObject(query, "pageSize", 1);
    cJSON_AddNumberToObject(query, "orderType", 1);

    rt = cloud_recipe_post("menu_list", "tuya.device.menu.lang.list", "1.0", params, &result);
    if (OPRT_OK == rt && NULL != first_id) {
        if (OPRT_OK != cloud_recipe_result_first_id(result, first_id)) {
            PR_WARN("[cloud_recipe] menu list is empty");
        }
    }
    if (NULL != result) {
        cJSON_Delete(result);
    }
    return rt;
}

static int cloud_recipe_menu_detail(long menu_id)
{
    cJSON *params = cloud_recipe_new_params();

    if (NULL == params) {
        return OPRT_COM_ERROR;
    }
    cJSON_AddStringToObject(params, "lang", s_lang);
    cJSON_AddNumberToObject(params, "menuId", menu_id);
    return cloud_recipe_call_simple("menu_detail", "tuya.device.menu.get", "1.0", params);
}

static int cloud_recipe_custom_list(void)
{
    cJSON *params = cloud_recipe_new_params();
    cJSON *query;

    if (NULL == params) {
        return OPRT_COM_ERROR;
    }
    query = cloud_recipe_new_query(params);
    if (NULL == query) {
        cJSON_Delete(params);
        return OPRT_COM_ERROR;
    }
    cJSON_AddStringToObject(query, "lang", s_lang);
    cJSON_AddNumberToObject(query, "pageNo", 0);
    cJSON_AddNumberToObject(query, "pageSize", 20);
    return cloud_recipe_call_simple("custom_list", "tuya.device.menu.custom.lang.list", "1.0", params);
}

static cJSON *cloud_recipe_build_custom(int id)
{
    cJSON *root = cJSON_CreateObject();
    cJSON *menu;
    cJSON *images;
    cJSON *steps;
    cJSON *cook_steps;
    cJSON *step;
    cJSON *cook;
    cJSON *args;

    if (NULL == root) {
        return NULL;
    }
    menu = cJSON_CreateObject();
    if (NULL == menu) {
        cJSON_Delete(root);
        return NULL;
    }
    cJSON_AddItemToObject(root, "menuCustomJson", menu);

    if (id > 0) {
        cJSON_AddNumberToObject(menu, "id", id);
    }
    cJSON_AddStringToObject(menu, "lang", s_lang);
    cJSON_AddStringToObject(menu, "name", "cloud recipe demo");
    cJSON_AddStringToObject(menu, "desc", "created by switch_demo");
    cJSON_AddStringToObject(menu, "productGroupId", TUYA_PRODUCT_ID);
    cJSON_AddNumberToObject(menu, "isPublish", 1);
    cJSON_AddNumberToObject(menu, "cookType", 2);
    cJSON_AddNumberToObject(menu, "cookTime", 600);

    images = cJSON_CreateArray();
    if (NULL != images) {
        cJSON_AddItemToArray(images, cJSON_CreateString("smart/xxx.jpg"));
        cJSON_AddItemToObject(menu, "mainImages", images);
    }

    steps = cJSON_CreateArray();
    if (NULL != steps) {
        step = cJSON_CreateObject();
        if (NULL != step) {
            cJSON_AddNumberToObject(step, "step", 1);
            cJSON_AddStringToObject(step, "desc", "step1");
            cJSON_AddItemToArray(steps, step);
        }
        cJSON_AddItemToObject(menu, "stepInfoParams", steps);
    }

    cook_steps = cJSON_CreateArray();
    if (NULL != cook_steps) {
        cook = cJSON_CreateObject();
        if (NULL != cook) {
            cJSON_AddNumberToObject(cook, "step", 1);
            cJSON_AddStringToObject(cook, "finishCtrl", "0");
            cJSON_AddStringToObject(cook, "desc", "start cooking");
            args = cJSON_CreateArray();
            if (NULL != args) {
                cJSON *arg = cJSON_CreateObject();
                if (NULL != arg) {
                    cJSON_AddStringToObject(arg, "dpCode", "switch");
                    cJSON_AddBoolToObject(arg, "dpValue", 1);
                    cJSON_AddItemToArray(args, arg);
                }
                cJSON_AddItemToObject(cook, "cookArgs", args);
            }
            cJSON_AddItemToArray(cook_steps, cook);
        }
        cJSON_AddItemToObject(menu, "cookStepParams", cook_steps);
    }

    return root;
}

static int cloud_recipe_custom_add(long *menu_id)
{
    cJSON *params = cloud_recipe_build_custom(0);
    cJSON *result = NULL;
    int rt;

    if (NULL == params) {
        return OPRT_COM_ERROR;
    }
    rt = cloud_recipe_post("custom_add", "tuya.device.menu.diy.add", "2.0", params, &result);
    if (OPRT_OK == rt && NULL != menu_id) {
        if (OPRT_OK != cloud_recipe_result_first_id(result, menu_id)) {
            PR_WARN("[cloud_recipe] custom_add returned no menu id");
        }
    }
    if (NULL != result) {
        cJSON_Delete(result);
    }
    return rt;
}

static int cloud_recipe_custom_update(long menu_id)
{
    cJSON *params = cloud_recipe_build_custom(menu_id);

    if (NULL == params) {
        return OPRT_COM_ERROR;
    }
    return cloud_recipe_call_simple("custom_update", "tuya.device.menu.diy.update", "2.0", params);
}

static int cloud_recipe_custom_delete(long menu_id)
{
    cJSON *params = cloud_recipe_new_params();

    if (NULL == params) {
        return OPRT_COM_ERROR;
    }
    cJSON_AddNumberToObject(params, "menuId", menu_id);
    return cloud_recipe_call_simple("custom_delete", "tuya.device.menu.diy.delete", "1.0", params);
}

static int cloud_recipe_star_list(void)
{
    cJSON *params = cloud_recipe_new_params();
    cJSON *query;

    if (NULL == params) {
        return OPRT_COM_ERROR;
    }
    query = cloud_recipe_new_query(params);
    if (NULL == query) {
        cJSON_Delete(params);
        return OPRT_COM_ERROR;
    }
    cJSON_AddStringToObject(query, "lang", s_lang);
    return cloud_recipe_call_simple("star_list", "tuya.device.menu.star.list", "2.0", params);
}

static int cloud_recipe_star_op(const char *name, const char *api, long menu_id)
{
    cJSON *params = cloud_recipe_new_params();

    if (NULL == params) {
        return OPRT_COM_ERROR;
    }
    cJSON_AddNumberToObject(params, "menuId", menu_id);
    return cloud_recipe_call_simple(name, api, "1.0", params);
}

static int cloud_recipe_star_count(void)
{
    cJSON *params = cloud_recipe_new_params();

    if (NULL == params) {
        return OPRT_COM_ERROR;
    }
    cJSON_AddStringToObject(params, "lang", s_lang);
    return cloud_recipe_call_simple("star_count", "tuya.device.menu.star.count", "1.0", params);
}

static int cloud_recipe_score_add(long menu_id)
{
    cJSON *params = cloud_recipe_new_params();
    cJSON *score;

    if (NULL == params) {
        return OPRT_COM_ERROR;
    }
    score = cJSON_CreateObject();
    if (NULL == score) {
        cJSON_Delete(params);
        return OPRT_COM_ERROR;
    }
    cJSON_AddItemToObject(params, "scoreJson", score);
    cJSON_AddNumberToObject(score, "menuId", menu_id);
    cJSON_AddNumberToObject(score, "score", 5);
    return cloud_recipe_call_simple("score_add", "tuya.device.menu.score.add", "1.0", params);
}

static int cloud_recipe_banner_list(void)
{
    cJSON *params = cloud_recipe_new_params();
    cJSON *query;

    if (NULL == params) {
        return OPRT_COM_ERROR;
    }
    query = cloud_recipe_new_query(params);
    if (NULL == query) {
        cJSON_Delete(params);
        return OPRT_COM_ERROR;
    }
    cJSON_AddNumberToObject(query, "bizType", 2);
    cJSON_AddStringToObject(query, "lang", s_lang);
    return cloud_recipe_call_simple("banner_list", "tuya.device.menu.banner.list", "1.0", params);
}

static int cloud_recipe_all_lang(void)
{
    cJSON *result = NULL;
    int rt;

    /* This API has no request parameters. Pass NULL so the ATOP layer builds a
     * valid {"t":...} body instead of stripping '}' from "{}" into {,"t":...}. */
    rt = atop_service_comm_post_simple("tuya.device.cookbook.all.lang", "1.0", NULL, NULL, &result);
    if (OPRT_OK != rt) {
        PR_ERR("[cloud_recipe] all_lang failed: %d", rt);
    } else if (NULL != result) {
        cloud_recipe_log_result("all_lang", result);
    }
    if (NULL != result) {
        cJSON_Delete(result);
    }
    return rt;
}

static int cloud_recipe_query_model(void)
{
    cJSON *params = cloud_recipe_new_params();

    if (NULL == params) {
        return OPRT_COM_ERROR;
    }
    cJSON_AddStringToObject(params, "lang", s_lang);
    return cloud_recipe_call_simple("query_model", "tuya.device.menu.query.model.list", "1.0", params);
}

static int cloud_recipe_search_condition(void)
{
    cJSON *params = cloud_recipe_new_params();
    cJSON *query;

    if (NULL == params) {
        return OPRT_COM_ERROR;
    }
    query = cloud_recipe_new_query(params);
    if (NULL == query) {
        cJSON_Delete(params);
        return OPRT_COM_ERROR;
    }
    cJSON_AddNumberToObject(query, "sourceType", 0);
    cJSON_AddStringToObject(query, "lang", s_lang);
    return cloud_recipe_call_simple("search_condition", "tuya.device.menu.search.condition", "1.0", params);
}

int cloud_recipe_run_all(void)
{
    long menu_id = 0;
    long custom_id = 0;
    int rt;
    int failed = 0;

    rt = cloud_recipe_ready();
    if (OPRT_OK != rt) {
        return rt;
    }

    PR_NOTICE("[cloud_recipe] ---- start cloud recipe loop, lang=%s ----", s_lang);

    /* 2.1 categories */
    failed += (OPRT_OK != cloud_recipe_category_list(1));
    failed += (OPRT_OK != cloud_recipe_category_list(2));

    /* 2.2 recipe list/detail */
    rt = cloud_recipe_menu_list(&menu_id);
    failed += (OPRT_OK != rt);
    if (menu_id > 0) {
        failed += (OPRT_OK != cloud_recipe_menu_detail(menu_id));
    }

    /* 2.3 custom recipe CRUD */
    failed += (OPRT_OK != cloud_recipe_custom_list());
    if (OPRT_OK == cloud_recipe_custom_add(&custom_id) && custom_id > 0) {
        failed += (OPRT_OK != cloud_recipe_custom_update(custom_id));
        failed += (OPRT_OK != cloud_recipe_custom_delete(custom_id));
    }

    /* 2.4 favorites */
    failed += (OPRT_OK != cloud_recipe_star_list());
    failed += (OPRT_OK != cloud_recipe_star_count());
    if (menu_id > 0) {
        failed += (OPRT_OK != cloud_recipe_star_op("star_add", "tuya.device.menu.star.add", menu_id));
        failed += (OPRT_OK != cloud_recipe_star_op("star_check", "tuya.device.menu.star.check", menu_id));
        failed += (OPRT_OK != cloud_recipe_star_op("star_delete", "tuya.device.menu.star.delete", menu_id));
    }

    /* 2.5 score */
    if (menu_id > 0) {
        failed += (OPRT_OK != cloud_recipe_score_add(menu_id));
    }

    /* 2.6 banner / 2.7 metadata */
    failed += (OPRT_OK != cloud_recipe_banner_list());
    failed += (OPRT_OK != cloud_recipe_all_lang());
    failed += (OPRT_OK != cloud_recipe_query_model());
    failed += (OPRT_OK != cloud_recipe_search_condition());

    PR_NOTICE("[cloud_recipe] ---- loop finished, failed=%d ----", failed);
    return (0 == failed) ? OPRT_OK : OPRT_COM_ERROR;
}

static void cloud_recipe_work_cb(void *data)
{
    (void)data;
    cloud_recipe_run_all();
}

void cloud_recipe_auto_start(void)
{
    if (s_auto_started) {
        return;
    }
    s_auto_started = true;

    PR_NOTICE("[cloud_recipe] schedule auto loop");
    if (OPRT_OK != tal_workq_schedule(WORKQ_SYSTEM, cloud_recipe_work_cb, NULL)) {
        PR_ERR("[cloud_recipe] schedule workqueue failed");
        s_auto_started = false;
    }
}

void cloud_recipe_set_lang(const char *lang)
{
    if (NULL == lang || '\0' == lang[0]) {
        return;
    }
    snprintf(s_lang, sizeof(s_lang), "%s", lang);
}
