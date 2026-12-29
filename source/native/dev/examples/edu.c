#include <driver.h>

int main(void) {
    unsigned event = driver_event();
    driver_bind(ND_EDU, "EDU DMA");
    driver_match(0x1234, 0x11e8);
    if (event == ND_ATTACH || event == ND_REQUEST) {
        // A new value each time distinguishes successive round trips.
        if (event == ND_ATTACH) driver_state[0] = 0x4e440000;
        driver_transfer(++driver_state[0]);
        driver_status("DMA pending");
    } else if (event == ND_COMPLETE) {
        if (driver_input() != driver_state[0]) {
            driver_status("DMA mismatch");
            return 1;
        }
        driver_status("DMA verified");
    }
    return 0;
}
