// ============================================================================
//  protocol.h - decodes the BLE packets from the phone (format: see README.md).
// ============================================================================
#pragma once
#include <Arduino.h>

// Called from the BLE task for every write. Only fills staging buffers and sets flags;
// the main loop applies them (app_state.cpp: applyPendingUpdates).
void handlePacket(const uint8_t *d, size_t n);
