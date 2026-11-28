#include "boot_store.h"
#include "mock_policy.h"
#include <filesystem>
#include <fstream>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <stdexcept>
#include <cstdio>

namespace fs = std::filesystem;
namespace {
void check(bool ok, const char* why) { if (!ok) throw std::runtime_error(why); }
template<class F> void rejected(F action) {
    try { action(); } catch (const std::exception&) { return; }
    throw std::runtime_error("Expected rejection");
}
int fail_sync = 0;
}
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd) {
    if (fail_sync && --fail_sync == 0) { errno = EIO; return -1; }
    return __real_fsync(fd);
}

int main() {
    char name[] = "/tmp/zpm-boot-XXXXXX";
    if (!mkdtemp(name)) return 1;
    const fs::path root(name), dir=root/"zero-performance", config=dir/"boot-profile.conf";
    try {
        const char* disable[]{"helper","disable"};
        const char* good[]{"helper","set","balanced"};
        const char* bad[]{"helper","set","/etc/profile","extra"};
        check(!boot::config_target(2,disable) && boot::config_target(3,good)==cpufreq::find_profile("balanced"),"CLI");
        for (int argc : {1,2,3,4}) rejected([&]{boot::config_target(argc,bad);});
        const uid_t owner = getuid();
        boot::Fd parent(open(name, O_RDONLY | O_DIRECTORY | O_CLOEXEC));
        rejected([&]{boot::Store wrong_owner(parent.get(),owner+1);});
        boot::Store missing(parent.get(),owner);
        check(!missing.read().profile, "Absent directory");
        fs::create_directory(dir);
        boot::Store store(parent.get(),owner);
        check(!store.read().profile, "Absent file");
        cpufreq::MockPolicy policy;
        const auto* eco=cpufreq::find_profile("eco");
        bool granted=true;
        int writes=0;
        auto issuer=[&](uid_t uid) -> std::string {
            if (!granted || uid != 1234) throw std::runtime_error("Revoked issuer");
            return "operator";
        };
        auto config_request=[&](const cpufreq::Profile* p) {
            boot::configure(store,p,1234,issuer,[](auto&){});
        };
        auto apply=[&](const cpufreq::Profile& p) {
            ++writes;
            return cpufreq::apply(policy,p.id).outcome == cpufreq::Outcome::Applied ? 0 : 4;
        };
        auto observe=[&]{return policy.read();};
        auto run=[&]{return boot::startup(store,issuer,apply,observe);};
        check(run()==0 && !writes, "Disabled startup mutated CPU");
        rejected([&]{boot::configure(store,eco,{},issuer,[](auto&){});});
        granted=false;
        rejected([&]{config_request(eco);});
        granted=true;
        for (auto& p : cpufreq::profiles) {
            config_request(&p);
            check(store.read().profile==&p && store.read().uid==1234, "Save readback");
        }
        config_request(eco);
        const auto mtime=fs::last_write_time(config);
        struct stat old{}, same{};
        stat(config.c_str(),&old);
        config_request(eco);
        stat(config.c_str(),&same);
        check(old.st_ino==same.st_ino && fs::last_write_time(config)==mtime && !writes, "No-op replaced file");
        {
            boot::Fd lock(store.lock());
            auto pid=fork();
            if (!pid) {
                try { config_request(nullptr); } catch (...) { _exit(0); }
                _exit(1);
            }
            int status{};
            check(pid>0 && waitpid(pid,&status,0)==pid && WIFEXITED(status) && !WEXITSTATUS(status), "Lock exclusion");
        }
        granted=false;
        rejected(run);
        granted=true;
        rejected([&]{boot::startup(store,[](uid_t){return "renamed";},apply,observe);});
        rejected([&]{boot::startup(store,issuer,apply,[&]{
            auto invalid=observe();
            invalid.cm0=false;
            return invalid;
        });});
        check(!writes && run()==0 && writes==1 && policy.read().current==eco->limits, "Boot application");
        check(boot::startup(store,issuer,[](auto&){return 5;},observe)==5, "Recovery swallowed");
        rejected([&]{boot::startup(store,issuer,[](auto&){return 0;},[]{return cpufreq::MockPolicy{}.read();});});
        fail_sync=1;
        rejected([&]{config_request(nullptr);});
        check(store.read().profile==eco && !fs::exists(dir/".boot-profile.new"), "Pre-rename failure");
        fail_sync=2;
        rejected([&]{config_request(nullptr);});
        check(!store.read().profile, "Post-rename uncertainty");
        for (auto text : {"", "v2 disabled\n", "v1 eco 0 root\n", "v1 eco 01 x\n", "v1 turbo 1234 foo\n",
                          "v1 eco 1234 ../x\n", "v1 eco 1234 name\nextra", "v1 disabled\nextra"}) {
            std::ofstream(config) << text;
            rejected(run);
        }
        std::ofstream(config) << std::string(4096,'x');
        rejected(run);
        std::ofstream(config) << "v1 disabled\n";
        fs::create_hard_link(config,dir/"second-link");
        rejected(run);
        fs::remove(dir/"second-link");
        chmod(config.c_str(),0666);
        rejected(run);
        fs::remove(config);
        fs::create_symlink("/dev/null",config);
        rejected(run);
        fs::remove(config);
        mkfifo(config.c_str(),0644);
        rejected(run);
        fs::remove(config);
        chmod(dir.c_str(),0777);
        rejected([&]{boot::Store insecure(parent.get(),owner);});
        chmod(dir.c_str(),0755);
        fs::rename(dir,root/"old");
        fs::create_directory_symlink(root/"old",dir);
        rejected([&]{boot::Store insecure(parent.get(),owner);});
        check(writes==1, "Unexpected runtime mutation");
    } catch (const std::exception& e) { std::fprintf(stderr,"%s\n",e.what()); fs::remove_all(root); return 1; }
    fs::remove_all(root);
}
