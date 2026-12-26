// sweepr as a disting NT plug-in (the C++ API of github.com/expertsleepersltd/distingNT_API). See README.md.
#include "SweeprEngine.h"

#include "tapr/nt/NtPresets.h"

#include <distingnt/api.h>

#include <new>

namespace {

namespace nt = sweepr::nt;
namespace bell = sweepr::bell;
constexpr int kBands = nt::kBands;
using nt::kDivisions, nt::kShapes, nt::kClocks, nt::kPulses, nt::kPulsesPerBeat, nt::kTriggerModes;
using nt::kFromTempo, nt::kFromInput, nt::kFromMidi, nt::rateAt;

// The firmware refuses a plug-in built for a newer API than its own: 13 is firmware 1.15 (as tapr's).
constexpr uintptr_t kApiVersion = kNT_apiVersion13;

enum BandField
{
    kFreq,
    kQ,
    kGain,
    kLfo,
    kSync,
    kDivision,
    kRate,
    kShape,
    kDepth,
    kGainDepth,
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
    kBandA,
    kBandB = kBandA + kBandFields,
    kLink = kBandB + kBandFields,
    kTapeOn,
    kDrive,
    kSpeed,
    kComp,
    kMix,
    kOutput,
    kSoftClip,
    kHardClip,
    kLevel,
    kClock,
    kTempo,
    kPulse,
    kClockIn,
    kResetIn,
    kCv, // kCvSlots of kCvFields
    kTrigIn = kCv + 24,
    kTrigMode,
    kPreset,
    kLfoSpeed,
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
static_assert (kTrigIn == kCv + kCvSlots * kCvFields, "all the slots");

const char* const kOffOn[] = {"Off", "On", nullptr};
// Where a CV goes, and what a volt of it adds at a Depth of 100 % (saved in presets: only ever append).
enum
{
    kToOff,
    kToBand, // then the bands' six each, in this order
    kToTape = kToBand + 12,
    kNumTo = kToTape + 5
};
const char* const kTo[] = {"Off", "A Freq", "A Q", "A Gain", "A LFO rate", "A Freq depth", "A Gain depth", "B Freq", "B Q", "B Gain", "B LFO rate", "B Freq depth", "B Gain depth", "Drive", "Speed", "Compression", "Mix", "Output", nullptr};
constexpr float kPerVolt[kNumTo] = {0.0f, 1.0f, 1.0f, 3.6f, 1.0f, 0.8f, 3.6f, 1.0f, 1.0f, 3.6f, 1.0f, 0.8f, 3.6f, 0.2f, 0.2f, 0.2f, 0.2f, 3.6f};

// the log controls: 0 .. 1000 over the desktop's ranges
constexpr int kSteps = 1000;
constexpr double kFreqOctaves = 9.07142857142857, kQOctaves = 6.02236781302845;
double log2HzAt (int v) { return nt::log2d (bell::kFreqMin) + kFreqOctaves * v / kSteps; }
double qAt (int v) { return bell::kQMin * nt::exp2d (kQOctaves * v / kSteps); }

#define P(n, lo, hi, d, u, s, e) {.name = n, .min = lo, .max = hi, .def = d, .unit = u, .scaling = s, .enumStrings = e},
#define BAND(b, freq, q, gain, rate)                                                                 \
    P (b " Freq", 0, kSteps, freq, kNT_unitHasStrings, kNT_scalingNone, nullptr)               \
    P (b " Q", 0, kSteps, q, kNT_unitHasStrings, kNT_scalingNone, nullptr)                     \
    P (b " Gain", -180, 180, gain, kNT_unitDb, kNT_scaling10, nullptr)                         \
    P (b " LFO", 0, 1, 1, kNT_unitEnum, kNT_scalingNone, kOffOn)                               \
    P (b " Sync", 0, 1, 0, kNT_unitEnum, kNT_scalingNone, kOffOn)                              \
    P (b " Division", 0, nt::kNumDivs - 1, 8, kNT_unitEnum, kNT_scalingNone, kDivisions)       \
    P (b " Rate", 0, kSteps, rate, kNT_unitHasStrings, kNT_scalingNone, nullptr)                \
    P (b " Shape", 0, 6, 0, kNT_unitEnum, kNT_scalingNone, kShapes)                            \
    P (b " Freq depth", -400, 400, 200, kNT_unitHasStrings, kNT_scalingNone, nullptr)          \
    P (b " Gain depth", -180, 180, 0, kNT_unitDb, kNT_scaling10, nullptr)                      \
    P (b " Phase", 0, 360, 0, kNT_unitDegrees, kNT_scalingNone, nullptr)

#define CV_SLOT(n, bus, to)                                                 \
    NT_PARAMETER_CV_INPUT (n " input", 0, bus)                              \
    P (n " to", 0, kNumTo - 1, to, kNT_unitEnum, kNT_scalingNone, kTo)      \
    P (n " depth", -100, 100, 100, kNT_unitPercent, kNT_scalingNone, nullptr)

// What the Preset menu loads (its number is not saved, so the list can change). Routing, the CV inputs, the clock and the
// levels a patch is set up for are left alone.
const tapr::nt::Preset kPresets[] = {
    {"Default", {}},
    {"Clean Sweep", {{(int)kBandA + kFreq, 413}, {(int)kBandA + kQ, 664}, {(int)kBandA + kGain, 120}, {(int)kBandA + kRate, 472}, {(int)kBandB + kGain, 0}, {(int)kBandB + kDepth, 0}, {kTapeOn, 0}}},
    {"Slow Wobble", {{(int)kBandA + kFreq, 208}, {(int)kBandA + kQ, 332}, {(int)kBandA + kGain, 130}, {(int)kBandA + kRate, 472}, {(int)kBandA + kShape, 1}, {(int)kBandA + kDepth, 150}, {(int)kBandB + kQ, 445}, {(int)kBandB + kGain, -150}, {(int)kBandB + kRate, 388}, {(int)kBandB + kShape, 1}, {(int)kBandB + kDepth, -100}, {kDrive, 600}}},
    {"Talking Mids", {{(int)kBandA + kFreq, 502}, {(int)kBandA + kQ, 552}, {(int)kBandA + kGain, 120}, {(int)kBandA + kRate, 722}, {(int)kBandA + kShape, 6}, {(int)kBandA + kDepth, 150}, {(int)kBandB + kFreq, 612}, {(int)kBandB + kQ, 595}, {(int)kBandB + kGain, -100}, {(int)kBandB + kDepth, 150}, {(int)kBandB + kPhase, 180}, {kLink, 1}, {kDrive, 500}}},
    {"Dark Tape", {{(int)kBandA + kFreq, 208}, {(int)kBandA + kQ, 332}, {(int)kBandA + kGain, 130}, {(int)kBandA + kRate, 388}, {(int)kBandA + kDepth, 50}, {(int)kBandB + kQ, 445}, {(int)kBandB + kGain, -150}, {(int)kBandB + kRate, 388}, {(int)kBandB + kDepth, 50}, {(int)kBandB + kPhase, 90}, {kDrive, 850}, {kSpeed, 250}, {kComp, 600}}},
    {"Gain Swells", {{(int)kBandA + kGain, 40}, {(int)kBandA + kGainDepth, 120}, {(int)kBandB + kGain, -60}, {(int)kBandB + kGainDepth, -90}}},
    {"Gain Only", {{(int)kBandA + kDepth, 0}, {(int)kBandA + kGain, 0}, {(int)kBandA + kGainDepth, 150}, {(int)kBandA + kRate, 639}, {(int)kBandB + kDepth, 0}, {(int)kBandB + kGain, 0}, {(int)kBandB + kGainDepth, 120}, {(int)kBandB + kRate, 639}, {(int)kBandB + kPhase, 180}, {kDrive, 600}}},
    {"B Against A", {{(int)kBandA + kGain, 130}, {(int)kBandA + kGainDepth, 60}, {(int)kBandA + kDepth, 100}, {(int)kBandA + kRate, 722}, {(int)kBandB + kGain, -150}, {(int)kBandB + kGainDepth, 60}, {(int)kBandB + kDepth, 100}, {(int)kBandB + kPhase, 180}, {kLink, 1}}},
    {"In Time (clock)", {{(int)kBandA + kSync, 1}, {(int)kBandB + kSync, 1}, {(int)kBandB + kDivision, 11}}},
    {"Still (CV only)", {{(int)kBandA + kLfo, 0}, {(int)kBandB + kLfo, 0}}},
    {"Random", {{(int)kBandA + kRate, 345}, {(int)kBandA + kShape, 6}, {(int)kBandA + kFreq, 350}, {(int)kBandA + kDepth, 300}, {(int)kBandB + kRate, 300}, {(int)kBandB + kShape, 6}, {(int)kBandB + kFreq, 480}, {(int)kBandB + kDepth, 300}, {(int)kBandB + kGainDepth, 60}}}, // (0.17 and 0.12 Hz)
    {"Zap (trigger)", {{(int)kBandA + kDepth, 400}, {(int)kBandA + kQ, 600}, {(int)kBandA + kRate, 688}, {(int)kBandB + kDepth, 400}, {(int)kBandB + kRate, 688}, {kTrigMode, 2}}},
    {"Zap Gain (trigger)", {{(int)kBandA + kGain, 0}, {(int)kBandA + kGainDepth, 180}, {(int)kBandA + kDepth, 400}, {(int)kBandA + kQ, 600}, {(int)kBandA + kRate, 722}, {(int)kBandB + kGain, 0}, {(int)kBandB + kGainDepth, -180}, {(int)kBandB + kRate, 722}, {kTrigMode, 2}}},
    {"Zap Up (trigger)", {{(int)kBandA + kFreq, 378}, {(int)kBandA + kDepth, -300}, {(int)kBandA + kRate, 688}, {(int)kBandB + kDepth, -200}, {(int)kBandB + kRate, 688}, {kTrigMode, 2}}},
    {"Resync (trigger)", {{(int)kBandA + kRate, 688}, {(int)kBandB + kRate, 688}, {kTrigMode, 1}}},
};
constexpr int kNumPresets = ARRAY_SIZE (kPresets);
constexpr bool presetCovers (int p) { return (p >= kBandA && p < kLevel) || p == kTrigMode || p == kLfoSpeed; }

const _NT_parameter kParameters[] = {
    NT_PARAMETER_AUDIO_INPUT ("Left input", 1, 1)
    NT_PARAMETER_AUDIO_INPUT ("Right input", 0, 2)
    NT_PARAMETER_AUDIO_OUTPUT_WITH_MODE ("Left output", 1, 13)
    NT_PARAMETER_AUDIO_OUTPUT_WITH_MODE ("Right output", 0, 14)
    BAND ("A", 232, 498, 180, 524) // 128 Hz, Q 2, +18 dB, 0.77 Hz
    BAND ("B", 378, 526, -180, 530) // 320 Hz, Q 2.25, -18 dB, 0.81 Hz
    P ("LFO Link", 0, 1, 0, kNT_unitEnum, kNT_scalingNone, kOffOn)
    P ("Tape", 0, 1, 1, kNT_unitEnum, kNT_scalingNone, kOffOn)
    P ("Drive", 0, 1000, 1000, kNT_unitPercent, kNT_scaling10, nullptr)
    P ("Speed", 0, 1000, 1000, kNT_unitPercent, kNT_scaling10, nullptr)
    P ("Compression", 0, 1000, 200, kNT_unitPercent, kNT_scaling10, nullptr)
    P ("Mix", 0, 1000, 1000, kNT_unitPercent, kNT_scaling10, nullptr)
    P ("Output", -240, 120, -44, kNT_unitDb, kNT_scaling10, nullptr)
    P ("Soft Clip", 0, 1, 1, kNT_unitEnum, kNT_scalingNone, kOffOn)
    P ("Hard Clip", 0, 1, 0, kNT_unitEnum, kNT_scalingNone, kOffOn)
    P ("0 dB level", 10, 100, 50, kNT_unitVolts, kNT_scaling10, nullptr)
    P ("Clock", 0, 2, 0, kNT_unitEnum, kNT_scalingNone, kClocks)
    P ("Tempo", 300, 3000, 1200, kNT_unitBPM, kNT_scaling10, nullptr)
    P ("Clock pulse", 0, 4, 1, kNT_unitEnum, kNT_scalingNone, kPulses)
    NT_PARAMETER_CV_INPUT ("Clock input", 0, 0)
    NT_PARAMETER_CV_INPUT ("Reset input", 0, 0)
    CV_SLOT ("CV 1", 5, 1)
    CV_SLOT ("CV 2", 6, 2)
    CV_SLOT ("CV 3", 7, 3)
    CV_SLOT ("CV 4", 8, 4)
    CV_SLOT ("CV 5", 9, 7)
    CV_SLOT ("CV 6", 10, 8)
    CV_SLOT ("CV 7", 11, 9)
    CV_SLOT ("CV 8", 12, 10)
    NT_PARAMETER_CV_INPUT ("Trigger input", 0, 3)
    P ("Trigger mode", 0, 2, 0, kNT_unitEnum, kNT_scalingNone, kTriggerModes)
    PRESET_PARAMETER (kNumPresets)
    P ("LFO speed", -400, 400, 0, kNT_unitHasStrings, kNT_scalingNone, nullptr) // (hundredths of an octave)
};
static_assert (ARRAY_SIZE (kParameters) == kNumParams, "one definition for each index");

#define BAND_PAGE(b) {(int)b + kFreq, (int)b + kQ, (int)b + kGain, (int)b + kLfo, (int)b + kSync, (int)b + kDivision, (int)b + kRate, (int)b + kShape, (int)b + kDepth, (int)b + kGainDepth, (int)b + kPhase}
const uint8_t kPageA[] = BAND_PAGE (kBandA);
const uint8_t kPageB[] = {(int)kBandB + kFreq, (int)kBandB + kQ, (int)kBandB + kGain, (int)kBandB + kLfo, (int)kBandB + kSync, (int)kBandB + kDivision, (int)kBandB + kRate, (int)kBandB + kShape, (int)kBandB + kDepth, (int)kBandB + kGainDepth, (int)kBandB + kPhase};
const uint8_t kPageBoth[] = {kLfoSpeed, kLink};
const uint8_t kPageTape[] = {kDrive, kSpeed, kComp, kTapeOn};
const uint8_t kPageOutput[] = {kMix, kOutput, kSoftClip, kHardClip, kLevel};
const uint8_t kPageClock[] = {kClock, kTempo, kPulse, kClockIn, kResetIn};
const uint8_t kPageTrigger[] = {kTrigIn, kTrigMode};
#define CV_ROW(i) kCv + 3 * i, kCv + 3 * i + 1, kCv + 3 * i + 2
const uint8_t kPageCv[] = {CV_ROW (0), CV_ROW (1), CV_ROW (2), CV_ROW (3), CV_ROW (4), CV_ROW (5), CV_ROW (6), CV_ROW (7)};
const uint8_t kPageRouting[] = {kInL, kInR, kOutL, kOutLMode, kOutR, kOutRMode};
const uint8_t kPagePreset[] = {kPreset};
#define PAGE(n, g, p) {.name = n, .numParams = ARRAY_SIZE (p), .group = g, .unused = {}, .params = p},
const _NT_parameterPage kPages[] = {PAGE ("Presets", 0, kPagePreset) PAGE ("Band A", 0, kPageA) PAGE ("Band B", 0, kPageB) PAGE ("Both LFOs", 0, kPageBoth) PAGE ("Tape", 0, kPageTape) PAGE ("Output", 0, kPageOutput) PAGE ("Trigger", 0, kPageTrigger) PAGE ("Clock", 0, kPageClock) PAGE ("CV", 0, kPageCv)
                                        PAGE ("Routing", 0, kPageRouting)};
const _NT_parameterPages kParameterPages = {.numPages = ARRAY_SIZE (kPages), .pages = kPages};

struct SweeprNt : _NT_algorithm
{
    explicit SweeprNt (nt::SweeprEngine* e) : engine (e) {}
    nt::SweeprEngine* engine; // in the fast (DTC) memory
    float level = 5.0f, invLevel = 0.2f; // volts at 0 dBFS
    nt::LfoInputs lfoInputs;
    uint8_t bank = 5; // kBankMain
    tapr::nt::PresetMenu presets;
};
using Plugin = SweeprNt; // (for the tests and the simulation)

// The pots' banks. It opens with both bands' frequencies and the speed of both LFOs. Press the left pot for band A, the
// center one for band B, a band's again for its LFO, the right one for the first bank, and again for the tape. A band's LFO bank has its Division, or its Rate when Sync is off.
enum
{
    kBankA,
    kBankALfo,
    kBankB,
    kBankBLfo,
    kBankTape,
    kBankMain
};
int potParam (const SweeprNt& self, int i)
{
    static const uint8_t tape[3] = {kDrive, kSpeed, kComp}, both[3] = {(int)kBandA + kFreq, kLfoSpeed, (int)kBandB + kFreq};
    if (self.bank == kBankMain)
        return both[i];
    if (self.bank == kBankTape)
        return tape[i];
    const int b = self.bank < kBankB ? kBandA : kBandB;
    if (self.bank == kBankA || self.bank == kBankB)
        return b + (i == 0 ? kFreq : i == 1 ? kQ : kGain);
    // (linked, B's rate is A's)
    const int lead = self.v[kLink] ? kBandA : b;
    return i == 0 ? lead + (self.v[lead + kSync] ? kDivision : kRate) : b + (i == 1 ? kDepth : kGainDepth);
}
inline float levellerGain (const SweeprNt& self) { return self.engine->tape.levelNow; }

_NT_DRAM_SECTION
void calculateRequirements (_NT_algorithmRequirements& req, const int32_t*)
{
    req.numParameters = kNumParams;
    req.sram = sizeof (SweeprNt);
    req.dram = 0;
    req.dtc = sizeof (nt::SweeprEngine);
    req.itc = 0;
}

_NT_DRAM_SECTION
_NT_algorithm* construct (const _NT_algorithmMemoryPtrs& ptrs, const _NT_algorithmRequirements&, const int32_t*)
{
    auto* engine = new (ptrs.dtc) nt::SweeprEngine ();
    engine->prepare (NT_globals.sampleRate);
    auto* self = new (ptrs.sram) SweeprNt (engine);
    self->parameters = kParameters;
    self->parameterPages = &kParameterPages;
    return self;
}

void parameterChanged (_NT_algorithm* base, int p)
{
    auto* self = (SweeprNt*)base;
    nt::SweeprEngine& e = *self->engine;
    auto& t = e.tape.c;
    const int v = self->v[p];
    if (p >= kBandA && p < kLink)
    {
        nt::BandControls& c = e.c[p >= kBandB];
        switch ((p - kBandA) % kBandFields)
        {
            case kFreq: c.log2Hz = log2HzAt (v); break;
            case kQ: c.log2Q = nt::log2PoleQ ((double)v / kSteps); break;
            case kGain: c.gainDb = v * 0.1f; break;
            case kLfo: c.lfoOn = v != 0; break;
            case kSync: c.sync = v != 0; break;
            case kDivision: c.div = v; break;
            case kRate: c.rateHz = rateAt (v); break;
            case kShape: c.shape = v; break;
            case kDepth: c.octaves = v * 0.01f; break;
            case kGainDepth: c.gainDepth = v * 0.1f; break;
            case kPhase: c.phase = v / 360.0; break;
        }
        return;
    }
    switch (p)
    {
        case kLink: e.link = v != 0; break;
        case kTapeOn: t.tapeOn = v != 0; break;
        case kDrive: t.drive = v * 0.001f; break;
        case kSpeed: t.speed = v * 0.001f; break;
        case kComp: t.comp = v * 0.001f; break;
        case kMix: t.mix = v * 0.001f; break;
        case kOutput: t.outputDb = v * 0.1f; break;
        case kSoftClip: t.softClip = v != 0; break;
        case kHardClip: t.hardClip = v != 0; break;
        case kLevel:
            self->level = v * 0.1f;
            self->invLevel = 1.0f / self->level;
            break;
        case kClock:
        case kPulse:
            e.clock.pulses = self->v[kClock] != kFromTempo;
            e.clock.setPulsesPerBeat (self->v[kClock] == kFromMidi ? 24.0 : kPulsesPerBeat[self->v[kPulse]]);
            break;
        case kTempo: e.clock.bpm = v * 0.1; break;
        case kTrigMode: e.triggerMode = v; break;
        case kLfoSpeed: e.setSpeed (v * 0.01); break;
        case kPreset: self->presets.choose (v, kNumPresets); break;
        default: break;
    }
}

// the CV inputs over m samples from a: their mean, times the depth, to where each goes
inline void readCvs (SweeprNt& self, const float* const* cvs, int a, int m)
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
    for (int b = 0; b < kBands; ++b)
    {
        const float* x = add + kToBand + 6 * b;
        self.engine->mod[b] = {x[0], x[1], x[2], x[3], x[4], x[5]};
    }
    const float* x = add + kToTape;
    auto& t = self.engine->tape.c;
    t.drive = std::clamp (self.v[kDrive] * 0.001f + x[0], 0.0f, 1.0f);
    t.speed = std::clamp (self.v[kSpeed] * 0.001f + x[1], 0.0f, 1.0f);
    t.comp = std::clamp (self.v[kComp] * 0.001f + x[2], 0.0f, 1.0f);
    t.mix = std::clamp (self.v[kMix] * 0.001f + x[3], 0.0f, 1.0f);
    t.outputDb = std::clamp (self.v[kOutput] * 0.1f + x[4], -24.0f, 12.0f);
}

void step (_NT_algorithm* base, float* busFrames, int numFramesBy4)
{
    auto* self = (SweeprNt*)base;
    nt::SweeprEngine& engine = *self->engine;
    if (engine.sampleRate () != (double)NT_globals.sampleRate)
        engine.prepare (NT_globals.sampleRate);
    self->presets.step (self, kParameters, kNumParams, kPreset, kPresets, presetCovers);

    const int n = numFramesBy4 * 4;
    auto bus = [&] (int p) -> float* { return self->v[p] > 0 ? busFrames + (self->v[p] - 1) * n : nullptr; };
    const float *inL = bus (kInL), *inR = bus (kInR);
    const float *clock = self->v[kClock] == kFromInput ? bus (kClockIn) : nullptr, *reset = bus (kResetIn), *trig = bus (kTrigIn);
    const float* cvs[kCvSlots];
    for (int s = 0; s < kCvSlots; ++s)
        cvs[s] = self->v[kCv + kCvFields * s + kCvTo] ? bus (kCv + kCvFields * s + kCvIn) : nullptr;
    float* const outs[2] = {bus (kOutL), bus (kOutR)};
    const bool replace[2] = {self->v[kOutLMode] != 0, self->v[kOutRMode] != 0};

    for (int a = 0; a < n; a += nt::SweeprEngine::kChunk)
    {
        const int m = std::min (nt::SweeprEngine::kChunk, n - a);
        self->lfoInputs.read (engine, clock, reset, trig, a, m);
        readCvs (*self, cvs, a, m); // (before the outputs, which may share a bus, are written)
        float x[2][nt::SweeprEngine::kChunk];
        for (int i = 0; i < m; ++i)
            x[0][i] = inL[a + i] * self->invLevel;
        if (inR)
            for (int i = 0; i < m; ++i)
                x[1][i] = inR[a + i] * self->invLevel;
        engine.chunk (x[0], inR ? x[1] : nullptr, x[0], x[1], m);
        for (int k = 0; k < 2; ++k)
        {
            if (!outs[k])
                continue;
            const float* y = x[inR ? k : 0]; // mono in: the same on both outputs
            float* o = outs[k] + a;
            if (replace[k])
                for (int i = 0; i < m; ++i)
                    o[i] = y[i] * self->level;
            else
                for (int i = 0; i < m; ++i)
                    o[i] += y[i] * self->level;
        }
    }
}

void midiRealtime (_NT_algorithm* base, uint8_t byte)
{
    auto* self = (SweeprNt*)base;
    if (self->v[kClock] == kFromMidi)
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
        return ((SweeprNt*)base)->presets.text (buff, v, kPresets, kNumPresets);
    if (p == kLfoSpeed)
    {
        const float x = (float)nt::exp2d (v * 0.01);
        buff[0] = 'x';
        return 1 + NT_floatToString (buff + 1, x, x < 9.995f ? 2 : 1);
    }
    if (p < kBandA || p >= kLink)
        return 0;
    switch ((p - kBandA) % kBandFields)
    {
        case kFreq:
        {
            const float hz = (float)nt::exp2d (log2HzAt (v));
            return hz < 999.5f ? withUnit (buff, NT_intToString (buff, (int)(hz + 0.5f)), " Hz") : withUnit (buff, NT_floatToString (buff, hz * 0.001f, 2), " kHz");
        }
        case kQ: return NT_floatToString (buff, (float)qAt (v), 2);
        case kRate:
        {
            const float hz = (float)rateAt (v);
            return withUnit (buff, NT_floatToString (buff, hz, hz < 0.5f ? 3 : 2), " Hz");
        }
        case kDepth: return withUnit (buff, NT_floatToString (buff, v * 0.01f, 2), " oct");
        default: return 0;
    }
}

// The display: the two bells' curve as swept now over the curve at the settings, a dot on each band where it is
// now, the leveller's gain at the right, and what the pots do.
_NT_DRAM_SECTION
bool draw (_NT_algorithm* base)
{
    auto* self = (SweeprNt*)base;
    nt::SweeprEngine& engine = *self->engine;
    const double sr = engine.sampleRate ();
    constexpr int kTop = 16, kBottom = 54, kMiddle = 35, kWidth = 236, kStep = 4; // 20 Hz to 20 kHz; 1 dB a pixel
    constexpr double kOctaves = 9.96578428466209;
    auto yAt = [&] (double db) { return std::clamp (kMiddle - (int)(db + (db < 0.0 ? -0.5 : 0.5)), kTop, kBottom); };

    nt::Bell still[kBands], now[kBands];
    for (int b = 0; b < kBands; ++b)
    {
        const auto& c = engine.c[b];
        now[b] = engine.now[b];
        still[b] = nt::bellFor (std::clamp (nt::exp2d (c.log2Hz), 10.0, 0.45 * sr), nt::exp2d (c.log2Q), c.gainDb, 0.01, sr);
    }
    NT_drawShapeI (kNT_line, 0, kMiddle, kWidth, kMiddle, 2);
    int last[2] = {kMiddle, kMiddle};
    for (int px = 0; px <= kWidth; px += kStep)
    {
        const double t = nt::tand (nt::kPi * std::min (20.0 * nt::exp2d (kOctaves * px / kWidth), 0.49 * sr) / sr);
        for (int which = 0; which < 2; ++which) // the settings', then the swept one over it
        {
            double power = 1.0;
            for (const auto& b : which ? now : still)
            {
                const double s = t / b.g, s2 = s * s, d = (1.0 - s2) * (1.0 - s2);
                power *= (d + b.zeroDamp * b.zeroDamp * s2) / (d + b.poleDamp * b.poleDamp * s2);
            }
            const int y = yAt (3.01029995663981 * nt::log2d (std::max (power, 1e-12)));
            if (px > 0)
                NT_drawShapeI (kNT_line, px - kStep, last[which], px, y, which ? 15 : 4);
            last[which] = y;
        }
    }
    const int lit = self->bank >= kBankTape ? -1 : self->bank / 2;
    for (int b = 0; b < kBands; ++b)
    {
        const int x = std::clamp ((int)(nt::log2d (engine.hzNow[b] / 20.0) / kOctaves * kWidth), 1, kWidth - 1), y = std::clamp (yAt (engine.dbNow[b]), kTop + 1, kBottom - 1);
        NT_drawShapeI (b == lit ? kNT_rectangle : kNT_box, x - 1, y - 1, x + 1, y + 1, 15);
    }

    // the leveller's gain, down from the top: 2 dB a pixel
    const double down = engine.tape.c.tapeOn ? -3.01029995663981 * nt::log2d (std::max (engine.tape.levelNow, 1e-6f)) : 0.0;
    NT_drawShapeI (kNT_box, 245, kTop, 251, kBottom, 4);
    const int bar = std::clamp ((int)(down + 0.5), 0, kBottom - kTop);
    if (bar > 0)
        NT_drawShapeI (kNT_rectangle, 245, kTop, 251, kTop + bar, 12);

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
    auto* self = (SweeprNt*)base;
    const uint32_t pressed = data.controls & ~data.lastButtons;
    if (pressed & (kNT_potButtonL | kNT_potButtonC | kNT_potButtonR))
    {
        self->bank = pressed & kNT_potButtonR   ? (self->bank == kBankMain ? kBankTape : kBankMain)
                     : pressed & kNT_potButtonL ? (self->bank == kBankA ? kBankALfo : kBankA)
                                                : (self->bank == kBankB ? kBankBLfo : kBankB);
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
    auto* self = (SweeprNt*)base;
    for (int i = 0; i < 3; ++i)
    {
        const int p = potParam (*self, i);
        const _NT_parameter& d = kParameters[p];
        pots[i] = (float)(self->v[p] - d.min) / (float)(d.max - d.min);
    }
}

const _NT_factory kFactory = {
    .guid = NT_MULTICHAR ('B', 'f', 'S', 'w'),
    .name = "sweepr",
    .description = "Two EQ bands swept by LFOs, into tape",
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
