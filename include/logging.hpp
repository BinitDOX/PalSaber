#pragma once
#include "paper2_scotland2/shared/logger.hpp"

static constexpr auto Logger = Paper::ConstLoggerContext("PalSaber");

#define INFO(...) ((void)0)
#define DEBUG(...) ((void)0)
#define SAY(...) Logger.fmtLog<Paper::LogLevel::INF>(__VA_ARGS__)
#define ERROR(...) Logger.fmtLog<Paper::LogLevel::ERR>(__VA_ARGS__)
#define WARN(...) Logger.fmtLog<Paper::LogLevel::WRN>(__VA_ARGS__)
