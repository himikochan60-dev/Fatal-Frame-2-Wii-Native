#include <utility>
#include "account.hpp"

#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <iterator>
#include <mutex>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dpapi.h>
#include <winhttp.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace nobk::online {
namespace {

constexpr const char *kHost = "play.nobkonline.com";

Config g_config;
std::mutex g_mutex;
Session g_session;
std::string g_error;
std::atomic<State> g_state{State::signed_out};
std::thread g_worker;
std::function<void()> g_changed;

void now(State s) {
    g_state = s;
    if (g_changed) g_changed();
}

std::filesystem::path path_of(const std::string &utf8) { return std::filesystem::path(reinterpret_cast<const char8_t *>(utf8.c_str())); }

// ---- flat JSON, as in nobk_account.cpp
std::string escaped(const std::string &s) {
    std::string o;
    for (const char c : s) {
        if (c == '"' || c == '\\') o += '\\', o += c;
        else if (static_cast<unsigned char>(c) < 0x20) {
            char b[8];
            std::snprintf(b, sizeof b, "\\u%04x", c);
            o += b;
        } else o += c;
    }
    return o;
}
std::string field(const std::string &doc, const std::string &key) {
    const std::string k = "\"" + key + "\"";
    std::size_t p = doc.find(k);
    if (p == std::string::npos) return {};
    p = doc.find(':', p + k.size());
    if (p == std::string::npos) return {};
    p = doc.find_first_not_of(" \t\r\n", p + 1);
    if (p == std::string::npos || doc[p] != '"') return {};
    std::string out;
    for (++p; p < doc.size() && doc[p] != '"'; ++p) {
        if (doc[p] != '\\' || p + 1 >= doc.size()) {
            out += doc[p];
            continue;
        }
        ++p;
        if (doc[p] == 'u' && p + 4 < doc.size()) {
            const long v = std::strtol(doc.substr(p + 1, 4).c_str(), nullptr, 16);
            if (v < 0x80) out += static_cast<char>(v);
            else if (v < 0x800) out += static_cast<char>(0xC0 | v >> 6), out += static_cast<char>(0x80 | (v & 0x3F));
            else out += static_cast<char>(0xE0 | v >> 12), out += static_cast<char>(0x80 | (v >> 6 & 0x3F)), out += static_cast<char>(0x80 | (v & 0x3F));
            p += 4;
        } else out += doc[p] == 'n' ? '\n' : doc[p];
    }
    return out;
}

struct Answer {
    bool reached = false;
    int status = 0;
    std::string body;
};

// Tests on this computer: NOBK_API_ACCOUNT / NOBK_API_GAME = a port of 127.0.0.1 (plain HTTP). Never another machine.
int test_port(const char *name) {
    const char *v = std::getenv(name);
    const int p = v ? std::atoi(v) : 0;
    return p > 0 && p < 65536 ? p : 0;
}

#ifdef _WIN32
struct Handle {
    HINTERNET h = nullptr;
    ~Handle() { if (h) WinHttpCloseHandle(h); }
};
Answer request(const std::string &path, const std::string &json, int local_port, int timeout_ms, bool get = false, const std::string &extra = {}) {
    Answer a;
    Handle session, connection, req;
    session.h = WinHttpOpen(L"NOBK-PZ2/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session.h) session.h = WinHttpOpen(L"NOBK-PZ2/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session.h) return a;
    WinHttpSetTimeouts(session.h, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
    const std::string host = local_port ? "127.0.0.1" : kHost;
    connection.h = WinHttpConnect(session.h, std::wstring(host.begin(), host.end()).c_str(),
                                  local_port ? static_cast<INTERNET_PORT>(local_port) : INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connection.h) return a;
    req.h = WinHttpOpenRequest(connection.h, get ? L"GET" : L"POST", std::wstring(path.begin(), path.end()).c_str(), nullptr, WINHTTP_NO_REFERER,
                                   WINHTTP_DEFAULT_ACCEPT_TYPES, local_port ? 0 : WINHTTP_FLAG_SECURE);
    if (!req.h) return a;
    const std::string h = "X-Requested-With: nobk\r\nAccept-Language: en\r\n" + (extra.empty() ? std::string("Content-Type: application/json\r\n") : extra);
    const std::wstring headers(h.begin(), h.end());
    if (!WinHttpSendRequest(req.h, headers.c_str(), static_cast<DWORD>(-1), const_cast<char *>(json.data()), static_cast<DWORD>(json.size()),
                            static_cast<DWORD>(json.size()), 0) || !WinHttpReceiveResponse(req.h, nullptr)) {
        std::fprintf(stderr, "[nobk] no answer from %s (error %lu)\n", host.c_str(), GetLastError());
        return a;
    }
    a.reached = true;
    DWORD code = 0, size = sizeof code;
    WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX);
    a.status = static_cast<int>(code);
    for (DWORD n = 0; WinHttpQueryDataAvailable(req.h, &n) && n && a.body.size() < (get ? 6u << 20 : 1u << 20);) {
        std::string chunk(n, '\0');
        DWORD got = 0;
        if (!WinHttpReadData(req.h, chunk.data(), n, &got) || !got) break;
        a.body.append(chunk.data(), got);
    }
    return a;
}
std::string seal(const std::string &in, bool protect) {
    DATA_BLOB from{static_cast<DWORD>(in.size()), reinterpret_cast<BYTE *>(const_cast<char *>(in.data()))}, to{};
    const BOOL ok = protect ? CryptProtectData(&from, L"NOBK Online", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &to)
                            : CryptUnprotectData(&from, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &to);
    if (!ok) return {};
    std::string out(reinterpret_cast<char *>(to.pbData), to.cbData);
    SecureZeroMemory(to.pbData, to.cbData);
    LocalFree(to.pbData);
    return out;
}
#else   // the development build: only the local test servers
Answer request(const std::string &path, const std::string &json, int local_port, int timeout_ms, bool get = false, const std::string & = {}) {
    Answer a;
    if (!local_port) return a;
    const int s = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(static_cast<std::uint16_t>(local_port));
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    timeval t{timeout_ms / 1000, 0};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
    if (connect(s, reinterpret_cast<sockaddr *>(&to), sizeof to) == 0) {
        const std::string q = (get ? "GET " : "POST ") + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " +
                              std::to_string(json.size()) + "\r\n\r\n" + json;
        std::string all;
        char b[4096];
        if (send(s, q.data(), q.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(q.size()))
            for (ssize_t n; (n = recv(s, b, sizeof b, 0)) > 0;) all.append(b, static_cast<std::size_t>(n));
        const std::size_t body = all.find("\r\n\r\n");
        if (all.size() > 12 && body != std::string::npos) a.reached = true, a.status = std::atoi(all.c_str() + 9), a.body = all.substr(body + 4);
    }
    close(s);
    return a;
}
std::string seal(const std::string &in, bool) { return in; }
#endif

std::string load_token() {
    std::ifstream in(path_of(g_config.file), std::ios::binary);
    const std::string blob{std::istreambuf_iterator<char>(in), {}};
    return blob.empty() || blob.size() > 65536 ? std::string() : field(seal(blob, false), "token");
}
bool save_token(const std::string &token, const std::string &name) {
    const std::string blob = seal("{\"name\":\"" + escaped(name) + "\",\"token\":\"" + escaped(token) + "\"}", true);
    if (blob.empty()) return false;
    std::error_code ec;
    const auto file = path_of(g_config.file);
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(blob.data(), static_cast<std::streamsize>(blob.size()));
    out.close();
#ifndef _WIN32
    chmod(file.c_str(), 0600);
#endif
    return static_cast<bool>(out);
}

void fail(const std::string &why) {
    {
        std::lock_guard<std::mutex> l(g_mutex);
        g_error = why;
        g_session = {};
    }
    std::fprintf(stderr, "[nobk] sign-in: %s\n", why.c_str());
    now(State::failed);
}

std::vector<Achievement> g_achievements;
std::atomic<unsigned> g_revision{0};
std::atomic<bool> g_asking{false};

void fetch_achievements() {
    const std::string name = session().name;
    std::string q;
    for (const unsigned char c : name) {
        char b[4];
        std::snprintf(b, sizeof b, "%%%02X", c);
        q += b;
    }
    const Answer a = request("/api/" + g_config.game + "/achievements?name=" + q, "", test_port("NOBK_API_GAME"), 8000, true);
    std::vector<Achievement> list;
    if (a.reached && a.status == 200) {   // {"list": [{"id": .., "name": .., "desc": .., "at": 123 or null}, ..]}: flat objects
        for (std::size_t p = a.body.find("\"list\""); (p = a.body.find('{', p)) != std::string::npos;) {
            const std::size_t e = a.body.find('}', p);
            if (e == std::string::npos) break;
            const std::string o = a.body.substr(p, e - p + 1);
            Achievement x{field(o, "id"), field(o, "name"), field(o, "desc"), 0};
            if (const std::size_t at = o.find("\"at\""); at != std::string::npos)
                if (const std::size_t v = o.find(':', at); v != std::string::npos) x.at = std::strtoull(o.c_str() + v + 1, nullptr, 10);
            if (!x.id.empty() && !x.name.empty()) list.push_back(std::move(x));
            p = e;
        }
    }
    if (!list.empty()) {
        std::lock_guard<std::mutex> l(g_mutex);
        g_achievements.swap(list);
        ++g_revision;
    }
    g_asking = false;
}

std::string refusal(const Answer &a) {
    if (!a.reached) return "Can't reach NOBK.Online. Check your internet connection.";
    std::string e = field(a.body, "error");
    if (e.empty()) return "NOBK.Online answered with an error (" + std::to_string(a.status) + "). Try again in a minute.";
    e[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(e[0])));
    return e;
}

void run(std::string body, bool saved) {
    Answer a = request("/api/account/launcher", body, test_port("NOBK_API_ACCOUNT"), saved ? 8000 : 15000);
    for (char &c : body) c = 0;   // the password was in it
    const std::string token = field(a.body, "token"), name = field(a.body, "gamertag");
    if (!a.reached || a.status != 200 || token.empty() || name.empty()) {
        if (saved && a.reached && (a.status == 400 || a.status == 401)) {   // the token is no longer good: ask again
            std::error_code ec;
            std::filesystem::remove(path_of(g_config.file), ec);
            return fail("Your sign-in has run out. Please sign in again.");
        }
        return fail(refusal(a));
    }
    if (!save_token(token, name)) std::fprintf(stderr, "[nobk] the sign-in could not be saved: it lasts until the game is closed\n");
    const Answer g = request("/api/" + g_config.game + "/v1/signin", "{\"token\":\"" + escaped(token) + "\"}", test_port("NOBK_API_GAME"), 10000);
    Session s{name, field(a.body, "country"), field(g.body, "user"), field(g.body, "key")};
    if (!g.reached || g.status != 200 || s.user.empty() || s.key.empty())
        return fail(g.status == 404 || g.status == 502 ? "This game's server is not running right now. Try again later." : refusal(g));
    {
        std::lock_guard<std::mutex> l(g_mutex);
        g_session = s;
        g_error.clear();
    }
    std::fprintf(stderr, "[nobk] signed in as %s\n", name.c_str());
    now(State::signed_in);
    refresh_achievements();
}

void begin(std::string body, bool saved) {
    if (g_state == State::working) return;
    if (g_worker.joinable()) g_worker.join();
    now(State::working);
    g_worker = std::thread(run, std::move(body), saved);
}

}  // namespace

