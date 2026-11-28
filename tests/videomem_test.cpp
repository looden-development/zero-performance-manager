#include "videomem.h"

#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fcntl.h>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <stdexcept>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;
namespace {
using namespace std::string_literals;
#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)
template<class F> void rejects(F check) {
    try { check(); } catch (const std::exception&) { return; }
    throw std::runtime_error("Unexpected acceptance");
}
const std::string prefix = "# gpu_mem=64\r\nsplash_screen=custom.bin\r\n";
const std::string suffix = "\r\ndtoverlay=vc4-kms-v3d,cma-64\n[cm5]\notg_mode=1\n"
                           "[all]\ndtparam=i2c_arm=on\ndtoverlay=imx219";
std::string config(const std::string& value) { return prefix + "gpu_mem=" + value + suffix; }
std::string get(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    CHECK(in.is_open());
    return {std::istreambuf_iterator<char>(in), {}};
}
void put(const fs::path& path, const std::string& data) {
    std::ofstream out(path, std::ios::binary);
    out << data;
    out.close();
    CHECK(out.good());
}
struct Fixture {
    fs::path root, boot, backup, run, target, previous;
    int b, p, r;
    Fixture() {
        char pattern[] = "/tmp/zpm-videomem-XXXXXX";
        CHECK(mkdtemp(pattern));
        root = pattern;
        boot = root / "boot";
        backup = root / "backup";
        run = root / "run";
        for (const auto& dir : {boot, backup, run}) fs::create_directory(dir);
        target = boot / "config.txt";
        previous = backup / "zpm-videomem.previous";
        put(target, config("128"));
        b = open(boot.c_str(), O_DIRECTORY | O_RDONLY);
        p = open(backup.c_str(), O_DIRECTORY | O_RDONLY);
        r = open(run.c_str(), O_DIRECTORY | O_RDONLY);
        CHECK(b >= 0 && p >= 0 && r >= 0);
    }
    ~Fixture() { close(b); close(p); close(r); fs::remove_all(root); }
    int apply(std::string_view value) { return videomem::update(b, p, r, value); }
};
struct stat metadata(const fs::path& path) {
    struct stat st{};
    CHECK(!stat(path.c_str(), &st));
    return st;
}
bool unchanged(const struct stat& a, const struct stat& b) {
    return a.st_ino == b.st_ino && a.st_ctim.tv_sec == b.st_ctim.tv_sec && a.st_ctim.tv_nsec == b.st_ctim.tv_nsec;
}
std::string_view cli(std::initializer_list<const char*> args) {
    std::vector<const char*> argv{"zpm-videomem"};
    argv.insert(argv.end(), args);
    return videomem::request(static_cast<int>(argv.size()), argv.data());
}
void arguments() {
    for (const char* value : {"32","64","96","128"}) {
        CHECK(cli({"set",value}) == value);
        rejects([&] { cli({"set",value,"--accept-limited-mode"}); });
    }
    CHECK(cli({"set","16","--accept-limited-mode"}) == "16");
    CHECK(cli({"restore-default"}) == "128");
    for (auto bad : {"0","8","15","16","17","256","032","-32","32 ","32;id","/tmp/file"})
        rejects([&] { cli({"set",bad}); });
    rejects([] { cli({}); }); rejects([] { cli({"set"}); });
    rejects([] { cli({"set","16","--force"}); });
    rejects([] { cli({"set","16","--accept-limited-mode","extra"}); });
    rejects([] { cli({"restore-default","16"}); }); rejects([] { cli({"edit","64"}); });
}
void syntax() {
    for (auto from : {"16","32","64","96","128"})
        for (auto to : {"16","32","64","96","128"})
            CHECK(videomem::replacement(config(from),to) == config(to));
    for (auto line : {"gpu_mem=32", "[cm4]\ngpu_mem=128", "[all]\ngpu_mem=64",
                      "gpu_mem_256=128", "gpu_mem_512=64", "gpu_mem_1024=64",
                      "include extra.txt","include=extra.txt","start_x=1","fixup_file=fixup.dat",
                      "start_file=start.elf","start_debug=1","os_prefix=alternate/","total_mem=512",
                      "kernel=boot.img","boot_partition=2","[tryboot]","[all","foo",
                      "gpu_mem =32","dtparam=i2c_arm==on","dtoverlay=vc4-kms-v3d,,cma-64",
                      "arm_64bit=offff"," arm_64bit=1","dtoverlay=../other","foo=bar"})
        rejects([&] { videomem::replacement("gpu_mem=96\n"s + line,"64"); });
    for (auto bad : {"", "# gpu_mem=128","gpu_mem=64foo","gpu_mem=015","gpu_mem=256",
                     "[cm4]\ngpu_mem=64","gpu_mem=96\rgpu_mem=32"})
        rejects([&] { videomem::replacement(bad,"64"); });
    rejects([] { videomem::replacement("gpu_mem=32\n#\0x"s,"64"); });
    rejects([] { videomem::replacement("gpu_mem=32\ndtoverlay="+std::string(100,'a'),"64"); });
    rejects([] { videomem::replacement(std::string(65537,'#'),"64"); });
    CHECK(videomem::replacement("[cm4]\notg_mode=1\n[all]\ngpu_mem=64","128") ==
                                "[cm4]\notg_mode=1\n[all]\ngpu_mem=128");
}
void platform() {
    constexpr auto model = "Raspberry Pi Compute Module 0 Rev 1.0";
    constexpr auto carrier = "cardputerzero,powerfail-suo";
    videomem::check_platform(model, carrier);
    rejects([&] { videomem::check_platform("Raspberry Pi 4", carrier); });
    rejects([&] { videomem::check_platform(model, "another carrier"); });
    Fixture f;
    rejects([&] { videomem::check_boot_mount(f.b); });
    for (auto name : {"autoboot.txt","tryboot.txt","boot.txt","boot.img","tryboot.img"}) {
        put(f.boot / name, "");
        rejects([&] { f.apply("128"); });
        fs::remove(f.boot / name);
    }
    fs::rename(f.target, f.root / "other");
    fs::create_symlink(f.root / "other", f.target);
    rejects([&] { f.apply("64"); });
    CHECK(get(f.root / "other") == config("128"));
    fs::remove(f.target);
    CHECK(!mkfifo(f.target.c_str(),0600));
    rejects([&] { f.apply("64"); });
    CHECK(!fs::exists(f.previous));
}

enum class Fault { None, BackupWrite, BackupSync, TempWrite, Rename, Edit, DirectorySync,
                   FinalSync, Readback, IndeterminateRename, ChangedAfterRenameError, Concurrent };
Fault fault = Fault::None;
Fixture* fx = nullptr;
bool fired = false;
int busy = -1;

void transaction() {
    Fixture f;
    auto original = metadata(f.target);
    CHECK(f.apply("128") == 0 && unchanged(original,metadata(f.target)) && !fs::exists(f.previous));
    std::string before = "128";
    for (auto value : {"16","64","32","96","128"}) {
        const auto target = std::string_view(value) == "128" ? cli({"restore-default"}) : value;
        CHECK(f.apply(target) == 0);
        CHECK(get(f.previous) == config(before) && get(f.target) == config(value));
        CHECK((metadata(f.previous).st_mode & 07777) == 0600);
        const auto saved = metadata(f.previous), current = metadata(f.target);
        CHECK(f.apply(target) == 0);
        CHECK(unchanged(saved,metadata(f.previous)) && unchanged(current,metadata(f.target)));
        before = value;
    }
}
void failures() {
    for (auto inject : {Fault::BackupWrite,Fault::BackupSync,Fault::TempWrite,Fault::Rename,Fault::Edit,
                        Fault::DirectorySync,Fault::FinalSync,Fault::Readback,Fault::IndeterminateRename,
                        Fault::ChangedAfterRenameError}) {
        Fixture f;
        fx = &f; fault = inject; fired = false;
        if (inject == Fault::DirectorySync || inject == Fault::FinalSync ||
            inject == Fault::Readback || inject == Fault::IndeterminateRename ||
            inject == Fault::ChangedAfterRenameError) {
            CHECK(f.apply("64") == 5);
            CHECK(get(f.previous) == config("128"));
            CHECK(get(f.target) == config(inject == Fault::Readback ? "96" : "64"));
        } else {
            rejects([&] { f.apply("64"); });
            CHECK(get(f.target) == config(inject == Fault::Edit ? "96" : "128"));
        }
        CHECK(fired);
        fault = Fault::None;
        CHECK(!fs::exists(f.boot / "zpmvm.tmp") && !fs::exists(f.backup / ".zpm-videomem.previous.new"));
        fx = nullptr;
    }
    Fixture f;
    for (auto path : {f.previous, f.boot / "zpmvm.tmp", f.backup / ".zpm-videomem.previous.new"}) {
        fs::create_symlink(f.target,path);
        rejects([&] { f.apply("64"); });
        CHECK(fs::is_symlink(path) && get(f.target) == config("128"));
        fs::remove(path);
    }
}
void lock() {
    Fixture f;
    fx = &f; fault = Fault::Concurrent;
    CHECK(f.apply("32") == 0 && fired && busy == 6);
    fault = Fault::None; fx = nullptr;
    const auto inode = metadata(f.run / "zpm-videomem.lock").st_ino;
    CHECK(f.apply("96") == 0 && metadata(f.run / "zpm-videomem.lock").st_ino == inode);
    Fixture unsafe;
    fs::create_symlink(unsafe.target,unsafe.run / "zpm-videomem.lock");
    rejects([&] { unsafe.apply("32"); });
    CHECK(!fs::exists(unsafe.previous) && get(unsafe.target) == config("128"));
}
bool hit(Fault which, int fd, const fs::path& path) {
    if (fault != which || fs::read_symlink("/proc/self/fd/"+std::to_string(fd)) != path) return false;
    fired = true;
    return true;
}
int io_error() { errno = EIO; return -1; }
} // namespace

