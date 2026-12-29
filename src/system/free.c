#include "swan-system.h"
#include <stdlib.h>

void swansys_free_processes(struct swansys_processes *table) {
    free(table->items);
    free(table->spare);
    *table = (struct swansys_processes){ 0 };
}
