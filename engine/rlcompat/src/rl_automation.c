// Automation events (raylib rcore.c, zlib licence, Copyright (c) 2013-2025 Ramon Santamaria):
// recording input into an AutomationEventList and playing it back. The list's file format and
// its loading and export are raylib's own code. Recording takes key, mouse button, mouse
// position and wheel events and window resizes, maximizing, minimizing and close requests
// from sokol's events (rl_core.c passes them here); playback sets them in rl_core.c's input
// state. Gamepad, touch and gesture events are not recorded, and play back as nothing.
#include "rl_internal.h"
#include "sokol_app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUPPORT_AUTOMATION_EVENTS 1
#define MAX_AUTOMATION_EVENTS 16384

typedef enum AutomationEventType {
    EVENT_NONE = 0,
    // Input events
    INPUT_KEY_UP,                   // param[0]: key
    INPUT_KEY_DOWN,                 // param[0]: key
    INPUT_KEY_PRESSED,              // param[0]: key
    INPUT_KEY_RELEASED,             // param[0]: key
    INPUT_MOUSE_BUTTON_UP,          // param[0]: button
    INPUT_MOUSE_BUTTON_DOWN,        // param[0]: button
    INPUT_MOUSE_POSITION,           // param[0]: x, param[1]: y
    INPUT_MOUSE_WHEEL_MOTION,       // param[0]: x delta, param[1]: y delta
    INPUT_GAMEPAD_CONNECT,          // param[0]: gamepad
    INPUT_GAMEPAD_DISCONNECT,       // param[0]: gamepad
    INPUT_GAMEPAD_BUTTON_UP,        // param[0]: button
    INPUT_GAMEPAD_BUTTON_DOWN,      // param[0]: button
    INPUT_GAMEPAD_AXIS_MOTION,      // param[0]: axis, param[1]: delta
    INPUT_TOUCH_UP,                 // param[0]: id
    INPUT_TOUCH_DOWN,               // param[0]: id
    INPUT_TOUCH_POSITION,           // param[0]: x, param[1]: y
    INPUT_GESTURE,                  // param[0]: gesture
    // Window events
    WINDOW_CLOSE,                   // no params
    WINDOW_MAXIMIZE,                // no params
    WINDOW_MINIMIZE,                // no params
    WINDOW_RESIZE,                  // param[0]: width, param[1]: height
    // Custom events
    ACTION_TAKE_SCREENSHOT,         // no params
    ACTION_SETTARGETFPS             // param[0]: fps
} AutomationEventType;

// Event type name strings, required for export
static const char *autoEventTypeName[] = {
    "EVENT_NONE",
    "INPUT_KEY_UP",
    "INPUT_KEY_DOWN",
    "INPUT_KEY_PRESSED",
    "INPUT_KEY_RELEASED",
    "INPUT_MOUSE_BUTTON_UP",
    "INPUT_MOUSE_BUTTON_DOWN",
    "INPUT_MOUSE_POSITION",
    "INPUT_MOUSE_WHEEL_MOTION",
    "INPUT_GAMEPAD_CONNECT",
    "INPUT_GAMEPAD_DISCONNECT",
    "INPUT_GAMEPAD_BUTTON_UP",
    "INPUT_GAMEPAD_BUTTON_DOWN",
    "INPUT_GAMEPAD_AXIS_MOTION",
    "INPUT_TOUCH_UP",
    "INPUT_TOUCH_DOWN",
    "INPUT_TOUCH_POSITION",
    "INPUT_GESTURE",
    "WINDOW_CLOSE",
    "WINDOW_MAXIMIZE",
    "WINDOW_MINIMIZE",
    "WINDOW_RESIZE",
    "ACTION_TAKE_SCREENSHOT",
    "ACTION_SETTARGETFPS"
};

static AutomationEventList *currentEventList = NULL;        // Current automation events list, set by user, keep internal pointer

static bool automationEventRecording = false;
static unsigned int frameCounter = 0;

