/* Loads the bundle named by the package's QULES_BUNDLE_DIR definition. */
#include <stdio.h>
#include "qules_client.h"

int main(void)
{
    int rc = qules_client_init(QULES_BUNDLE_DIR);
    printf("%s %s: %s (system error %lu)\n", rc == 0 ? "PASS" : "FAIL",
           QULES_BUNDLE_DIR, qules_client_strerror(rc), qules_client_system_error());
    return rc == 0 ? 0 : 1;
}
