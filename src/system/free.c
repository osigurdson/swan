#include "swan-system.h"
#include <stdlib.h>

void sw_sys_free_processes(struct sw_sys_processes *table) {
    free(table->items);
    free(table->spare);
    *table = (struct sw_sys_processes){ 0 };
}