// Load automation events list from file, NULL for empty list, capacity = MAX_AUTOMATION_EVENTS
AutomationEventList LoadAutomationEventList(const char *fileName)
{
    AutomationEventList list = { 0 };

#if SUPPORT_AUTOMATION_EVENTS
    // Allocate and empty automation event list, ready to record new events
    list.events = (AutomationEvent *)RL_CALLOC(MAX_AUTOMATION_EVENTS, sizeof(AutomationEvent));
    list.capacity = MAX_AUTOMATION_EVENTS;

    if (fileName == NULL) TRACELOG(LOG_INFO, "AUTOMATION: New empty events list loaded successfully");
    else
    {
        // Load automation events file (binary)
        /*
        //int dataSize = 0;
        //unsigned char *data = LoadFileData(fileName, &dataSize);

        FILE *raeFile = fopen(fileName, "rb");
        unsigned char fileId[4] = { 0 };

        fread(fileId, 1, 4, raeFile);

        if ((fileId[0] == 'r') && (fileId[1] == 'A') && (fileId[2] == 'E') && (fileId[1] == ' '))
        {
            fread(&eventCount, sizeof(int), 1, raeFile);
            TRACELOG(LOG_WARNING, "Events loaded: %i\n", eventCount);
            fread(events, sizeof(AutomationEvent), eventCount, raeFile);
        }

        fclose(raeFile);
        */

        // Load events file (text)
        //unsigned char *buffer = LoadFileText(fileName);
        FILE *raeFile = fopen(fileName, "rt");

        if (raeFile != NULL)
        {
            unsigned int counter = 0;
            char buffer[256] = { 0 };
            char eventDesc[64] = { 0 };

            char *result = fgets(buffer, 256, raeFile);
            if (result != buffer) TRACELOG(LOG_WARNING, "AUTOMATION: [%s] Issue reading line to buffer", fileName);

            while (!feof(raeFile))
            {
                switch (buffer[0])
                {
                    case 'c': sscanf(buffer, "c %i", &list.count); break;
                    case 'e':
                    {
                        if (counter < list.capacity)
                        {
                            sscanf(buffer, "e %d %d %d %d %d %d %63[^\n]s", &list.events[counter].frame, &list.events[counter].type,
                                   &list.events[counter].params[0], &list.events[counter].params[1], &list.events[counter].params[2], &list.events[counter].params[3], eventDesc);

                            counter++;
                        }
                        else TRACELOG(LOG_WARNING, "AUTOMATION: Event goes beyond automated list capacity (MAX: %u): %s", list.capacity, buffer);
                    } break;
                    default: break;
                }

                result = fgets(buffer, 256, raeFile);
                if (result != buffer) TRACELOG(LOG_WARNING, "AUTOMATION: [%s] Issue reading line to buffer", fileName);
            }

            if (counter != list.count)
            {
                TRACELOG(LOG_WARNING, "AUTOMATION: Events read from file [%i] do not mach event count specified [%i]", counter, list.count);
                list.count = counter;
            }

            fclose(raeFile);

            TRACELOG(LOG_INFO, "AUTOMATION: Events file loaded successfully");
        }

        TRACELOG(LOG_INFO, "AUTOMATION: Events loaded from file: %i", list.count);
    }
#endif
    return list;
}

// Unload automation events list from file
void UnloadAutomationEventList(AutomationEventList list)
{
#if SUPPORT_AUTOMATION_EVENTS
    RL_FREE(list.events);
#endif
}

// Export automation events list as text file
bool ExportAutomationEventList(AutomationEventList list, const char *fileName)
{
    bool result = false;

#if SUPPORT_AUTOMATION_EVENTS
    // Export events as binary file
    // NOTE: Code not used, only for reference if required in the future
    /*
    if (list.count > 0)
    {
        int binarySize = 4 + sizeof(int) + sizeof(AutomationEvent)*list.count;
        unsigned char *binBuffer = (unsigned char *)RL_CALLOC(binarySize, 1);
        int offset = 0;
        memcpy(binBuffer + offset, "rAE ", 4);
        offset += 4;
        memcpy(binBuffer + offset, &list.count, sizeof(int));
        offset += sizeof(int);
        memcpy(binBuffer + offset, list.events, sizeof(AutomationEvent)*list.count);
        offset += sizeof(AutomationEvent)*list.count;

        result = SaveFileData(TextFormat("%s.rae",fileName), binBuffer, binarySize);
        RL_FREE(binBuffer);
    }
    */

    // Export events as text
    // NOTE: Save to memory buffer and SaveFileText()
    char *txtData = (char *)RL_CALLOC(256*list.count + 2048, sizeof(char)); // 256 characters per line plus some header

    int byteCount = 0;
    byteCount += sprintf(txtData + byteCount, "#\n");
    byteCount += sprintf(txtData + byteCount, "# Automation events exporter v1.0 - raylib automation events list\n");
    byteCount += sprintf(txtData + byteCount, "#\n");
    byteCount += sprintf(txtData + byteCount, "#    c <events_count>\n");
    byteCount += sprintf(txtData + byteCount, "#    e <frame> <event_type> <param0> <param1> <param2> <param3> // <event_type_name>\n");
    byteCount += sprintf(txtData + byteCount, "#\n");
    byteCount += sprintf(txtData + byteCount, "# more info and bugs-report:  github.com/raysan5/raylib\n");
    byteCount += sprintf(txtData + byteCount, "# feedback and support:       ray[at]raylib.com\n");
    byteCount += sprintf(txtData + byteCount, "#\n");
    byteCount += sprintf(txtData + byteCount, "# Copyright (c) 2023-2026 Ramon Santamaria (@raysan5)\n");
    byteCount += sprintf(txtData + byteCount, "#\n\n");

    // Add events data
    byteCount += sprintf(txtData + byteCount, "c %i\n", list.count);
    for (unsigned int i = 0; i < list.count; i++)
    {
        byteCount += snprintf(txtData + byteCount, 256, "e %i %i %i %i %i %i // Event: %s\n", list.events[i].frame, list.events[i].type,
            list.events[i].params[0], list.events[i].params[1], list.events[i].params[2], list.events[i].params[3], autoEventTypeName[list.events[i].type]);
    }

    // NOTE: Text data size exported is determined by '\0' (NULL) character
    result = SaveFileText(fileName, txtData);

    RL_FREE(txtData);
#endif

    return result;
}

