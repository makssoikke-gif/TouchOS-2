#include "os.h"

int main(void)
{
    os_init();
    for (;;) os_frame();
}
