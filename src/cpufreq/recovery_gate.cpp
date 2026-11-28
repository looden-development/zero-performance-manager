#include "recovery_gate.h"

#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

namespace cpufreq {
Result guarded_apply(int run_dir, Writer& writer, const char* id) {
    // Exclusive creation is both the pre-existing hold check and the interruption fence.
    const int marker = openat(run_dir, recovery_name, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (marker < 0) {
        if (errno == EEXIST) return {Outcome::RollbackIncomplete, "Recovery required"};
        return {Outcome::Rejected, "Cannot establish recovery gate"};
    }
    if (close(marker) < 0)
        return {Outcome::RollbackIncomplete, "Recovery gate close failed"};
    try {
        auto result = apply(writer, id);
        if (result.outcome != Outcome::RollbackIncomplete && unlinkat(run_dir, recovery_name, 0) < 0)
            return {Outcome::RollbackIncomplete, "Recovery gate release failed"};
        return result;
    } catch (...) {
        return {Outcome::RollbackIncomplete, "Interrupted transaction; recovery required"};
    }
}
}
