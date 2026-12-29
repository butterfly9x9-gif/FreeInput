#include "core/workspace/store.h"
#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <system_error>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace mapper::core::workspace {
namespace {
namespace fs=std::filesystem;
[[noreturn]] void fail(const char* message) { throw std::runtime_error(message); }

class Lock {
#ifdef _WIN32
    HANDLE file=INVALID_HANDLE_VALUE;
#else
    int file=-1;
#endif
public:
    explicit Lock(const fs::path& path) {
#ifdef _WIN32
        file=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (file==INVALID_HANDLE_VALUE) fail("cannot lock workspace");
#else
        file=open(path.c_str(),O_CREAT|O_RDWR,0600);
        if (file<0) fail("cannot open lock");
        if (flock(file,LOCK_EX|LOCK_NB)<0) { close(file); fail("cannot lock workspace"); }
#endif
    }
    Lock(const Lock&)=delete;
    ~Lock() {
#ifdef _WIN32
        CloseHandle(file);
#else
        close(file);
#endif
    }
};

void write_sync(const fs::path& path,std::string_view data) {
#ifdef _WIN32
    HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file==INVALID_HANDLE_VALUE) fail("cannot create staging file");
    DWORD written{};
    bool ok=data.size()<=MAXDWORD && WriteFile(file,data.data(),DWORD(data.size()),&written,nullptr)
        && written==data.size() && FlushFileBuffers(file);
    if (!CloseHandle(file) || !ok) fail("workspace flush failed");
#else
    int fd=open(path.c_str(),O_CREAT|O_EXCL|O_WRONLY,0600);
    if (fd<0) fail("cannot create staging file");
    bool ok=write(fd,data.data(),data.size())==ssize_t(data.size()) && fsync(fd)==0;
    if (close(fd)<0 || !ok) fail("workspace flush failed");
#endif
}
void replace(const fs::path& temp,const fs::path& target) {
#ifdef _WIN32
    if (!MoveFileExW(temp.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
        fail("workspace replace failed");
#else
    fs::rename(temp,target);
    int dir=open(target.parent_path().c_str(),O_RDONLY|O_DIRECTORY);
    if (dir>=0) { fsync(dir); close(dir); }
#endif
}

class Directory final:public Lease {
    fs::path dir;
    Lock guard;
    fs::path path(const char* name) const { return dir/name; }
    void stage(const char* target,std::string_view data) {
        auto temp=path("editor-p3.tmp");
        std::error_code ec;
        if (fs::is_regular_file(temp)) fs::remove(temp);
        try {
            write_sync(temp,data);
            replace(temp,path(target));
        } catch (...) {
            if (fs::is_regular_file(temp,ec)) fs::remove(temp,ec);
            throw;
        }
    }
public:
    explicit Directory(fs::path p):dir(std::move(p)),guard(path("editor-p3.lock")) {}
    std::optional<std::string> read(bool backup) override {
        auto target=path(backup?"editor-p3.bak":"editor-p3.json");
        if (!fs::exists(target)) return {};
        std::ifstream file(target,std::ios::binary|std::ios::ate);
        if (!file || file.tellg()<0) fail("cannot read workspace");
        std::string data(static_cast<size_t>(file.tellg()),'\0');
        file.seekg(0);
        if (!file.read(data.data(),std::streamsize(data.size()))) fail("short workspace read");
        return data;
    }
    int recovery_revision(int minimum) override {
        // A crash may restore the same backup again. Persist the high water
        // mark before publishing a recovered document to prevent ABA.
        auto marker=path("editor-p3.generation");
        if (fs::exists(marker)) {
            std::ifstream file(marker);
            int previous{};
            if (!(file>>previous) || previous<0 || previous>=2147483646) fail("invalid recovery marker");
            minimum=std::max(minimum,previous+1);
        }
        stage("editor-p3.generation",std::to_string(minimum));
        return minimum;
    }
    void publish(std::string_view bytes,bool recovering) override {
        if (auto old=read(false)) {
            if (recovering) {
                std::string name="editor-p3.corrupt-0";
                for (size_t n=1;fs::exists(path(name.c_str()));++n) name="editor-p3.corrupt-"+std::to_string(n);
                stage(name.c_str(),*old);
            } else stage("editor-p3.bak",*old);
        }
        stage("editor-p3.json",bytes);
    }
};
}

std::unique_ptr<Lease> open_directory(std::string_view utf8) {
    if (utf8.empty() || utf8.find('\0')!=std::string_view::npos) fail("directory required");
    auto dir=fs::u8path(utf8);
    fs::create_directories(dir);
    return std::make_unique<Directory>(dir);
}
}
