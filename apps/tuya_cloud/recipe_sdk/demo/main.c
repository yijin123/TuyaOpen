#include "tuya_recipe_sdk.h"

#include <unistd.h>

int main(void)
{
    tuya_recipe_sdk_config_t config = {
        .lang = "en",
    };

    if (0 != tuya_recipe_sdk_init(&config)) {
        return 1;
    }

    if (0 != tuya_recipe_sdk_start()) {
        return 2;
    }

    for (;;) {
        sleep(1);
    }

    return 0;
}
