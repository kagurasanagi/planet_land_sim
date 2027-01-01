#include "engine.h"
#include <windows.h>
#include "util.h"

static bool exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

// 計算に使う Python。開発では uv の環境、頒布用の zip では同梱の python フォルダー
static std::wstring python(const std::wstring& root) {
    for (const wchar_t* p : {L"\\.venv\\Scripts\\python.exe", L"\\python\\python.exe"}) if (exists(root + p)) return root + p;
    return L"";
}

std::wstring Engine::findRoot() {
    wchar_t b[2048];
    GetModuleFileNameW(nullptr, b, 2048);
    std::wstring p = b;
    for (int i = 0; i < 6; i++) {
        size_t k = p.find_last_of(L'\\');
        if (k == std::wstring::npos) break;
        p.resize(k);
        if (exists(p + L"\\planet\\engine.py") && !python(p).empty()) return p;
    }
    return L"";
}

bool Engine::start(const std::wstring& root, const std::wstring& file, const std::string& setting, std::string& err) {
    stop();
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE r = nullptr, w = nullptr;
    if (!CreatePipe(&r, &w, &sa, 0)) { err = "計算を開始できません"; return false; }
    SetHandleInformation(w, HANDLE_FLAG_INHERIT, 0);
    HANDLE log = CreateFileW((file + L".log").c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, 0, nullptr);
    std::wstring cmd = L"\"" + python(root) + L"\" -X utf8 -m planet.engine \"" + file + L"\" --stdin";
    STARTUPINFOW si{sizeof si};
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = r; si.hStdOutput = log; si.hStdError = log;
    PROCESS_INFORMATION pi{};
    job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
    li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li);
    BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS, nullptr, root.c_str(), &si, &pi);
    CloseHandle(r);
    if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
    if (!ok) { CloseHandle(w); CloseHandle(job); job = nullptr; err = "計算プログラムを起動できません"; return false; }
    AssignProcessToJobObject(job, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    proc = pi.hProcess; in = w; paused = false;
    send(setting.c_str());
    return true;
}
void Engine::send(const char* c) {
    if (!in) return;
    std::string s = std::string(c) + "\n";
    DWORD n;
    WriteFile(in, s.data(), (DWORD)s.size(), &n, nullptr);
}
bool Engine::running() { return proc && WaitForSingleObject(proc, 0) == WAIT_TIMEOUT; }
void Engine::stop() {
    if (in) { send("quit"); CloseHandle(in); in = nullptr; }
    if (proc) { WaitForSingleObject(proc, 3000); CloseHandle(proc); proc = nullptr; }
    if (job) { CloseHandle(job); job = nullptr; }
}
