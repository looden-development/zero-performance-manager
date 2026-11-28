#include "cpu_tuning.h"

#include <algorithm>
#if !USE_DESKTOP
#include "linux_policy.h"
#endif

namespace viewmodel {

bool CpuTuning::read_policy() {
    try {
#if USE_DESKTOP
        auto next = backend_.read();
        cpufreq::validate(next);
#else
        auto next = cpufreq::read_linux_policy();
#endif
        if (state_ && state_->current == next.current && state_->frequencies == next.frequencies &&
            state_->governors == next.governors) return false;
        state_ = std::move(next);
    } catch (const std::exception& e) {
        const bool changed = state_.has_value() || message_ != e.what();
        state_.reset();
        message_ = e.what();
        return changed;
    }
    return true;
}

bool CpuTuning::check_gate() {
    const bool previous = gate_;
    gate_ = authorization_ && authorization_->recovery_held();
    return gate_ != previous;
}

const char* CpuTuning::status() const {
    if (pending()) return boot_phase_ ? "Updating boot preference..." : "Applying runtime profile...";
    if (recovery_ && restoring_runtime_ && boot_.readable && !boot_.saved)
        return "Boot disabled; recovery required";
    if (recovery_) return "Recovery hold: stop and contact administrator";
    if (gate_) return "CPU changes locked: busy or recovery required";
    if (preview_) return "Read-only: mock telemetry";
    return message_.c_str();
}

bool CpuTuning::read_boot() {
    auto next = boot_control_->read_boot();
    if (boot_ == next) return false;
    boot_ = next;
    return true;
}
void CpuTuning::refresh_policy(bool include_boot) {
    const bool gate_changed = check_gate();
    const bool boot_changed = include_boot && read_boot();
    const bool policy_changed = read_policy();
    if (!policy_changed && !gate_changed && !boot_changed) return;
    if (!pending() && state_ && (policy_changed || boot_changed)) message_.clear();
    if (!enabled(focus_)) focus_ = Control::Profile;
    if ((dialog_ == Dialog::Restore && !default_available()) ||
        (dialog_ == Dialog::SetBoot && !enabled(Control::SetBoot)) ||
        (dialog_ == Dialog::DisableBoot && !enabled(Control::DisableBoot)) ||
        (dialog_ == Dialog::Apply && !available())) dialog_ = Dialog::None;
    changed_.notify();
}

void CpuTuning::open() {
    dialog_ = Dialog::None;
    focus_ = Control::Profile;
    message_.clear();
    check_gate();
    read_policy();
    read_boot();
    const auto* active = state_ ? cpufreq::identify(state_->current) : nullptr;
    if (!pending()) index_ = active ? static_cast<size_t>(active - cpufreq::profiles.data()) : 2;
    changed_.notify();
}

const char* CpuTuning::active_name() const {
    if (!state_) return "N/A";
    const auto* active = cpufreq::identify(state_->current);
    return active ? active->name : "Custom";
}

bool CpuTuning::available() const {
    return !blocked() && state_ && state_->current.governor != "userspace" && cpufreq::supports(*state_, selected().limits);
}

bool CpuTuning::default_available() const {
    return boot_.manageable && !blocked() && state_ && state_->current.governor != "userspace" &&
           cpufreq::supports(*state_, cpufreq::find_profile("balanced")->limits);
}

void CpuTuning::select(size_t index) {
    if (pending() || confirming() || !state_ || index >= cpufreq::profiles.size()) return;
    index_ = index;
    focus_ = Control::Profile;
    message_.clear();
    changed_.notify();
}

void CpuTuning::cycle(int direction) {
    if (confirming() || pending() || !direction) return;
    if (focus_ == Control::Profile) {
        const size_t count = cpufreq::profiles.size();
        select((index_ + (direction < 0 ? count - 1 : 1)) % count);
        return;
    }
    const int pos = static_cast<int>(focus_);
    const bool left = pos == 1 || pos == 3;
    if ((direction > 0) != left) return;
    const auto next = static_cast<Control>(pos + (left ? 1 : -1));
    if (enabled(next)) { focus_ = next; changed_.notify(); }
}

bool CpuTuning::enabled(Control control) const {
    switch (control) {
        case Control::Profile: return !pending();
        case Control::Apply: return available();
        case Control::SetBoot: return available() && boot_.manageable;
        case Control::DisableBoot: return !pending() && !preview_ && boot_.manageable && boot_.saved;
        case Control::Default: return default_available();
    }
    return false;
}

void CpuTuning::move_focus(int direction) {
    if (confirming() || pending() || !direction) return;
    // Selector spans both columns. Prefer the same column, then the other enabled action.
    const int pos = static_cast<int>(focus_);
    int row = (pos+1)/2;
    const int col = pos && !(pos%2) ? 1 : 0;
    for (int i=0; i<3; ++i) {
        row = (row + (direction > 0 ? 1 : 2)) % 3;
        if (row == 0) { focus_ = Control::Profile; break; }
        auto first = static_cast<Control>(row*2-1+col);
        auto second = static_cast<Control>(row*2-col);
        if (enabled(first)) { focus_ = first; break; }
        if (enabled(second)) { focus_ = second; break; }
    }
    changed_.notify();
}

void CpuTuning::activate(Control control) {
    if (pending() || confirming()) return;
    check_gate();
    read_policy();
    read_boot();
    if (enabled(control)) {
        focus_ = control;
        switch (control) {
            case Control::Profile: case Control::Apply: if (available()) dialog_ = Dialog::Apply; break;
            case Control::SetBoot: dialog_ = Dialog::SetBoot; break;
            case Control::DisableBoot: dialog_ = Dialog::DisableBoot; break;
            case Control::Default: dialog_ = Dialog::Restore; break;
        }
    }
    changed_.notify();
}
void CpuTuning::enter() {
    if (confirming()) confirm();
    else activate(focus_);
}
void CpuTuning::restore_default() {
    const auto previous = focus_;
    activate(Control::Default);
    focus_ = previous;
    changed_.notify();
}
void CpuTuning::request_apply() { activate(Control::Profile); }

void CpuTuning::cancel() {
    dialog_ = Dialog::None;
    changed_.notify();
}

void CpuTuning::confirm() {
    if (!confirming()) return;
    operation_ = dialog_;
    dialog_ = Dialog::None;
    check_gate();
    read_policy();
    read_boot();
    restoring_runtime_ = false;
    const auto& target = operation_ == Dialog::Restore ? *cpufreq::find_profile("balanced") : selected();
    if (operation_ == Dialog::Apply && available()) run_runtime(target);
    else if ((operation_ == Dialog::Restore && default_available()) ||
             (operation_ == Dialog::SetBoot && enabled(Control::SetBoot)) ||
             (operation_ == Dialog::DisableBoot && enabled(Control::DisableBoot))) {
        boot_phase_ = true;
        auto reply = boot_control_->change_boot(operation_ == Dialog::SetBoot ? &target : nullptr);
        if (reply == platform::ApplyReply::Pending) pending_ = &target;
        else finish_boot(reply, target);
    } else message_ = "Action unavailable";
    if (!enabled(focus_)) focus_ = Control::Profile;
    changed_.notify();
}

void CpuTuning::finish_boot(platform::ApplyReply reply, const cpufreq::Profile& target) {
    boot_phase_ = false;
    read_boot();
    const bool save = operation_ == Dialog::SetBoot;
    if (reply != platform::ApplyReply::Applied) {
        message_ = reply == platform::ApplyReply::Denied ? "Boot authorization denied" :
                   reply == platform::ApplyReply::Cancelled ? "Boot authorization cancelled" :
                   "Boot update unverified; check saved profile";
    } else if (!boot_.readable || boot_.saved != (save ? &target : nullptr) || (save && !boot_.own)) {
        message_ = "Boot readback mismatch";
    } else if (operation_ == Dialog::Restore) {
        restoring_runtime_ = true;
        check_gate();
        read_policy();
        if (default_available()) run_runtime(target);
        else message_ = "Boot disabled; runtime unavailable";
    } else message_ = save ? "Boot profile saved" : "Boot profile disabled";
}

void CpuTuning::run_runtime(const cpufreq::Profile& target) {
    if (authorization_) {
        const auto reply = authorization_->start(target);
        if (reply == platform::ApplyReply::Pending) pending_ = &target;
        else finish(reply, target);
    }
#if USE_DESKTOP
    else {
        const auto result = cpufreq::apply(backend_, target.id);
        using Reply = platform::ApplyReply;
        switch (result.outcome) {
            case cpufreq::Outcome::Applied: finish(Reply::Applied, target); break;
            case cpufreq::Outcome::AlreadyActive: finish(Reply::AlreadyActive, target); break;
            case cpufreq::Outcome::RollbackIncomplete: finish(Reply::Recovery, target); break;
            default: finish(Reply::Failed, target); break;
        }
    }
#endif
}

void CpuTuning::poll_request() {
    if (!pending_) return;
    const auto reply = boot_phase_ ? boot_control_->poll() : authorization_->poll();
    if (reply == platform::ApplyReply::Pending) return;
    const auto& target = *pending_;
    pending_ = nullptr;
    if (boot_phase_) finish_boot(reply, target);
    else finish(reply, target);
    if (!enabled(focus_)) focus_ = Control::Profile;
    changed_.notify();
}

void CpuTuning::finish(platform::ApplyReply reply, const cpufreq::Profile& target) {
    using Reply = platform::ApplyReply;
    read_policy();
    check_gate();
    switch (reply) {
        case Reply::Applied:
        case Reply::AlreadyActive:
            if (!state_ || !(state_->current == target.limits)) message_ = "Readback mismatch; inspect active policy";
            else message_ = reply == Reply::Applied ? "Applied: effective policy verified" : "Already active (observed)";
            break;
        case Reply::MissingHelper: message_ = "Read-only: profile helper missing or unsafe"; break;
        case Reply::MissingPolkit: message_ = "Read-only: Polkit or action unavailable"; break;
        case Reply::Denied: message_ = "Authorization denied or unavailable"; break;
        case Reply::Cancelled: message_ = "Authorization cancelled"; break;
        case Reply::Busy: message_ = "CPU profile helper busy"; break;
        case Reply::Failed: message_ = "Profile change failed; inspect active policy"; break;
        case Reply::Invalid: message_ = "Invalid helper response; inspect active policy"; break;
        case Reply::Interrupted: message_ = "Helper interrupted; inspect active policy"; break;
        case Reply::Recovery: recovery_ = true; break;
        case Reply::Pending: break;
    }
    if (restoring_runtime_) {
        read_boot();
        const bool runtime_ok = (reply == Reply::Applied || reply == Reply::AlreadyActive) &&
                                state_ && state_->current == target.limits;
        if (!boot_.readable || boot_.saved) message_ = "Restore incomplete: check boot profile";
        else if (runtime_ok) message_ = "Balanced verified; boot disabled";
        else if (recovery_) message_ = "Boot disabled; recovery required";
        else if (reply == Reply::Denied) message_ = "Boot disabled; runtime authorization denied";
        else message_ = "Boot disabled; runtime restore unverified";
    }
}

} // namespace viewmodel
