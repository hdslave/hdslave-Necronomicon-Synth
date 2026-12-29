// Necronomicon's cost: renders a pattern through the CLAP entry for SECONDS at 48 kHz in 128-frame blocks, as Melodee
// plays it, and prints the time a block takes here. tools/bench.sh runs it under callgrind for instruction counts
// (exact and repeatable, unlike timings on a computer that is not the MPC).
//   bench [worst|typical|stopped] [SECONDS]
// SP-16 also accepts even and accented (5 Underpass with straight timing)
// and swung (the same accented patch with its saved timing).
// Built as the SP-16 edition (`make build/sp16/bench`) it plays at 44.1 kHz in 64-frame blocks, each process call
// between bench_begin and bench_end, where tools/bench-sp16.sh counts its guest instructions under qemu-arm.
#include "../src/necronomicon.cpp"

#ifdef NECRONOMICON_BENCH_MARKERS
extern "C" __attribute__ ((noinline)) void bench_begin() { asm volatile (""); }
extern "C" __attribute__ ((noinline)) void bench_end() { asm volatile (""); }
#else
inline void bench_begin() {}
inline void bench_end() {}
#endif

#include <chrono>
#include <string>
#include <vector>

int main (int argc, char** argv)
{
    const std::string mode = argc > 1 ? argv[1] : "worst";
    const double seconds = argc > 2 ? std::atof (argv[2]) : 10.0;
#ifdef NECRONOMICON_SP16
    constexpr double rate = 44100.0;
    constexpr uint32_t block = 64;
#else
    constexpr double rate = 48000.0;
    constexpr uint32_t block = 128;
#endif

    static const clap_host host { CLAP_VERSION, nullptr, "bench", "", "", "1", [] (const clap_host*, const char*) -> const void* { return nullptr; },
                                  [] (const clap_host*) {}, [] (const clap_host*) {}, [] (const clap_host*) {} };
    clap_entry.init ("");
    const auto* factory = static_cast<const clap_plugin_factory*> (clap_entry.get_factory (CLAP_PLUGIN_FACTORY_ID));
    const clap_plugin* plugin = factory->create_plugin (factory, &host, "com.hdslave.necronomicon");
    plugin->init (plugin);
    plugin->activate (plugin, rate, 1, block);
    plugin->start_processing (plugin);

    // The patch: worst keeps every part busy all the time (all six oscillators sounding, the pulse width swept, the
    // VCO high so edges are many, the sequencers moving the subs, the VCA held open); typical is the default
    // patch's pattern with a shorter decay; stopped renders with the transport stopped and nothing sounding.
    std::vector<std::pair<uint32_t, double>> values;
    using namespace necronomicon::ParamId;
    if (mode == "worst")
        values = { { vco1Wave, 1 }, { vco2Wave, 0 }, { vco1Sub2Level, 0.6 }, { vco2Sub1Level, 0.5 }, { seq1Sub1, 1 }, { seq2Sub2, 1 },
                   { rhythm3Seq1, 1 }, { rhythm4Seq2, 1 }, { resonance, 0.8 }, { egMode, 2 }, { vco1Freq, 0.9 } };
    else if (mode == "typical")
        values = { { vcaDecay, 0.35 }, { resonance, 0.3 } };

#ifdef NECRONOMICON_SP16
    if (mode == "even" || mode == "accented" || mode == "swung")
    {
        if (! necronomicon::presetFromLocation (plugin, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "5-underpass"))
            return 1;
        if (mode != "swung") values = { { swing, 0.5 }, { humanize, 0.0 } };
        if (mode == "even") values.emplace_back (accentDepth, 0.0);
    }
#endif

    struct Events
    {
        std::vector<clap_event_param_value> list;
        clap_input_events in { this, [] (const clap_input_events* e) { return (uint32_t) static_cast<const Events*> (e->ctx)->list.size(); },
                               [] (const clap_input_events* e, uint32_t i) { return &static_cast<const Events*> (e->ctx)->list[i].header; } };
    } first, none;
    for (auto& [id, v] : values)
    {
        clap_event_param_value e {};
        e.header = { sizeof (e), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        e.param_id = id;
        e.note_id = e.port_index = e.channel = e.key = -1;
        e.value = v;
        first.list.push_back (e);
    }
    clap_output_events out { nullptr, [] (const clap_output_events*, const clap_event_header*) { return true; } };

    std::vector<float> left (block), right (block);
    float* outs[2] = { left.data(), right.data() };
    clap_audio_buffer buffer {};
    buffer.data32 = outs;
    buffer.channel_count = 2;
    const uint64_t blocks = (uint64_t) (seconds * rate / block);
    double sum = 0.0;
    const auto t0 = std::chrono::steady_clock::now();
    for (uint64_t b = 0; b < blocks; ++b)
    {
        clap_event_transport t {};
        t.header = { sizeof (t), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0 };
        t.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | (mode != "stopped" ? CLAP_TRANSPORT_IS_PLAYING : 0);
        t.tempo = 120.0;
        t.song_pos_beats = (clap_beattime) std::llround ((double) (b * block) * 2.0 / rate * (double) CLAP_BEATTIME_FACTOR);
        clap_process p {};
        p.frames_count = block;
        p.transport = &t;
        p.audio_outputs = &buffer;
        p.audio_outputs_count = 1;
        p.in_events = b == 0 ? &first.in : &none.in;
        p.out_events = &out;
        bench_begin();
        plugin->process (plugin, &p);
        bench_end();
        sum += left[0];
    }
    const double us = std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - t0).count();
    std::printf ("%s: %llu blocks, %.2f us a block here (checksum %.6f)\n", mode.c_str(), (unsigned long long) blocks, us / blocks, sum);
    plugin->stop_processing (plugin);
    plugin->deactivate (plugin);
    plugin->destroy (plugin);
    clap_entry.deinit();
    return 0;
}
