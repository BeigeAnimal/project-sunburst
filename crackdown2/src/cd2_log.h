#pragma once

#include <rex/logging/log_category.h>

REXLOG_CATEGORY(cd2, "Crackdown 2")
REXLOG_TABLE(kCD2Log, cd2)

#undef REXLOG_TRACE
#undef REXLOG_DEBUG
#undef REXLOG_INFO
#undef REXLOG_WARN
#undef REXLOG_ERROR

#define REXLOG_TRACE(...) REXLOG_CAT_TRACE(::rex::log::cd2, __VA_ARGS__)
#define REXLOG_DEBUG(...) REXLOG_CAT_DEBUG(::rex::log::cd2, __VA_ARGS__)
#define REXLOG_INFO(...) REXLOG_CAT_INFO(::rex::log::cd2, __VA_ARGS__)
#define REXLOG_WARN(...) REXLOG_CAT_WARN(::rex::log::cd2, __VA_ARGS__)
#define REXLOG_ERROR(...) REXLOG_CAT_ERROR(::rex::log::cd2, __VA_ARGS__)
