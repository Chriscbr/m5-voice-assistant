#pragma once
#include "Shared.h"

namespace captain_wifi {
void begin();
void resetJoin();
bool join();
bool portalActive();
bool startPortal();
void pollPortal();
void stopPortal();
}
