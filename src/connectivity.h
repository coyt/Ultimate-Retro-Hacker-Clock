#pragma once

#include "settings.h"

namespace net {
void begin(const UnitSettings& config);
void changeWifi(const UnitSettings& config);
void tick(const UnitSettings& config);
bool online();
bool accessPoint();
const char* id();
const char* hostname();
const char* setupName();
const char* setupKey();
const char* internetStatus();
}
