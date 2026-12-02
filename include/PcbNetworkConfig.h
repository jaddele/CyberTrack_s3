#pragma once
#if __has_include("local_config.h")
#include "local_config.h"
#else
#include "local_config.example.h"
#endif
#ifndef CYBERTRACK_VISION_HOST
#define CYBERTRACK_VISION_HOST CYBERTRACK_VOICE_HOST
#endif
#ifndef CYBERTRACK_VISION_PORT
#define CYBERTRACK_VISION_PORT 8766
#endif
