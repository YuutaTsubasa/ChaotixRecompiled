#include "platform/http_get.h"

#include <SDL3/SDL.h>

#if defined(SDL_PLATFORM_WINDOWS)
#include <windows.h>
#include <winhttp.h>

#include <iterator>
#elif defined(SDL_PLATFORM_ANDROID)
#include <jni.h>

#include <cstdlib>
#elif defined(SDL_PLATFORM_LINUX)
#include <dlfcn.h>
#endif

namespace chaotix {

#if defined(SDL_PLATFORM_WINDOWS) || defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_LINUX)
namespace {
constexpr size_t kMaxBody = 1 << 20;
[[maybe_unused]] constexpr int kTimeoutMs = 8000;  // Android's is in ChaotixActivity
}  // namespace
#endif

#if !defined(SDL_PLATFORM_APPLE)
// The update check's request, as it always was: the program's name for a
// User-Agent, and only a 200 answer counts.
bool http_get(const std::string& url, std::string* body) {
    HttpAnswer answer;
    if (!http_request(url, "", "", "ChaotixRecompiled", &answer) || answer.status != 200) return false;
    *body = std::move(answer.body);
    return true;
}
#endif

#if defined(SDL_PLATFORM_WINDOWS)

bool http_request(const std::string& url, const std::string& post_data, const std::string& content_type,
                  const std::string& user_agent, HttpAnswer* answer) {
    const std::wstring wurl(url.begin(), url.end());  // our own URLs: ASCII
    wchar_t host[256] = {}, path[2048] = {};
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof parts;
    parts.lpszHostName = host;
    parts.dwHostNameLength = DWORD(std::size(host));
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = DWORD(std::size(path));
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS) return false;
    // The URL's query, if any, goes with the path.
    std::wstring object = path;
    if (const size_t q = url.find('?'); q != std::string::npos && object.find(L'?') == std::wstring::npos)
        object += std::wstring(url.begin() + std::ptrdiff_t(q), url.end());
    const std::wstring agent(user_agent.begin(), user_agent.end());  // ASCII as well
    bool ok = false;
    HINTERNET session = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                    WINHTTP_NO_PROXY_BYPASS, 0);
    HINTERNET connection = nullptr, request = nullptr;
    if (session) {
        WinHttpSetTimeouts(session, kTimeoutMs, kTimeoutMs, kTimeoutMs, kTimeoutMs);
        connection = WinHttpConnect(session, host, parts.nPort, 0);
    }
    const bool post = !post_data.empty();
    if (connection)
        request = WinHttpOpenRequest(connection, post ? L"POST" : L"GET", object.c_str(), nullptr, WINHTTP_NO_REFERER,
                                     WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    std::wstring headers;
    if (post && !content_type.empty())
        headers = L"Content-Type: " + std::wstring(content_type.begin(), content_type.end()) + L"\r\n";
    if (request &&
        WinHttpSendRequest(request, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
                           headers.empty() ? 0 : DWORD(-1L),
                           post ? const_cast<char*>(post_data.data()) : WINHTTP_NO_REQUEST_DATA,
                           DWORD(post_data.size()), DWORD(post_data.size()), 0) &&
        WinHttpReceiveResponse(request, nullptr)) {
        DWORD status = 0, size = sizeof status;
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                            &status, &size, WINHTTP_NO_HEADER_INDEX);
        answer->status = int(status);
        answer->body.clear();
        ok = true;
        for (;;) {
            char buf[8192];
            DWORD got = 0;
            if (!WinHttpReadData(request, buf, sizeof buf, &got)) { ok = false; break; }
            if (got == 0) break;
            answer->body.append(buf, got);
            if (answer->body.size() > kMaxBody) { ok = false; break; }
        }
    }
    if (request) WinHttpCloseHandle(request);
    if (connection) WinHttpCloseHandle(connection);
    if (session) WinHttpCloseHandle(session);
    return ok;
}

#elif defined(SDL_PLATFORM_ANDROID)

