// splitr, a disting NT plug-in (the C++ API of github.com/expertsleepersltd/distingNT_API). See README.md.
#include "SplitrEngine.h"

#include "tapr/nt/NtPresets.h"

#include <distingnt/api.h>

#include <new>

namespace {

namespace nt = splitr::nt;
namespace lfo = sweepr::nt; // (its controls' names and ranges)

// The firmware refuses a plug-in built for a newer API than its own: 13 is firmware 1.15 (as tapr's).
constexpr uintptr_t kApiVersion = kNT_apiVersion13;

enum BandField
{
    kFreq,
    kQ,
    kVolume,
    kSlope,
    kLfo,
    kSync,
    kDivision,
    kRate,
    kShape,
    kDepth,
    kQDepth,
    kVolumeDepth,
    kPhase,
    kBandFields
};
// Indices are saved in presets: only ever append.
enum
{
    kInL,
    kInR,
    kOutL,
    kOutLMode,
    kOutR,
    kOutRMode,
    kHighOutL,
    kHighOutLMode,
    kHighOutR,
    kHighOutRMode,
    kLowOutL,
    kLowOutLMode,
    kLowOutR,
    kLowOutRMode,
    kHP,
    kLP = kHP + kBandFields,
    kLink = kLP + kBandFields,
    kInvert,
    kOutput,
    kSoftClip,
    kHardClip,
    kLevel,
    kTrigIn,
    kTrigMode,
    kClock,
    kTempo,
    kPulse,
    kClockIn,
    kResetIn,
    kCv, // kCvSlots of kCvFields
    kPreset = kCv + 24,
    kNumParams
};
enum
{
    kCvIn,
    kCvTo,
    kCvDepth,
    kCvFields,
    kCvSlots = 8
};
static_assert (kPreset == kCv + kCvSlots * kCvFields, "all the slots");

const char* const kOffOn[] = {"Off", "On", nullptr};
const char* const kSlopeNames[] = {"6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct", nullptr};
// Where a CV goes, and what a volt of it adds at a Depth of 100 % (saved in presets: only ever append).
enum
{
    kToOff,
    kToHigh, // Freq, Q, Volume
    kToLow = kToHigh + 3,
    kToBothFreq = kToLow + 3,
    kToBothVolume,
    kToLfo, // the high-pass's LFO rate, Freq depth, Volume depth, then the low-pass's
    kNumTo = kToLfo + 6
};
const char* const kTo[] = {"Off", "HP Freq", "HP Q", "HP Volume", "LP Freq", "LP Q", "LP Volume", "Both Freq", "Both Volume", "HP LFO rate", "HP Freq depth", "HP Volume depth", "LP LFO rate", "LP Freq depth", "LP Volume depth", nullptr};
constexpr float kPerVolt[kNumTo] = {0.0f, 1.0f, 1.0f, 6.0f, 1.0f, 1.0f, 6.0f, 1.0f, 6.0f, 1.0f, 0.8f, 4.8f, 1.0f, 0.8f, 4.8f};

constexpr int kSteps = 1000, kFreqSteps = 1300; // the log controls (1300: 9 cents a step, and 100 and 600 Hz read as such)
double log2HzAt (int v) { return nt::log2d (nt::kFreqMin) + nt::kFreqOctaves * v / kFreqSteps; }
double log2QAt (int v) { return nt::log2d (nt::kQMin) + nt::kQOctaves * v / kSteps; }

#define P(n, lo, hi, d, u, s, e) {.name = n, .min = lo, .max = hi, .def = d, .unit = u, .scaling = s, .enumStrings = e},
#define BAND(b, freq, q, rate)                                                              \
    P (b " Freq", 0, kFreqSteps, freq, kNT_unitHasStrings, kNT_scalingNone, nullptr)  \
    P (b " Q", 0, kSteps, q, kNT_unitHasStrings, kNT_scalingNone, nullptr)            \
    P (b " Volume", -600, 120, 0, kNT_unitDb_minInf, kNT_scaling10, nullptr)          \
    P (b " Slope", 0, nt::kSlopes - 1, 3, kNT_unitEnum, kNT_scalingNone, kSlopeNames) \
    P (b " LFO", 0, 1, 0, kNT_unitEnum, kNT_scalingNone, kOffOn)                      \
    P (b " Sync", 0, 1, 0, kNT_unitEnum, kNT_scalingNone, kOffOn)                     \
    P (b " Division", 0, lfo::kNumDivs - 1, 8, kNT_unitEnum, kNT_scalingNone, lfo::kDivisions) \
    P (b " Rate", 0, 1000, rate, kNT_unitHasStrings, kNT_scalingNone, nullptr)        \
    P (b " Shape", 0, 6, 0, kNT_unitEnum, kNT_scalingNone, lfo::kShapes)              \
    P (b " Freq depth", -400, 400, 100, kNT_unitHasStrings, kNT_scalingNone, nullptr) \
    P (b " Q depth", -400, 400, 0, kNT_unitHasStrings, kNT_scalingNone, nullptr)      \
    P (b " Volume depth", -240, 240, 0, kNT_unitDb, kNT_scaling10, nullptr)           \
    P (b " Phase", 0, 360, 0, kNT_unitDegrees, kNT_scalingNone, nullptr)
#define CV_SLOT(n, bus, to)                                                 \
    NT_PARAMETER_CV_INPUT (n " input", 0, bus)                              \
    P (n " to", 0, kNumTo - 1, to, kNT_unitEnum, kNT_scalingNone, kTo)      \
    P (n " depth", -100, 100, 100, kNT_unitPercent, kNT_scalingNone, nullptr)

// What the Preset menu loads (its number is not saved, so the list can change). Routing, the CV inputs, the clock and the
// levels a patch is set up for are left alone.
const tapr::nt::Preset kPresets[] = {
    {"Default", {}},
    {"Steep and Wide", {{(int)kHP + kFreq, 1039}, {(int)kHP + kQ, 216}, {(int)kHP + kSlope, 5}, {(int)kLP + kFreq, 346}, {(int)kLP + kQ, 216}, {(int)kLP + kSlope, 5}}},
    {"Two Peaks", {{(int)kHP + kFreq, 736}, {(int)kHP + kQ, 700}, {(int)kLP + kFreq, 476}, {(int)kLP + kQ, 700}, {kOutput, -60}}},
    {"Notch", {{(int)kHP + kFreq, 650}, {(int)kHP + kQ, 216}, {(int)kHP + kSlope, 1}, {(int)kLP + kFreq, 650}, {(int)kLP + kQ, 216}, {(int)kLP + kSlope, 1}}},
    {"Notch Filled In", {{(int)kHP + kFreq, 650}, {(int)kHP + kQ, 216}, {(int)kHP + kSlope, 1}, {(int)kLP + kFreq, 650}, {(int)kLP + kQ, 216}, {(int)kLP + kSlope, 1}, {kInvert, 1}}},
    {"Low Pass Only", {{(int)kHP + kVolume, -600}, {(int)kLP + kFreq, 564}, {(int)kLP + kQ, 600}}},
    {"High Pass Only", {{(int)kHP + kQ, 600}, {(int)kLP + kVolume, -600}}},
    {"LFO: Both Sweep", {{(int)kHP + kLfo, 1}, {(int)kLP + kLfo, 1}}},
    {"LFO: Trade Places", {{(int)kHP + kLfo, 1}, {(int)kHP + kDepth, 0}, {(int)kHP + kVolumeDepth, 180}, {(int)kHP + kRate, 639}, {(int)kLP + kLfo, 1}, {(int)kLP + kDepth, 0}, {(int)kLP + kVolumeDepth, 180}, {(int)kLP + kPhase, 180}, {kLink, 1}, {kOutput, -60}}},
    {"LFO: In Time (clock)", {{(int)kHP + kLfo, 1}, {(int)kHP + kSync, 1}, {(int)kLP + kLfo, 1}, {(int)kLP + kSync, 1}, {(int)kLP + kDivision, 11}}},
    {"LFO: Zap (trigger)", {{(int)kHP + kLfo, 1}, {(int)kHP + kDepth, 300}, {(int)kHP + kRate, 688}, {(int)kLP + kLfo, 1}, {(int)kLP + kDepth, 300}, {(int)kLP + kQ, 600}, {(int)kLP + kRate, 688}, {kTrigMode, 2}}},
};
constexpr int kNumPresets = ARRAY_SIZE (kPresets);
constexpr bool presetCovers (int p) { return (p >= kHP && p < kLevel) || p == kTrigMode; }

const _NT_parameter kParameters[] = {
    NT_PARAMETER_AUDIO_INPUT ("Left input", 1, 1)
    NT_PARAMETER_AUDIO_INPUT ("Right input", 0, 2)
    NT_PARAMETER_AUDIO_OUTPUT_WITH_MODE ("Left output", 0, 13)
    NT_PARAMETER_AUDIO_OUTPUT_WITH_MODE ("Right output", 0, 14)
    NT_PARAMETER_AUDIO_OUTPUT_WITH_MODE ("HP left output", 0, 0)
    NT_PARAMETER_AUDIO_OUTPUT_WITH_MODE ("HP right output", 0, 0)
    NT_PARAMETER_AUDIO_OUTPUT_WITH_MODE ("LP left output", 0, 0)
    NT_PARAMETER_AUDIO_OUTPUT_WITH_MODE ("LP right output", 0, 0)
    BAND ("HP", 640, 369, 524) // 600 Hz, Q 1.3, 0.77 Hz; both 24 dB/oct, an octave up and down
    BAND ("LP", 303, 436, 530) // 100 Hz, Q 1.7, 0.81 Hz
    P ("LFO Link", 0, 1, 0, kNT_unitEnum, kNT_scalingNone, kOffOn)
    P ("HP Invert", 0, 1, 0, kNT_unitEnum, kNT_scalingNone, kOffOn)
    P ("Output", -240, 120, 0, kNT_unitDb, kNT_scaling10, nullptr)
    P ("Soft Clip", 0, 1, 1, kNT_unitEnum, kNT_scalingNone, kOffOn)
    P ("Hard Clip", 0, 1, 0, kNT_unitEnum, kNT_scalingNone, kOffOn)
    P ("0 dB level", 10, 100, 50, kNT_unitVolts, kNT_scaling10, nullptr)
    NT_PARAMETER_CV_INPUT ("Trigger input", 0, 3)
    P ("Trigger mode", 0, 2, 0, kNT_unitEnum, kNT_scalingNone, lfo::kTriggerModes)
    P ("Clock", 0, 2, 0, kNT_unitEnum, kNT_scalingNone, lfo::kClocks)
    P ("Tempo", 300, 3000, 1200, kNT_unitBPM, kNT_scaling10, nullptr)
    P ("Clock pulse", 0, 4, 1, kNT_unitEnum, kNT_scalingNone, lfo::kPulses)
    NT_PARAMETER_CV_INPUT ("Clock input", 0, 0)
    NT_PARAMETER_CV_INPUT ("Reset input", 0, 0)
    CV_SLOT ("CV 1", 5, 1)
    CV_SLOT ("CV 2", 6, 2)
    CV_SLOT ("CV 3", 7, 3)
    CV_SLOT ("CV 4", 8, 7)
    CV_SLOT ("CV 5", 9, 4)
    CV_SLOT ("CV 6", 10, 5)
    CV_SLOT ("CV 7", 11, 6)
    CV_SLOT ("CV 8", 12, 8)
    PRESET_PARAMETER (kNumPresets)
};
static_assert (ARRAY_SIZE (kParameters) == kNumParams, "one definition for each index");

#define LFO_ROWS(b) (int)b + kLfo, (int)b + kSync, (int)b + kDivision, (int)b + kRate, (int)b + kShape, (int)b + kDepth, (int)b + kQDepth, (int)b + kVolumeDepth, (int)b + kPhase
const uint8_t kPageHigh[] = {kHP + (int)kFreq, kHP + (int)kQ, kHP + (int)kVolume, kHP + (int)kSlope, kInvert};
const uint8_t kPageLow[] = {kLP + (int)kFreq, kLP + (int)kQ, kLP + (int)kVolume, kLP + (int)kSlope};
const uint8_t kPageHighLfo[] = {LFO_ROWS (kHP)};
const uint8_t kPageLowLfo[] = {LFO_ROWS (kLP), kLink};
const uint8_t kPageTrigger[] = {kTrigIn, kTrigMode};
const uint8_t kPageClock[] = {kClock, kTempo, kPulse, kClockIn, kResetIn};
const uint8_t kPageOutput[] = {kOutput, kSoftClip, kHardClip, kLevel};
#define CV_ROW(i) kCv + 3 * i, kCv + 3 * i + 1, kCv + 3 * i + 2
const uint8_t kPageCv[] = {CV_ROW (0), CV_ROW (1), CV_ROW (2), CV_ROW (3), CV_ROW (4), CV_ROW (5), CV_ROW (6), CV_ROW (7)};
const uint8_t kPageRouting[] = {kInL, kInR, kOutL, kOutLMode, kOutR, kOutRMode, kHighOutL, kHighOutLMode, kHighOutR, kHighOutRMode, kLowOutL, kLowOutLMode, kLowOutR, kLowOutRMode};
const uint8_t kPagePreset[] = {kPreset};
#define PAGE(n, p) {.name = n, .numParams = ARRAY_SIZE (p), .group = 0, .unused = {}, .params = p},
const _NT_parameterPage kPages[] = {PAGE ("Presets", kPagePreset) PAGE ("High pass", kPageHigh) PAGE ("HP LFO", kPageHighLfo) PAGE ("Low pass", kPageLow) PAGE ("LP LFO", kPageLowLfo) PAGE ("Output", kPageOutput) PAGE ("Trigger", kPageTrigger) PAGE ("Clock", kPageClock) PAGE ("CV", kPageCv) PAGE ("Routing", kPageRouting)};
const _NT_parameterPages kParameterPages = {.numPages = ARRAY_SIZE (kPages), .pages = kPages};

struct SplitrNt : _NT_algorithm
{
    explicit SplitrNt (nt::SplitrEngine* e) : engine (e) {}
    nt::SplitrEngine* engine; // in the fast (DTC) memory
    float level = 5.0f, invLevel = 0.2f; // volts at 0 dBFS
    nt::LfoInputs lfoInputs;
    uint8_t bank = 0;
    tapr::nt::PresetMenu presets;
};
using Plugin = SplitrNt; // (for the tests and the simulation)

// The pots' banks: press the left pot for the high-pass, the center one for the low-pass, the right one for the slopes
// and the output; press a filter's again for its LFO (its Division, or its Rate when Sync is off).
enum
{
    kBankHigh,
    kBankHighLfo,
    kBankLow,
    kBankLowLfo,
    kBankSlopes
};
int potParam (const SplitrNt& self, int i)
{
    if (self.bank == kBankSlopes)
        return i == 0 ? kHP + (int)kSlope : i == 1 ? kLP + (int)kSlope : (int)kOutput;
    const int b = self.bank < kBankLow ? kHP : kLP;
    if (self.bank == kBankHigh || self.bank == kBankLow)
        return b + (i == 0 ? kFreq : i == 1 ? kQ : kVolume);
    // (linked, the low-pass's rate is the high-pass's)
    const int lead = self.v[kLink] ? kHP : b;
    return i == 0 ? lead + (self.v[lead + kSync] ? kDivision : kRate) : b + (i == 1 ? kDepth : kVolumeDepth);
}
[[maybe_unused]] inline float levellerGain (const SplitrNt&) { return 1.0f; } // (the simulation asks: there is none)

_NT_DRAM_SECTION
void calculateRequirements (_NT_algorithmRequirements& req, const int32_t*)
{
    req.numParameters = kNumParams;
    req.sram = sizeof (SplitrNt);
    req.dram = 0;
    req.dtc = sizeof (nt::SplitrEngine);
    req.itc = 0;
}

_NT_DRAM_SECTION
_NT_algorithm* construct (const _NT_algorithmMemoryPtrs& ptrs, const _NT_algorithmRequirements&, const int32_t*)
{
    auto* engine = new (ptrs.dtc) nt::SplitrEngine ();
    engine->prepare (NT_globals.sampleRate);
    auto* self = new (ptrs.sram) SplitrNt (engine);
    self->parameters = kParameters;
    self->parameterPages = &kParameterPages;
    return self;
}

void parameterChanged (_NT_algorithm* base, int p)
{
    auto* self = (SplitrNt*)base;
    nt::SplitrEngine& e = *self->engine;
    const int v = self->v[p];
    if (p >= kHP && p < kLink)
    {
        nt::BandControls& c = e.c[p >= kLP];
        switch ((p - kHP) % kBandFields)
        {
            case kFreq: c.log2Hz = log2HzAt (v); break;
            case kQ: c.log2Q = log2QAt (v); break;
            case kVolume: c.volumeDb = v * 0.1f; break;
            case kSlope: c.slope = v; break;
            case kLfo: c.lfoOn = v != 0; break;
            case kSync: c.sync = v != 0; break;
            case kDivision: c.div = v; break;
            case kRate: c.rateHz = lfo::rateAt (v); break;
            case kShape: c.shape = v; break;
            case kDepth: c.octaves = v * 0.01f; break;
            case kQDepth: c.qDepth = v * 0.01f; break;
            case kVolumeDepth: c.dbDepth = v * 0.1f; break;
            case kPhase: c.phase = v / 360.0; break;
        }
        return;
    }
    switch (p)
    {
        case kLink: e.link = v != 0; break;
        case kTrigMode: e.triggerMode = v; break;
        case kClock:
        case kPulse:
            e.clock.pulses = self->v[kClock] != lfo::kFromTempo;
            e.clock.setPulsesPerBeat (self->v[kClock] == lfo::kFromMidi ? 24.0 : lfo::kPulsesPerBeat[self->v[kPulse]]);
            break;
        case kTempo: e.clock.bpm = v * 0.1; break;
        case kInvert: e.invertHigh = v != 0; break;
        case kOutput: e.outputDb = v * 0.1f; break;
        case kSoftClip: e.softClipOn = v != 0; break;
        case kHardClip: e.hardClipOn = v != 0; break;
        case kLevel:
            self->level = v * 0.1f;
            self->invLevel = 1.0f / self->level;
            break;
        case kPreset: self->presets.choose (v, kNumPresets); break;
        default: break;
    }
}

// the CV inputs over m samples from a: their mean, times the depth, to where each goes
inline void readCvs (SplitrNt& self, const float* const* cvs, int a, int m)
{
    float add[kNumTo] {};
    for (int s = 0; s < kCvSlots; ++s)
    {
        if (!cvs[s])
            continue;
        float sum = 0.0f;
        for (int i = 0; i < m; ++i)
            sum += cvs[s][a + i];
        const float volts = sum / (float)m;
        if (volts > -20.0f && volts < 20.0f) // (not a NaN)
            add[self.v[kCv + kCvFields * s + kCvTo]] += volts * 0.01f * self.v[kCv + kCvFields * s + kCvDepth];
    }
    for (int t = 0; t < kNumTo; ++t)
        add[t] *= kPerVolt[t];
    for (int b = 0; b < nt::kBands; ++b)
    {
        const float* x = add + kToHigh + 3 * b;
        const float* l = add + kToLfo + 3 * b;
        self.engine->mod[b] = {x[0] + add[kToBothFreq], x[1], x[2] + add[kToBothVolume], l[0], l[1], l[2]};
    }
}

void step (_NT_algorithm* base, float* busFrames, int numFramesBy4)
{
    auto* self = (SplitrNt*)base;
    nt::SplitrEngine& engine = *self->engine;
    constexpr int kChunk = nt::SplitrEngine::kChunk;
    if (engine.sampleRate () != (double)NT_globals.sampleRate)
        engine.prepare (NT_globals.sampleRate);
    self->presets.step (self, kParameters, kNumParams, kPreset, kPresets, presetCovers);

    const int n = numFramesBy4 * 4;
    auto bus = [&] (int p) -> float* { return self->v[p] > 0 ? busFrames + (self->v[p] - 1) * n : nullptr; };
    const float *inL = bus (kInL), *inR = bus (kInR);
    const float* cvs[kCvSlots];
    for (int s = 0; s < kCvSlots; ++s)
        cvs[s] = self->v[kCv + kCvFields * s + kCvTo] ? bus (kCv + kCvFields * s + kCvIn) : nullptr;
    const float *clock = self->v[kClock] == lfo::kFromInput ? bus (kClockIn) : nullptr, *reset = bus (kResetIn), *trig = bus (kTrigIn);
    const int channels = inR ? 2 : 1;

    for (int a = 0; a < n; a += kChunk)
    {
        const int m = std::min (kChunk, n - a);
        self->lfoInputs.read (engine, clock, reset, trig, a, m);
        readCvs (*self, cvs, a, m); // (before the outputs, which may share a bus, are written)
        float x[2][kChunk], bands[nt::kBands][2][kChunk];
        for (int i = 0; i < m; ++i)
            x[0][i] = inL[a + i] * self->invLevel;
        if (inR)
            for (int i = 0; i < m; ++i)
                x[1][i] = inR[a + i] * self->invLevel;
        const float* const ins[2] = {x[0], x[1]};
        engine.chunk (ins, channels, bands, m);
        for (int k = 0; k < channels; ++k)
            for (int which = 0; which < 3; ++which) // the sum, the high-pass, the low-pass
            {
                // (mono in: the same on the left and the right output)
                const int first = kOutL + 4 * which + 2 * k, last = channels == 1 ? first + 2 : first;
                if (self->v[first] <= 0 && self->v[last] <= 0)
                    continue;
                float y[kChunk];
                for (int i = 0; i < m; ++i)
                    y[i] = which == 0 ? bands[0][k][i] + bands[1][k][i] : bands[which - 1][k][i];
                engine.finish (y, m);
                for (int p = first; p <= last; p += 2)
                    if (float* o = bus (p))
                    {
                        const bool replace = self->v[p + 1] != 0;
                        for (int i = 0; i < m; ++i)
                            o[a + i] = (replace ? 0.0f : o[a + i]) + y[i] * self->level;
                    }
            }
    }
}

void midiRealtime (_NT_algorithm* base, uint8_t byte)
{
    auto* self = (SplitrNt*)base;
    if (self->v[kClock] == lfo::kFromMidi)
        self->engine->midi (byte);
}

_NT_DRAM_SECTION
int withUnit (char* buff, int len, const char* unit)
{
    while (*unit)
        buff[len++] = *unit++;
    buff[len] = 0;
    return len;
}

_NT_DRAM_SECTION
int parameterString (_NT_algorithm* base, int p, int v, char* buff)
{
    if (p == kPreset)
        return ((SplitrNt*)base)->presets.text (buff, v, kPresets, kNumPresets);
    if (p < kHP || p >= kLink)
        return 0;
    switch ((p - kHP) % kBandFields)
    {
        case kFreq:
        {
            const float hz = (float)nt::exp2d (log2HzAt (v));
            return hz < 999.5f ? withUnit (buff, NT_intToString (buff, (int)(hz + 0.5f)), " Hz") : withUnit (buff, NT_floatToString (buff, hz * 0.001f, 2), " kHz");
        }
        case kQ: return NT_floatToString (buff, (float)nt::exp2d (log2QAt (v)), 2);
        case kRate:
        {
            const float hz = (float)lfo::rateAt (v);
            return withUnit (buff, NT_floatToString (buff, hz, hz < 0.5f ? 3 : 2), " Hz");
        }
        case kDepth:
        case kQDepth: return withUnit (buff, NT_floatToString (buff, v * 0.01f, 2), " oct");
        default: return 0;
    }
}

// The display: each filter as modulated now (dim), their sum (bright), a dot on each at its frequency and volume, and
// what the pots do.
_NT_DRAM_SECTION
bool draw (_NT_algorithm* base)
{
    auto* self = (SplitrNt*)base;
    const nt::SplitrEngine& engine = *self->engine;
    constexpr int kTop = 14, kBottom = 54, kZero = 27, kWidth = 255, kStep = 5; // 20 Hz to 20 kHz; 2 dB a pixel
    auto yAt = [&] (double db) { return std::clamp (kZero - (int)(0.5 * db + (db < 0.0 ? -0.5 : 0.5)), kTop, kBottom); };
    auto yOf = [&] (nt::Complex h) { return yAt (3.01029995663981 * nt::log2d (std::max (h.re * h.re + h.im * h.im, 1e-12))); };

    const int lit = self->bank == kBankSlopes ? -1 : self->bank / 2;
    NT_drawShapeI (kNT_line, 0, kZero, kWidth, kZero, 2);
    int last[3] = {};
    for (int px = 0; px <= kWidth; px += kStep)
    {
        const double hz = nt::kFreqMin * nt::exp2d (nt::kFreqOctaves * px / kWidth);
        const nt::Complex h = engine.response (nt::kHigh, hz, false), l = engine.response (nt::kLow, hz, false);
        const int y[3] = {yOf (h), yOf (l), yOf ({h.re + l.re, h.im + l.im})};
        for (int i = 0; i < 3; ++i)
        {
            if (px > 0 && (y[i] < kBottom || last[i] < kBottom))
                NT_drawShapeI (kNT_line, px - kStep, last[i], px, y[i], i == 2 ? 15 : lit == i ? 7 : 4);
            last[i] = y[i];
        }
    }
    for (int b = 0; b < nt::kBands; ++b)
    {
        const int x = std::clamp ((int)(nt::log2d (engine.hzNow[b] / nt::kFreqMin) / nt::kFreqOctaves * kWidth), 1, kWidth - 1);
        const int y = std::clamp (yAt (engine.dbNow[b]), kTop + 1, kBottom - 1);
        NT_drawShapeI (b == lit ? kNT_rectangle : kNT_box, x - 1, y - 1, x + 1, y + 1, 15);
    }
    const int potX[3] = {43, 128, 213};
    for (int i = 0; i < 3; ++i)
        NT_drawText (potX[i], 63, kParameters[potParam (*self, i)].name, 15, kNT_textCentre, kNT_textTiny);
    return false;
}

_NT_DRAM_SECTION
uint32_t hasCustomUi (_NT_algorithm*)
{
    return kNT_potL | kNT_potC | kNT_potR | kNT_potButtonL | kNT_potButtonC | kNT_potButtonR;
}

_NT_DRAM_SECTION
void customUi (_NT_algorithm* base, const _NT_uiData& data)
{
    auto* self = (SplitrNt*)base;
    const uint32_t pressed = data.controls & ~data.lastButtons;
    if (pressed & (kNT_potButtonL | kNT_potButtonC | kNT_potButtonR))
    {
        self->bank = pressed & kNT_potButtonR   ? kBankSlopes
                     : pressed & kNT_potButtonL ? (self->bank == kBankHigh ? kBankHighLfo : kBankHigh)
                                                : (self->bank == kBankLow ? kBankLowLfo : kBankLow);
        NT_requestSetupUi (); // (the pots pick the new bank's values up softly)
        return;
    }
    const uint16_t moved[3] = {kNT_potL, kNT_potC, kNT_potR};
    for (int i = 0; i < 3; ++i)
        if (data.controls & moved[i])
        {
            const int p = potParam (*self, i);
            const _NT_parameter& d = kParameters[p];
            int v = d.min + (int)(data.pots[i] * (float)(d.max - d.min) + 0.5f);
            const int detent = (d.max - d.min) / 70;
            if (d.min < 0 && v >= -detent && v <= detent)
                v = 0; // (a small detent at 0)
            NT_setParameterFromUi (NT_algorithmIndex (self), p + NT_parameterOffset (), v);
        }
}

_NT_DRAM_SECTION
void setupUi (_NT_algorithm* base, _NT_float3& pots)
{
    auto* self = (SplitrNt*)base;
    for (int i = 0; i < 3; ++i)
    {
        const int p = potParam (*self, i);
        const _NT_parameter& d = kParameters[p];
        pots[i] = (float)(self->v[p] - d.min) / (float)(d.max - d.min);
    }
}

const _NT_factory kFactory = {
    .guid = NT_MULTICHAR ('B', 'f', 'S', 'p'),
    .name = "splitr",
    .description = "A high-pass and a low-pass side by side, each with an LFO",
    .numSpecifications = 0,
    .specifications = nullptr,
    .calculateStaticRequirements = nullptr,
    .initialise = nullptr,
    .calculateRequirements = calculateRequirements,
    .construct = construct,
    .parameterChanged = parameterChanged,
    .step = step,
    .draw = draw,
    .midiRealtime = midiRealtime,
    .midiMessage = nullptr,
    .tags = kNT_tagEffect | kNT_tagFilterEQ,
    .hasCustomUi = hasCustomUi,
    .customUi = customUi,
    .setupUi = setupUi,
    .serialise = nullptr,
    .deserialise = nullptr,
    .midiSysEx = nullptr,
    .parameterUiPrefix = nullptr,
    .parameterString = parameterString,
    .stringParameterBuffer = nullptr,
    .audioWorkerStackSize = 0,
    .serialiseParameters = nullptr,
    .deserialiseParameters = nullptr,
};

} // namespace

_NT_DRAM_SECTION
uintptr_t pluginEntry (_NT_selector selector, uint32_t data)
{
    switch (selector)
    {
        case kNT_selector_version: return kApiVersion;
        case kNT_selector_numFactories: return 1;
        case kNT_selector_factoryInfo: return data == 0 ? (uintptr_t)&kFactory : 0;
    }
    return 0;
}
