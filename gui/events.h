#pragma once

#include <inttypes.h>
#include <map>

namespace pl
{

enum EventId : int32_t
{
    EVENT_ID_INVALID = -1,
    EVENT_ID_COLOR_PARAMETERS_CHANGED = 0,
    EVENT_ID_TONE_CURVE_CHANGED = 1,

    EVENT_ID_UNDO = 1000,
    EVENT_ID_REDO = 1001,
    EVENT_ID_SAVE_PREVIEW_IMG = 1002,
    EVENT_ID_SAVE_IMG = 1003,
    EVENT_ID_OPEN_IMG = 1004
};

static const std::map<EventId, std::string> s_events_map =
{
    { EVENT_ID_INVALID , "Invalid Event"},
    { EVENT_ID_COLOR_PARAMETERS_CHANGED, "Color parameter chaged"},
    { EVENT_ID_TONE_CURVE_CHANGED, "Tone curve changed"},
};

struct Event
{
    Event(EventId id = EVENT_ID_INVALID) : event_id(id) {}
    EventId event_id = EVENT_ID_INVALID;
};

}
