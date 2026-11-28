#include "device_video.h"
#include "videomem.h"
#include "boot_store.h"

#include <charconv>
#include <cstdint>
#include <system_error>
#include <cstring>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace platform {
int decode_video_config(std::string_view bytes) {
    // An identity replacement proves both the layout and the unique global value
    // using the unchanged helper parser.
    try {
        for (int mib : video_sizes)
            if (videomem::replacement(bytes, std::to_string(mib)) == bytes) return mib;
    } catch (const std::runtime_error&) {}
    return -1;
}
int decode_gpu_reply(std::string_view text) {
    if (text.substr(0,4) != "gpu=" || text.back() != 'M') return 0;
    int mib{};
    const char* end = text.data()+text.size()-1;
    auto parsed = std::from_chars(text.data()+4, end, mib);
    return parsed.ec == std::errc{} && parsed.ptr == end && mib > 0 ? mib : 0;
}
namespace {
int firmware_mib() {
    // The same read-only firmware query as vcgencmd get_mem gpu, with a fixed
    // request, bounded response and no subprocess or configurable command.
    for (auto node : {"/dev/vcio_gencmd", "/dev/vcio"}) {
        boot::Fd fd(open(node, O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
        if (fd.get() < 0) continue;
        struct stat st{};
        if (fstat(fd.get(), &st) || !S_ISCHR(st.st_mode)) continue;
        alignas(16) uint32_t msg[23]{sizeof(msg), 0, 0x00030080, 68, 0, 0};
        auto* response = reinterpret_cast<char*>(msg + 6);
        std::memcpy(response, "get_mem gpu", sizeof("get_mem gpu"));
        if (ioctl(fd.get(), _IOWR(100, 0, char*), msg) < 0 || msg[1] != 0x80000000 ||
            !(msg[4] & 0x80000000) || msg[5] != 0) continue;
        const auto bytes = msg[4] & 0x7fffffff;
        if (bytes <= 4 || bytes > 68) continue;
        std::string_view text(response, strnlen(response, bytes - 4));
        if (auto mib = decode_gpu_reply(text)) return mib;
    }
    return 0;
}
int configured_mib() {
    boot::Fd dir(open("/boot/firmware", O_DIRECTORY | O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
    if (dir.get() < 0) return 0;
    videomem::check_boot_mount(dir.get());
    struct stat parent{}, st{};
    if (fstat(dir.get(), &parent) || parent.st_uid || (parent.st_mode & 0022)) return -1;
    for (auto alternate : {"boot.txt","autoboot.txt","tryboot.txt","boot.img","tryboot.img"}) {
        if (!fstatat(dir.get(), alternate, &st, AT_SYMLINK_NOFOLLOW)) return -1;
        if (errno != ENOENT) return 0;
    }
    boot::Fd fd(openat(dir.get(), "config.txt", O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC));
    if (fd.get() < 0) return errno == ELOOP ? -1 : 0;
    if (fstat(fd.get(), &st)) return 0;
    if (!S_ISREG(st.st_mode) || st.st_uid || (st.st_mode & 0022) || st.st_nlink != 1 ||
        st.st_dev != parent.st_dev || st.st_size <= 0 || st.st_size > 65536) return -1;
    std::string text(st.st_size, '\0');
    size_t pos = 0;
    while (pos < text.size()) {
        auto n = ::read(fd.get(), text.data()+pos, text.size()-pos);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return 0;
        pos += n;
    }
    char extra;
    if (::read(fd.get(), &extra, 1) != 0) return 0;
    return decode_video_config(text);
}
}
VideoState DeviceVideo::read() {
    try { videomem::check_device(); }
    catch (const std::system_error&) { return {}; }
    catch (const std::exception&) { return {-1,-1}; }
    VideoState result{firmware_mib(),0};
    try { result.configured = configured_mib(); }
    catch (const std::system_error&) { result.configured = 0; }
    catch (const std::exception&) { result.configured = -1; }
    return result;
}
}
