#pragma once

#include <Arduino.h>

// Callback function declarations (defined in main.cpp)
extern void onSolve();
extern void onReset();
extern void onLock();
extern void onUnlock();

// MQTT command structure
struct MqttCommand {
    const char* command;
    void (*callback)();
};

// Lookup table for MQTT commands
static const MqttCommand mqttCommandLookup[] = {
    // Commands from Node-RED or game-master
    { "solve",           onSolve         },
    { "reset",           onReset         },
    { "lock",            onLock          }, 
    { "unlock",          onUnlock        } 
};
