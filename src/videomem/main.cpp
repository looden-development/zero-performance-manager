#include "videomem.h"

#include <cstdio>
#include <stdexcept>
#include <unistd.h>

int main(int argc, char** argv) {
    try {
        const auto value = videomem::request(argc, argv);
        if (getuid() != 0 || geteuid() != 0) {
            std::fputs("Authenticated root invocation required\n", stderr);
            return 3;
        }
        return videomem::run(value);
    } catch (const std::invalid_argument& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 2;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 4;
    }
}
