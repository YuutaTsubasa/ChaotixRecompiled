// HTTPS requests with the system's own networking, for the new version notice
// (issue #90, frontend/update_check.h) and RetroAchievements (issue #167,
// frontend/retro_achievements.h): WinHTTP on Windows, libcurl on Linux
// (loaded when the program asks, so a system without it still starts),
// NSURLSession on macOS and iOS, and Java's HttpURLConnection on Android
// (ChaotixActivity.httpGet / httpRequest). Each one checks the server's
// certificate the way the system does. They block for up to a few seconds,
// so they are called on a thread of their own.
#pragma once

#include <string>

namespace chaotix {

// The body of a 200 answer, at most 1 MB; false on any failure (no network,
// an error status, a timeout, no way to ask on this system).
bool http_get(const std::string& url, std::string* body);

struct HttpAnswer {
    int status = 0;    // the HTTP status; 0 when there was no answer at all
    std::string body;  // whatever came with it, at most 1 MB
};

// One HTTPS request: a POST of `post_data` (as `content_type`) when there is
// any, a GET otherwise, with the given User-Agent. Returns false when no
// answer came (no network, a timeout, a body over 1 MB, no way to ask on
// this system); an answer with an error status is still an answer.
bool http_request(const std::string& url, const std::string& post_data, const std::string& content_type,
                  const std::string& user_agent, HttpAnswer* answer);

}  // namespace chaotix
