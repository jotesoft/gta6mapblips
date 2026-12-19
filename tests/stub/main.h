#pragma once
#include "windows.h"
struct Vector3 { float x, y, z; };
#define VH_MARKER_WAYPOINT 0x85C4987Bu
#define VH_MARKER_FRIENDLY 0xFAAB68A9u
#define VH_MARKER_OBJECTIVE 0x1857A152u
#define VH_MARKER_SAFEHOUSE 0xFA79D23Fu
#define VH_MARKER_COLOUR_GREEN 0x0493C56Cu
#define VH_MARKER_COLOUR_YELLOW 0x020EAFA0u
#define VH_MARKER_COLOUR_ORANGE 0x5496DDC0u
#define VH_MARKER_COLOUR_GOLD 0x1AD05544u
#define VH_MARKER_COLOUR_LIGHT_BLUE 0xBAA4FFB4u
using KeyboardHandler = void(*)(DWORD, WORD, BYTE, BOOL, BOOL, BOOL, BOOL);
extern "C" {
void showNotification(const char*);
void logLine(const char*);
int mapMarkerAdd(Vector3, uint32_t);
BOOL mapMarkerRemove(int);
void blockGameKey(int);
void scriptRegister(HMODULE, void(*)());
void scriptWait(DWORD);
void keyboardHandlerRegister(KeyboardHandler);
void keyboardHandlerUnregister(KeyboardHandler);
}

#define WAIT(ms) scriptWait(ms)