// Linker wrappers belong exclusively to this fixture executable.
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd) {
    if (fx) {
        if (hit(Fault::BackupSync,fd,fx->backup) || hit(Fault::DirectorySync,fd,fx->boot)) return io_error();
        if (hit(Fault::Edit,fd,fx->boot / "zpmvm.tmp")) put(fx->target,config("96"));
        if (hit(Fault::Concurrent,fd,fx->boot / "zpmvm.tmp")) {
            const pid_t child = fork();
            CHECK(child >= 0);
            if (!child) { fault = Fault::None; _exit(fx->apply("96")); }
            int status{};
            CHECK(waitpid(child,&status,0) == child && WIFEXITED(status));
            busy = WEXITSTATUS(status);
        }
    }
    return __real_fsync(fd);
}
extern "C" int __wrap_syncfs(int fd) {
    if (fx && hit(Fault::FinalSync,fd,fx->boot)) return io_error();
    if (fx && hit(Fault::Readback,fd,fx->boot)) put(fx->target,config("96"));
    // Avoid flushing the host filesystem that happens to contain the fixture.
    return __real_fsync(fd);
}
extern "C" int __real_renameat(int,const char*,int,const char*);
extern "C" int __wrap_renameat(int source,const char* name,int dest,const char* target) {
    if (fx && std::string_view(target) == "config.txt") {
        if (fault == Fault::Rename) { fired = true; errno = ENOSPC; return -1; }
        if (fault == Fault::IndeterminateRename || fault == Fault::ChangedAfterRenameError) {
            CHECK(!__real_renameat(source,name,dest,target));
            fired = true;
            errno = fault == Fault::IndeterminateRename ? EIO : ENOSPC;
            return -1;
        }
    }
    return __real_renameat(source,name,dest,target);
}
extern "C" ssize_t __real_write(int,const void*,size_t);
extern "C" ssize_t __wrap_write(int fd,const void* bytes,size_t count) {
    if (fx && (hit(Fault::TempWrite,fd,fx->boot / "zpmvm.tmp") ||
               hit(Fault::BackupWrite,fd,fx->backup / ".zpm-videomem.previous.new"))) return io_error();
    return __real_write(fd,bytes,count);
}
int main(int argc, char** argv) {
    try {
        CHECK(argc == 2);
        std::string suite = argv[1];
        if (suite == "arguments") arguments();
        else if (suite == "syntax") syntax();
        else if (suite == "platform") platform();
        else if (suite == "transaction") transaction();
        else if (suite == "failures") failures();
        else if (suite == "lock") lock();
        else return 2;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