bool http_request(const std::string& url, const std::string& post_data, const std::string& content_type,
                  const std::string& user_agent, HttpAnswer* answer) {
    // SDL attaches this thread to the VM on first use and detaches it when
    // the thread ends. The activity's class, not FindClass: a thread of our
    // own only sees the system's classes through FindClass.
    JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    jobject activity = env ? static_cast<jobject>(SDL_GetAndroidActivity()) : nullptr;
    if (!activity) return false;
    jclass c = env->GetObjectClass(activity);
    env->DeleteLocalRef(activity);
    bool ok = false;
    // ChaotixActivity.httpRequest answers "<status>\n<body>", or null.
    if (jmethodID m = env->GetStaticMethodID(
            c, "httpRequest", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;")) {
        jstring jurl = env->NewStringUTF(url.c_str());
        jstring jpost = post_data.empty() ? nullptr : env->NewStringUTF(post_data.c_str());
        jstring jtype = env->NewStringUTF(content_type.c_str());
        jstring jagent = env->NewStringUTF(user_agent.c_str());
        jstring s = static_cast<jstring>(env->CallStaticObjectMethod(c, m, jurl, jpost, jtype, jagent));
        if (env->ExceptionCheck()) env->ExceptionClear();
        if (s) {
            const char* utf = env->GetStringUTFChars(s, nullptr);
            const std::string all = utf;
            env->ReleaseStringUTFChars(s, utf);
            env->DeleteLocalRef(s);
            const size_t nl = all.find('\n');
            if (nl != std::string::npos) {
                answer->status = std::atoi(all.substr(0, nl).c_str());
                answer->body = all.substr(nl + 1);
                ok = answer->body.size() <= kMaxBody;
            }
        }
        env->DeleteLocalRef(jurl);
        if (jpost) env->DeleteLocalRef(jpost);
        env->DeleteLocalRef(jtype);
        env->DeleteLocalRef(jagent);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(c);
    return ok;
}

#elif defined(SDL_PLATFORM_LINUX)

namespace {
// The few libcurl calls and options used, by their documented values, so
// building needs no curl headers and running needs no curl at all.
using CurlInit = void* (*)();
using CurlSetopt = int (*)(void*, int, ...);
using CurlPerform = int (*)(void*);
using CurlGetinfo = int (*)(void*, int, ...);
using CurlCleanup = void (*)(void*);
constexpr int kOptWriteData = 10001, kOptUrl = 10002, kOptPostFields = 10015, kOptUserAgent = 10018,
              kOptWriteFunction = 20011, kOptPostFieldSize = 60, kOptFollowLocation = 52, kOptNoSignal = 99,
              kOptTimeoutMs = 155, kOptProtocols = 181;
constexpr int kInfoResponseCode = 0x200002;  // CURLINFO_LONG + 2
constexpr long kProtoHttps = 1 << 1;

size_t append(char* data, size_t size, size_t count, void* out) {
    std::string* body = static_cast<std::string*>(out);
    if (body->size() + size * count > kMaxBody) return 0;  // stops the transfer
    body->append(data, size * count);
    return size * count;
}
}  // namespace

bool http_request(const std::string& url, const std::string& post_data, const std::string& content_type,
                  const std::string& user_agent, HttpAnswer* answer) {
    void* lib = dlopen("libcurl.so.4", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return false;
    auto init = reinterpret_cast<CurlInit>(dlsym(lib, "curl_easy_init"));
    auto setopt = reinterpret_cast<CurlSetopt>(dlsym(lib, "curl_easy_setopt"));
    auto perform = reinterpret_cast<CurlPerform>(dlsym(lib, "curl_easy_perform"));
    auto getinfo = reinterpret_cast<CurlGetinfo>(dlsym(lib, "curl_easy_getinfo"));
    auto cleanup = reinterpret_cast<CurlCleanup>(dlsym(lib, "curl_easy_cleanup"));
    bool ok = false;
    if (void* curl = init && setopt && perform && getinfo && cleanup ? init() : nullptr) {
        answer->body.clear();
        size_t (*write)(char*, size_t, size_t, void*) = append;
        setopt(curl, kOptUrl, url.c_str());
        setopt(curl, kOptProtocols, kProtoHttps);
        setopt(curl, kOptUserAgent, user_agent.c_str());
        setopt(curl, kOptFollowLocation, 1L);
        setopt(curl, kOptNoSignal, 1L);
        setopt(curl, kOptTimeoutMs, long(kTimeoutMs));
        setopt(curl, kOptWriteFunction, write);
        setopt(curl, kOptWriteData, static_cast<void*>(&answer->body));
        // libcurl sends a POST body as application/x-www-form-urlencoded,
        // the only kind asked for (RetroAchievements' requests).
        (void)content_type;
        if (!post_data.empty()) {
            setopt(curl, kOptPostFieldSize, long(post_data.size()));
            setopt(curl, kOptPostFields, post_data.c_str());
        }
        if (perform(curl) == 0) {
            long status = 0;
            getinfo(curl, kInfoResponseCode, &status);
            answer->status = int(status);
            ok = true;
        }
        cleanup(curl);
    }
    // Left loaded: libcurl and the TLS library under it are not made to be
    // unloaded and loaded again.
    return ok;
}

#elif !defined(SDL_PLATFORM_APPLE)

bool http_request(const std::string&, const std::string&, const std::string&, const std::string&, HttpAnswer*) {
    return false;
}

#endif  // macOS and iOS: platform/http_get_apple.mm

}  // namespace chaotix
