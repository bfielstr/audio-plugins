// Presets on a plug-in's own menu (the disting NT versions of tapr, sweepr, splitr, crunchr, voidr and lfr): a parameter the
// user turns to a name and presses to load.
//
// The parameter goes back to 0 once the preset is in. So a saved patch never holds a preset's number, and loading that
// patch brings back the settings as they were saved, with what was changed since.
#pragma once

#include <distingnt/api.h>

namespace tapr::nt {
inline namespace {

struct Setting
{
    int16_t p, v;
};
constexpr int kMaxSettings = 20;
struct Preset
{
    const char* name;
    Setting set[kMaxSettings]; // (ends at the first with p 0: an input, which no preset sets). The other settings it covers go to their defaults.
};

class PresetMenu
{
public:
    // the parameter changed
    void choose (int v, int count)
    {
        if (v < 1 || v > count)
            return; // (0: this class put it back)
        wanted = last = (uint8_t)v;
        at = sweeps = 0;
        changed = false;
    }
    bool loading () const { return wanted != 0; }

    // From step (): one setting a call, as the firmware may only queue so many. It looks again until all are in.
    // covers (p): whether presets set parameter p.
    template <class Covers>
    void step (_NT_algorithm* self, const _NT_parameter* params, int numParams, int menu, const Preset* presets, Covers covers)
    {
        if (!wanted)
            return;
        const Preset& preset = presets[wanted - 1];
        for (; at < numParams; ++at)
        {
            if (!covers (at))
                continue;
            int v = params[at].def;
            for (const Setting* s = preset.set; s < preset.set + kMaxSettings && s->p; ++s)
                if (s->p == at)
                    v = s->v;
            if (self->v[at] == v)
                continue;
            NT_setParameterFromAudio ((uint32_t)NT_algorithmIndex (self), (uint32_t)at + NT_parameterOffset (), (int16_t)v);
            changed = true;
            ++at;
            return;
        }
        at = 0;
        // (a setting that something else holds, a mapping say, is let go after a few rounds)
        if (changed && ++sweeps < 8)
        {
            changed = false;
            return;
        }
        wanted = 0;
        NT_setParameterFromAudio ((uint32_t)NT_algorithmIndex (self), (uint32_t)menu + NT_parameterOffset (), 0);
    }

    // the menu's text: a preset's name, and at rest the last one loaded
    int text (char* buff, int v, const Preset* presets, int count) const
    {
        int len = 0;
        auto add = [&] (const char* s) {
            while (*s && len < kNT_parameterStringSize - 1)
                buff[len++] = *s++;
            buff[len] = 0;
        };
        if (v >= 1 && v <= count)
            add (presets[v - 1].name);
        else if (last)
        {
            add ("(");
            add (presets[last - 1].name);
            add (")");
        }
        else
            add ("Choose");
        return len;
    }

private:
    int at = 0, sweeps = 0;
    uint8_t wanted = 0, last = 0;
    bool changed = false;
};

#define PRESET_PARAMETER(count) {.name = "Preset", .min = 0, .max = (int16_t)(count), .def = 0, .unit = kNT_unitConfirm, .scaling = kNT_scalingNone, .enumStrings = nullptr},

} // namespace
} // namespace tapr::nt
