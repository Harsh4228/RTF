#pragma once

// Umbrella include — pull in the entire RTF framework.

#include "rtf/core/non_copyable.hpp"
#include "rtf/core/thread_pool.hpp"

#include "rtf/protocol/message.hpp"
#include "rtf/protocol/serializer.hpp"

#include "rtf/net/socket.hpp"
#include "rtf/net/connection.hpp"
#include "rtf/net/server.hpp"

#include "rtf/routing/router.hpp"

#include "rtf/room/room_manager.hpp"

// HTTP / REST layer
#include "rtf/http/json.hpp"
#include "rtf/http/request.hpp"
#include "rtf/http/response.hpp"
#include "rtf/http/http_router.hpp"
#include "rtf/http/http_server.hpp"
