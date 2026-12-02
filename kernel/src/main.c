#include <stddef.h>
#include <stdint.h>

/* Freestanding kernel entry point placeholder.
 * A boot-protocol entry adapter will call this after it is added.
 */
void kernel_main(void)
{
    for (;;) {
        __asm__ volatile ("hlt");
    }
}
