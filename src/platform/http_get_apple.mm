// http_get and http_request (platform/http_get.h) on macOS and iOS:
// NSURLSession.
#include "platform/http_get.h"

#import <Foundation/Foundation.h>

namespace chaotix {

bool http_request(const std::string& url, const std::string& post_data, const std::string& content_type,
                  const std::string& user_agent, HttpAnswer* answer) {
    @autoreleasepool {
        NSURL* u = [NSURL URLWithString:[NSString stringWithUTF8String:url.c_str()]];
        if (!u || ![u.scheme isEqualToString:@"https"]) return false;
        NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:u
                                                               cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                                           timeoutInterval:8.0];
        [request setValue:[NSString stringWithUTF8String:user_agent.c_str()] forHTTPHeaderField:@"User-Agent"];
        if (!post_data.empty()) {
            request.HTTPMethod = @"POST";
            request.HTTPBody = [NSData dataWithBytes:post_data.data() length:post_data.size()];
            if (!content_type.empty())
                [request setValue:[NSString stringWithUTF8String:content_type.c_str()]
                    forHTTPHeaderField:@"Content-Type"];
        }
        __block NSData* got = nil;
        __block NSInteger status = 0;
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        NSURLSessionDataTask* task = [[NSURLSession sharedSession]
            dataTaskWithRequest:request
              completionHandler:^(NSData* data, NSURLResponse* response, NSError* error) {
                  if (!error && [response isKindOfClass:[NSHTTPURLResponse class]]) {
                      status = ((NSHTTPURLResponse*)response).statusCode;
                      got = data;
                  }
                  dispatch_semaphore_signal(done);
              }];
        [task resume];
        dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);  // the session's timeout ends it
        if (status == 0 || (got && got.length > (1u << 20))) return false;
        answer->status = int(status);
        answer->body = got ? std::string(static_cast<const char*>(got.bytes), got.length) : std::string();
        return true;
    }
}

// The update check's request, as it always was: the program's name for a
// User-Agent, and only a 200 answer counts.
bool http_get(const std::string& url, std::string* body) {
    HttpAnswer answer;
    if (!http_request(url, "", "", "ChaotixRecompiled", &answer) || answer.status != 200) return false;
    *body = std::move(answer.body);
    return true;
}

}  // namespace chaotix