// Stop recording automation events
void StopAutomationEventRecording(void)
{
#if SUPPORT_AUTOMATION_EVENTS
    automationEventRecording = false;
#endif
}

void SetAutomationEventList(AutomationEventList *list) { currentEventList = list; }
void SetAutomationEventBaseFrame(int frame) { frameCounter = frame > 0 ? (unsigned)frame : 0; }
void StartAutomationEventRecording(void) { automationEventRecording = true; }

static void record(int type, int p0, int p1) {
    if (!automationEventRecording || !currentEventList || currentEventList->count >= currentEventList->capacity) return;
    AutomationEvent *e = &currentEventList->events[currentEventList->count++];
    *e = (AutomationEvent){ .frame = frameCounter, .type = (unsigned)type, .params = { p0, p1, 0, 0 } };
}

void rlc_automation_event(const void *ev) {
    const sapp_event *e = ev;
    switch (e->type) {
    case SAPP_EVENTTYPE_KEY_DOWN: if (!e->key_repeat) record(INPUT_KEY_DOWN, (int)e->key_code, 0); break;
    case SAPP_EVENTTYPE_KEY_UP: record(INPUT_KEY_UP, (int)e->key_code, 0); break;
    case SAPP_EVENTTYPE_MOUSE_DOWN: record(INPUT_MOUSE_BUTTON_DOWN, (int)e->mouse_button, 0); break;
    case SAPP_EVENTTYPE_MOUSE_UP: record(INPUT_MOUSE_BUTTON_UP, (int)e->mouse_button, 0); break;
    case SAPP_EVENTTYPE_MOUSE_MOVE: record(INPUT_MOUSE_POSITION, (int)e->mouse_x, (int)e->mouse_y); break;
    case SAPP_EVENTTYPE_MOUSE_SCROLL: record(INPUT_MOUSE_WHEEL_MOTION, (int)e->scroll_x, (int)e->scroll_y); break;
    case SAPP_EVENTTYPE_RESIZED: record(WINDOW_RESIZE, e->window_width, e->window_height); break;
    case SAPP_EVENTTYPE_ICONIFIED: record(WINDOW_MINIMIZE, 0, 0); break;
    case SAPP_EVENTTYPE_QUIT_REQUESTED: record(WINDOW_CLOSE, 0, 0); break;
    default: break;
    }
}

void rlc_automation_frame_end(void) { frameCounter++; }

void PlayAutomationEvent(AutomationEvent event) {
    if (automationEventRecording) return;
    const int *p = event.params;
    switch (event.type) {
    case INPUT_KEY_UP: rlc_core_key(p[0], false); break;
    case INPUT_KEY_DOWN: rlc_core_key(p[0], true); break;
    case INPUT_MOUSE_BUTTON_UP: rlc_core_button(p[0], false); break;
    case INPUT_MOUSE_BUTTON_DOWN: rlc_core_button(p[0], true); break;
    case INPUT_MOUSE_POSITION: rlc_core_mouse((float)p[0], (float)p[1]); break;
    case INPUT_MOUSE_WHEEL_MOTION: rlc_core_wheel((float)p[0], (float)p[1]); break;
    case WINDOW_CLOSE: if (IsWindowReady()) sapp_request_quit(); break;
    case WINDOW_MAXIMIZE: MaximizeWindow(); break;
    case WINDOW_MINIMIZE: MinimizeWindow(); break;
    case WINDOW_RESIZE: SetWindowSize(p[0], p[1]); break;
    case ACTION_TAKE_SCREENSHOT: { static int shot = 0; TakeScreenshot(TextFormat("screenshot%03i.png", shot++)); } break;
    case ACTION_SETTARGETFPS: SetTargetFPS(p[0]); break;
    default: break;
    }
    TRACELOG(LOG_INFO, "AUTOMATION PLAY: Frame: %i | Event type: %i | Event parameters: %i, %i, %i", event.frame, event.type, p[0], p[1], p[2]);
}