void start(const Config &config) {
    static bool started = false;   // the window before the game may have started it already
    if (std::exchange(started, true)) return;
    g_config = config;
    retry();
}
void retry() {
    const std::string token = load_token();
    if (!token.empty()) begin("{\"token\":\"" + escaped(token) + "\"}", true);
}
void sign_in(const std::string &username, std::string password) {
    begin("{\"username\":\"" + escaped(username) + "\",\"password\":\"" + escaped(password) + "\"}", false);
    for (char &c : password) c = 0;
}
void sign_out() {
    if (g_worker.joinable()) g_worker.join();
    std::error_code ec;
    std::filesystem::remove(path_of(g_config.file), ec);
    {
        std::lock_guard<std::mutex> l(g_mutex);
        g_session = {};
        g_error.clear();
    }
    now(State::signed_out);
}
void on_change(std::function<void()> f) { g_changed = std::move(f); }
int get(const std::string &path, std::string *answer) {
    const Answer a = request(path, "", test_port("NOBK_API_GAME"), 15000, true);
    if (answer) *answer = a.body;
    return a.reached ? a.status : 0;
}
int post(const std::string &path, const std::string &body, const char *type, std::string *answer) {
    const Session s = session();
    const Answer a = request(path, body, test_port("NOBK_API_GAME"), 20000, false,
                             std::string("Content-Type: ") + type + "\r\nX-NOBK-User: " + s.user + "\r\nX-NOBK-Key: " + s.key + "\r\n");
    if (answer) *answer = a.body;
    return a.reached ? a.status : 0;
}
void stop() {
    if (g_worker.joinable()) g_worker.join();
}
void refresh_achievements() {
    if (g_state != State::signed_in || g_asking.exchange(true)) return;
    std::thread(fetch_achievements).detach();
}
std::vector<Achievement> achievements() {
    std::lock_guard<std::mutex> l(g_mutex);
    return g_achievements;
}
unsigned revision() { return g_revision; }
State state() { return g_state; }
Session session() {
    std::lock_guard<std::mutex> l(g_mutex);
    return g_session;
}
std::string error() {
    std::lock_guard<std::mutex> l(g_mutex);
    return g_error;
}
bool has_saved() { return !load_token().empty(); }

}  // namespace nobk::online
