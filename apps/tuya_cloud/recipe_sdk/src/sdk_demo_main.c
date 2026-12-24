/**
 * @file sdk_demo_main.c
 * @brief Demo entry used only to validate recipe_sdk.a. Excluded from SDK package.
 */

#include "tuya_recipe_sdk.h"
#include "tal_api.h"

void main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;

    if (OPRT_OK != tuya_recipe_sdk_init(NULL)) {
        return;
    }
    tuya_recipe_sdk_start();

    for (;;) {
        tal_system_sleep(1000);
    }
}
