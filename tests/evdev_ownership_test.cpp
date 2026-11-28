// Exercise the device startup path with a simulated kernel and a real owned fd.
#include "linux_input.h"

#include <cerrno>
#include <cstdarg>
#include <fcntl.h>
#include <linux/input.h>
#include <unistd.h>

namespace {
enum class Keyboard { Ready, Busy, EscDown, Unreadable };
Keyboard state;
int device;
bool grabbed;
bool checked;
}

extern "C" int __wrap_ioctl(int fd, unsigned long request, ...) {
    if (fd != device) return -1;
    va_list args;
    va_start(args, request);
    int result = -1;
    if (request == EVIOCGRAB && va_arg(args, int) == 1) {
        grabbed = true;
        if (state != Keyboard::Busy) result = 0;
        else errno = EBUSY;
    } else if (_IOC_TYPE(request) == 'E' && _IOC_NR(request) == _IOC_NR(EVIOCGKEY(0)) && grabbed) {
        checked = true;
        auto* keys = va_arg(args, unsigned long*);
        if (state == Keyboard::EscDown) keys[0] |= 1UL << KEY_ESC;
        if (state != Keyboard::Unreadable) result = 0;
    }
    va_end(args);
    return result;
}

int main() {
    lv_init();
    lv_display_create(320, 170);
    for (auto scenario : {Keyboard::Ready, Keyboard::Busy, Keyboard::EscDown, Keyboard::Unreadable}) {
        state = scenario;
        grabbed = checked = false;
        device = open("/dev/null", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (device < 0) return 1;
        auto* keypad = platform::create_evdev_keypad(device, true);
        if (!grabbed || checked != (scenario != Keyboard::Busy) ||
            (keypad != nullptr) != (scenario == Keyboard::Ready)) return 1;
        if (keypad) {
            if (fcntl(device, F_GETFD) < 0) return 1;
            lv_indev_delete(keypad);
        }
        if (fcntl(device, F_GETFD) >= 0 || errno != EBADF) return 1;
    }
    lv_deinit();
}
