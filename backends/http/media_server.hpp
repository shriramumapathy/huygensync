// The media server: the opened video's file over plain HTTP for Watch (api::MediaServer). GET and HEAD with
// byte ranges, only at /media/<token> (256 random bits, new with every file), one request per connection.
// It listens on 127.0.0.1 (this computer's player) and, only while a TV is the target, on the address the
// network reaches that TV from, answering that TV alone. Files stream in chunks; at most 8 connections.
// Withdrawing (or publishing another file) ends every transfer under way.
// Thread-safety: the api::MediaServer calls from any thread. Its own threads: one accepting, one per
// connection; all owned and joined by this object. Not real-time safe. POSIX.
#pragma once

#include <memory>

#include "huysync/api/watch.hpp"

namespace huysync::webui {

Result<std::unique_ptr<api::MediaServer>> make_media_server();

}  // namespace huysync::webui
