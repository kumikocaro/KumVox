#include "FactoryPresets.h"

#include "PresetManager.h"
#include "../Graph/GridModel.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace kumvox::factorypresets
{
namespace
{
    using Values = std::vector<std::pair<const char*, float>>;

    struct Block
    {
        BlockType type;
        const char* name;
        bool on;
        Values params;
        std::string file;   // a model file name, or a factory cabinet path
    };

    /** Scene B: what changes for a solo. A parameter of "on" switches the block (value 0 / 1). */
    struct Change { const char* block; const char* param; float value; };

    struct Preset
    {
        const char* category;
        const char* name;
        const char* comment;
        Values tune;   // globals, without their "tune_"
        std::vector<Block> blocks;
        std::vector<Change> chorus;   // scene B
    };

    Block make (BlockType type, const char* name, Values params, bool on = true) { return { type, name, on, std::move (params), {} }; }

    // The front of nearly every chain.
    Block deEss (float thresholdDb = -32.0f)  { return make (BlockType::DeEsser, "De-esser", { { "threshold", thresholdDb } }); }
    Block comp (float thresholdDb, float ratio, float makeupDb, float attackMs = 8.0f)
    {
        return make (BlockType::Compressor, "Comp", { { "threshold", thresholdDb }, { "ratio", ratio }, { "makeup", makeupDb }, { "attack", attackMs } });
    }
    Block air (float amount, float presenceDb = 0.0f, float body = 0.0f, float lowCut = 90.0f)
    {
        return make (BlockType::Exciter, "Aire", { { "air", amount }, { "presence", presenceDb }, { "body", body }, { "lowcut", lowCut } });
    }
    // Character.
    Block speaker (float model, float amount, float tone, float squash, float noise, float room, float mix = 100.0f, bool on = true)
    {
        return make (BlockType::Speaker, "Parlante", { { "model", model }, { "drive", amount }, { "tone", tone }, { "squash", squash },
                                                       { "noise", noise }, { "room", room }, { "mix", mix } }, on);
    }
    Block drive (float mode, float amount, float tone, float mix = 100.0f, bool on = true)
    {
        return make (BlockType::VoiceDrive, "Saturador", { { "mode", mode }, { "drive", amount }, { "tone", tone }, { "mix", mix } }, on);
    }
    Block cassette (float wow, float flutter, float sat, float age, float hiss, float dropouts = 0.0f, bool on = true)
    {
        return make (BlockType::Cassette, "Casete", { { "wow", wow }, { "flutter", flutter }, { "sat", sat }, { "age", age },
                                                      { "hiss", hiss }, { "dropouts", dropouts } }, on);
    }
    Block crush (float mix, bool on = true)   { return make (BlockType::Bitcrusher, "Crush", { { "mix", mix } }, on); }
    // More voices. Intervals: 0 -8va, 4 -3ra, 5 unison, 6 +3ra, 8 +5ta, 10 +8va.
    Block harmony (float i1, float l1, float i2, float l2, float i3, float l3, float robot, float humanize, float formant = 0.0f, bool on = true)
    {
        return make (BlockType::Harmony, "Armonia", { { "int1", i1 }, { "lev1", l1 }, { "int2", i2 }, { "lev2", l2 }, { "int3", i3 }, { "lev3", l3 },
                                                      { "robot", robot }, { "humanize", humanize }, { "formant", formant } }, on);
    }
    Block doubler (float cents, float ms, float levelDb, bool on = true)
    {
        return make (BlockType::Doubler, "Doblador", { { "cents", cents }, { "time", ms }, { "level", levelDb } }, on);
    }
    Block vocoder (float carrier, float source, float mix, float octave = 0.0f, float formant = 0.0f, bool on = true)
    {
        return make (BlockType::Vocoder, "Vocoder", { { "carrier", carrier }, { "source", source }, { "mix", mix }, { "octave", octave }, { "formant", formant } }, on);
    }
    Block alien (float mode, bool follow, float value, float mix, bool on = true)
    {
        return make (BlockType::Alien, "Alien", { { "mode", mode }, { "follow", follow ? 1.0f : 0.0f }, { follow ? "ratio" : "frequency", value }, { "mix", mix } }, on);
    }
    Block glitch (float mode, float probability, float step, float repeats, bool on = true)
    {
        return make (BlockType::Glitch, "Glitch", { { "mode", mode }, { "prob", probability }, { "step", step }, { "repeats", repeats } }, on);
    }
    // Movement and space.
    Block chorus (float rate, float mix, bool on = true)   { return make (BlockType::Chorus, "Chorus", { { "rate", rate }, { "mix", mix } }, on); }
    Block phaser (float rate, float mix, bool on = true)   { return make (BlockType::Phaser, "Phaser", { { "rate", rate }, { "mix", mix } }, on); }
    Block flanger (float rate, float mix, bool on = true)  { return make (BlockType::Flanger, "Flanger", { { "rate", rate }, { "mix", mix } }, on); }
    Block tape (float ms, float feedback, float mix, bool on = true)
    {
        return make (BlockType::TapeDelay, "Delay", { { "time", ms }, { "feedback", feedback }, { "mix", mix } }, on);
    }
    Block digital (float ms, float feedback, float mix, bool on = true)
    {
        return make (BlockType::DigitalDelay, "Delay", { { "time", ms }, { "feedback", feedback }, { "mix", mix } }, on);
    }
    Block reverse (float ms, float feedback, float mix, bool on = true)
    {
        return make (BlockType::ReverseDelay, "Reversa", { { "time", ms }, { "feedback", feedback }, { "mix", mix } }, on);
    }
    Block plate (float decay, float mix)      { return make (BlockType::PlateReverb, "Reverb", { { "decay", decay }, { "mix", mix } }); }
    Block spring (float decay, float mix)     { return make (BlockType::SpringReverb, "Reverb", { { "decay", decay }, { "mix", mix } }); }
    Block hall (float decay, float mix)       { return make (BlockType::HallReverb, "Reverb", { { "decay", decay }, { "mix", mix } }); }
    Block cloud (float decay, float mix)      { return make (BlockType::CloudReverb, "Reverb", { { "decay", decay }, { "mix", mix } }); }
    Block shimmer (float decay, float mix)    { return make (BlockType::ShimmerReverb, "Reverb", { { "decay", decay }, { "mix", mix } }); }

    // How hard the autotune grabs.
    const Values kOff     { { "on", 0.0f } };
    const Values kNatural { { "retune", 70.0f }, { "humanize", 50.0f }, { "flex", 25.0f }, { "nerve", 20.0f } };
    const Values kModern  { { "retune", 18.0f }, { "humanize", 15.0f }, { "nerve", 30.0f } };
    const Values kHard    { { "retune", 0.0f }, { "nerve", 35.0f } };
    Values hard (Values more)
    {
        Values v { { "retune", 0.0f }, { "nerve", 35.0f } };
        for (const auto& m : more)
        {
            const auto it = std::find_if (v.begin(), v.end(), [&] (const auto& old) { return std::string_view (old.first) == m.first; });
            if (it != v.end()) *it = m; else v.push_back (m);
        }
        return v;
    }

    const std::vector<Preset>& presets()
    {
        static const std::vector<Preset> list {
            // Trazos: rock de garage, la voz por un ampli chico, poca reverb y mucha actitud.
            { "Trazos", "Ampli de Ensayo", "La voz por un ampli chico y roto, al frente y casi seca. El autotune va apagado.", kOff,
              { deEss(), comp (-28.0f, 5.0f, 6.0f, 3.0f), speaker (0.0f, 62.0f, 46.0f, 55.0f, 8.0f, 14.0f), doubler (7.0f, 22.0f, -9.0f, false), tape (95.0f, 8.0f, 14.0f), spring (25.0f, 8.0f) },
              { { "Doblador", "on", 1.0f }, { "Parlante", "drive", 72.0f } } },
            { "Trazos", "Telefono de Madrugada", "Banda de telefono, aplastada y cerca.", kOff,
              { comp (-30.0f, 6.0f, 7.0f, 2.0f), speaker (1.0f, 55.0f, 42.0f, 65.0f, 18.0f, 6.0f), drive (2.0f, 30.0f, 55.0f, 60.0f), tape (120.0f, 12.0f, 12.0f), plate (20.0f, 6.0f) },
              { { "Parlante", "mix", 70.0f } } },
            { "Trazos", "Cuarto Prendido", "Mas valvula y mas cuerpo, con un slap corto.", { { "retune", 90.0f }, { "humanize", 60.0f }, { "flex", 40.0f } },
              { deEss(), comp (-26.0f, 4.0f, 6.0f, 4.0f), drive (1.0f, 52.0f, 48.0f, 85.0f), speaker (0.0f, 35.0f, 55.0f, 35.0f, 4.0f, 20.0f, 65.0f), tape (110.0f, 10.0f, 18.0f), spring (35.0f, 12.0f) },
              { { "Saturador", "drive", 68.0f } } },
            { "Trazos", "Falsete Doble", "Para cantar alto y liviano: dos voces, brillo y chorus.", kNatural,
              { deEss (-36.0f), comp (-24.0f, 3.0f, 4.0f), air (45.0f, 2.0f, 0.0f, 140.0f), doubler (11.0f, 16.0f, -4.0f), drive (0.0f, 30.0f, 70.0f, 50.0f), chorus (0.6f, 22.0f), digital (330.0f, 22.0f, 14.0f), plate (40.0f, 16.0f) },
              { { "Doblador", "cents", 16.0f }, { "Chorus", "mix", 35.0f } } },
            { "Trazos", "Radio Vieja", "Una AM lejana, con su soplido.", kOff,
              { comp (-28.0f, 5.0f, 6.0f), speaker (3.0f, 50.0f, 40.0f, 60.0f, 30.0f, 10.0f), cassette (18.0f, 20.0f, 40.0f, 35.0f, 20.0f), spring (40.0f, 14.0f) },
              { { "Parlante", "noise", 12.0f }, { "Parlante", "mix", 75.0f } } },
            { "Trazos", "Megafono", "Gritale a la calle.", kOff,
              { comp (-26.0f, 6.0f, 6.0f, 2.0f), speaker (2.0f, 70.0f, 52.0f, 60.0f, 6.0f, 25.0f), tape (140.0f, 20.0f, 18.0f), hall (45.0f, 14.0f) },
              { { "Delay", "feedback", 45.0f } } },
            // Vacio: autotune a la vista, cinta gastada, armonias rotas y espacio raro.
            { "Vacio", "Autotune Quebrado", "Salta entre notas con cada temblor: pone una escala y canta con adornos.", hard ({ { "nerve", 95.0f }, { "formant", -1.0f } }),
              { deEss(), comp (-26.0f, 4.0f, 6.0f), drive (1.0f, 38.0f, 58.0f, 55.0f), cassette (22.0f, 18.0f, 30.0f, 25.0f, 8.0f), chorus (0.5f, 25.0f), tape (360.0f, 35.0f, 22.0f), plate (50.0f, 18.0f) },
              { { "Chorus", "mix", 45.0f }, { "Delay", "mix", 34.0f } } },
            { "Vacio", "Desierto Digital", "Probalo con la escala Hijaz o Doble armonica: el autotune hace los melismas.", hard ({ { "nerve", 80.0f }, { "glide", 45.0f }, { "vib_depth", 25.0f }, { "vib_rate", 6.2f }, { "vib_delay", 180.0f } }),
              { deEss(), comp (-26.0f, 4.0f, 6.0f), drive (2.0f, 45.0f, 60.0f, 70.0f), harmony (0.0f, -11.0f, 8.0f, -18.0f, 5.0f, -60.0f, 100.0f, 15.0f, -2.0f), phaser (0.25f, 30.0f), tape (420.0f, 42.0f, 26.0f), spring (60.0f, 22.0f) },
              { { "Armonia", "lev2", -10.0f }, { "Phaser", "mix", 50.0f } } },
            { "Vacio", "Humano Triste", "Dos gargantas: la tuya y una mas grave, por una cinta larga.", hard ({ { "retune", 8.0f }, { "formant", -2.0f } }),
              { deEss(), comp (-28.0f, 4.0f, 6.0f), harmony (0.0f, -7.0f, 4.0f, -14.0f, 5.0f, -60.0f, 80.0f, 35.0f, -3.0f), cassette (40.0f, 25.0f, 45.0f, 45.0f, 18.0f, 10.0f), tape (520.0f, 48.0f, 28.0f), cloud (8.0f, 30.0f) },
              { { "Armonia", "lev2", -7.0f }, { "Reverb", "mix", 45.0f } } },
            { "Vacio", "Coro Alienigena", "Armonias de robot con un anillo que sigue tu nota.", hard ({ { "formant", 2.5f } }),
              { deEss(), comp (-26.0f, 4.0f, 6.0f), harmony (6.0f, -6.0f, 8.0f, -7.0f, 0.0f, -12.0f, 100.0f, 5.0f, 3.0f), alien (0.0f, true, 0.5f, 30.0f), flanger (0.2f, 30.0f), digital (375.0f, 38.0f, 24.0f), shimmer (6.0f, 24.0f) },
              { { "Alien", "mix", 55.0f } } },
            { "Vacio", "Onda Cuadrada", "Un vocoder cuadrado debajo de la voz: los ochenta que no fueron.", kHard,
              { deEss(), comp (-26.0f, 4.0f, 6.0f), air (25.0f), vocoder (1.0f, 0.0f, 45.0f), chorus (0.8f, 35.0f), digital (430.0f, 30.0f, 20.0f), plate (50.0f, 20.0f) },
              { { "Vocoder", "mix", 75.0f } } },
            { "Vacio", "Casete Comido", "La cinta se esta por cortar y el autotune sigue como si nada.", hard ({ { "nerve", 60.0f } }),
              { comp (-28.0f, 5.0f, 7.0f), drive (3.0f, 30.0f, 45.0f, 35.0f), cassette (70.0f, 60.0f, 70.0f, 65.0f, 35.0f, 45.0f), glitch (3.0f, 12.0f, 3.0f, 4.0f), tape (300.0f, 40.0f, 20.0f), spring (55.0f, 20.0f) },
              { { "Glitch", "prob", 35.0f } } },
            { "Vacio", "Dragon", "Grave, fuzz y amenaza.", hard ({ { "formant", -5.0f }, { "follow", 20.0f } }),
              { comp (-30.0f, 6.0f, 8.0f, 2.0f), harmony (0.0f, -4.0f, 5.0f, -60.0f, 5.0f, -60.0f, 100.0f, 10.0f, -5.0f), drive (3.0f, 48.0f, 42.0f, 60.0f), speaker (0.0f, 40.0f, 50.0f, 45.0f, 6.0f, 15.0f, 50.0f), reverse (600.0f, 30.0f, 18.0f), hall (70.0f, 22.0f) },
              { { "Saturador", "mix", 85.0f } } },
            // Moderno
            { "Moderno", "Natural Pulido", "Afina sin que se note.", kNatural,
              { deEss(), comp (-24.0f, 3.0f, 4.0f), air (35.0f, 1.5f, 10.0f), digital (300.0f, 18.0f, 8.0f), plate (40.0f, 12.0f) },
              { { "Reverb", "mix", 20.0f } } },
            { "Moderno", "Pop Directo", "Presente, parejo y brillante.", kModern,
              { deEss (-35.0f), comp (-28.0f, 4.0f, 7.0f, 4.0f), air (55.0f, 3.0f, 10.0f, 110.0f), doubler (8.0f, 14.0f, -12.0f), digital (250.0f, 20.0f, 10.0f), plate (45.0f, 14.0f) },
              { { "Doblador", "level", -5.0f } } },
            { "Moderno", "Trap Duro", "Retune en cero, aire y eco.", kHard,
              { deEss (-34.0f), comp (-28.0f, 5.0f, 7.0f, 3.0f), air (60.0f, 2.0f, 15.0f, 100.0f), doubler (6.0f, 12.0f, -14.0f), digital (375.0f, 32.0f, 18.0f), hall (40.0f, 14.0f) },
              { { "Delay", "mix", 30.0f }, { "Doblador", "level", -6.0f } } },
            { "Moderno", "Hiper", "Formante arriba, todo cristal.", hard ({ { "formant", 4.0f }, { "transpose", 0.0f } }),
              { deEss (-36.0f), comp (-30.0f, 6.0f, 8.0f, 2.0f), air (75.0f, 4.0f, 0.0f, 180.0f), harmony (10.0f, -12.0f, 5.0f, -60.0f, 5.0f, -60.0f, 100.0f, 0.0f, 2.0f), crush (14.0f), glitch (1.0f, 14.0f, 9.0f, 4.0f), digital (250.0f, 28.0f, 16.0f), plate (40.0f, 16.0f) },
              { { "Armonia", "lev1", -6.0f }, { "Glitch", "prob", 30.0f } } },
            { "Moderno", "Coro en Casa", "Cuatro voces en la escala del tema.", kModern,
              { deEss(), comp (-26.0f, 4.0f, 5.0f), air (30.0f), harmony (6.0f, -7.0f, 8.0f, -9.0f, 0.0f, -13.0f, 35.0f, 60.0f), doubler (9.0f, 20.0f, -12.0f), plate (55.0f, 22.0f) },
              { { "Armonia", "lev1", -3.0f }, { "Armonia", "lev2", -4.0f } } },
            { "Moderno", "Susurro Cerca", "Para cantar bajito pegado al microfono.", kNatural,
              { deEss (-40.0f), comp (-36.0f, 6.0f, 12.0f, 2.0f), air (70.0f, 2.0f, 25.0f, 70.0f), doubler (6.0f, 10.0f, -8.0f), hall (30.0f, 8.0f) },
              { { "Doblador", "level", -3.0f } } },
            // Experimental
            { "Experimental", "Robot Clasico", "Vocoder de sierra en una nota: cambiala en Nota.", kOff,
              { comp (-28.0f, 5.0f, 6.0f), vocoder (0.0f, 2.0f, 100.0f), digital (300.0f, 25.0f, 14.0f), plate (40.0f, 14.0f) },
              { { "Vocoder", "source", 1.0f } } },
            { "Experimental", "Acordes de Aire", "Cada nota que cantas se vuelve un acorde de la escala.", kHard,
              { comp (-28.0f, 5.0f, 6.0f), vocoder (0.0f, 1.0f, 100.0f, 0.0f, 2.0f), chorus (0.5f, 40.0f), digital (450.0f, 40.0f, 24.0f), shimmer (8.0f, 30.0f) },
              { { "Reverb", "mix", 50.0f } } },
            { "Experimental", "Teclas", "El vocoder y las armonias se tocan por MIDI.", { { "mode", 1.0f }, { "retune", 0.0f } },
              { comp (-28.0f, 5.0f, 6.0f), vocoder (0.0f, 3.0f, 70.0f), make (BlockType::Harmony, "Armonia", { { "mode", 2.0f }, { "lev1", -8.0f }, { "lev2", -8.0f }, { "lev3", -8.0f }, { "lev4", -8.0f }, { "robot", 100.0f } }), plate (50.0f, 20.0f) },
              { { "Vocoder", "mix", 100.0f } } },
            { "Experimental", "Freno de Mano", "Glitch al azar cada negra.", kModern,
              { deEss(), comp (-26.0f, 4.0f, 6.0f), glitch (0.0f, 45.0f, 6.0f, 6.0f), tape (280.0f, 35.0f, 18.0f), plate (40.0f, 14.0f) },
              { { "Glitch", "prob", 80.0f }, { "Glitch", "step", 9.0f } } },
            { "Experimental", "Monstruo", "Dos octavas de garganta.", hard ({ { "transpose", -12.0f }, { "formant", -6.0f } }),
              { comp (-30.0f, 6.0f, 8.0f), drive (5.0f, 35.0f, 40.0f, 40.0f), alien (1.0f, false, -35.0f, 35.0f), hall (80.0f, 25.0f) },
              { { "Alien", "mix", 70.0f } } },
            { "Experimental", "Nube", "La voz se deshace.", kNatural,
              { deEss(), comp (-26.0f, 4.0f, 6.0f), air (30.0f), reverse (800.0f, 45.0f, 35.0f), tape (560.0f, 55.0f, 30.0f), cloud (14.0f, 60.0f) },
              { { "Reverb", "mix", 80.0f } } },
        };
        return list;
    }

    /** Evens out the presets (measured by KumVoxPluginTests): output gain by category/name. */
    float trimDb (const Preset& preset)
    {
        // clang-format off
        static const std::map<std::string, float> trims {
            { "Experimental/Acordes de Aire", 4.1f }, { "Experimental/Freno de Mano", 5.6f }, { "Experimental/Monstruo", 10.6f },
            { "Experimental/Nube", 3.7f }, { "Experimental/Robot Clasico", 3.9f }, { "Experimental/Teclas", 1.3f },
            { "Moderno/Coro en Casa", 4.0f }, { "Moderno/Hiper", 7.5f }, { "Moderno/Natural Pulido", 4.7f },
            { "Moderno/Pop Directo", 5.6f }, { "Moderno/Susurro Cerca", 8.1f }, { "Moderno/Trap Duro", 6.3f },
            { "Trazos/Ampli de Ensayo", 1.0f }, { "Trazos/Cuarto Prendido", 0.9f }, { "Trazos/Falsete Doble", 4.4f },
            { "Trazos/Megafono", 1.0f }, { "Trazos/Radio Vieja", -0.9f }, { "Trazos/Telefono de Madrugada", -2.3f },
            { "Vacio/Autotune Quebrado", 4.2f }, { "Vacio/Casete Comido", -0.1f }, { "Vacio/Coro Alienigena", 7.4f },
            { "Vacio/Desierto Digital", 4.8f }, { "Vacio/Dragon", 0.4f }, { "Vacio/Humano Triste", 2.5f },
            { "Vacio/Onda Cuadrada", 7.0f }, { "Simp/Autotune", 6.6f }, { "Simp/Coro", 3.5f },
            { "Simp/Natural", 4.9f }, { "Simp/Robot", 1.1f }, { "Simp/Trazos", 1.0f },
            { "Simp/Vacio", 1.0f }
        };
        const auto it = trims.find (std::string (preset.category) + "/" + preset.name);
        return it != trims.end() ? it->second : 0.0f;
    }

    const std::vector<Preset>& simpPresets()
    {
        static const std::vector<Preset> list {
            { "Simp", "Natural", "", kNatural, { deEss(), comp (-24.0f, 3.0f, 4.0f), air (35.0f, 1.5f), plate (40.0f, 12.0f) }, {} },
            { "Simp", "Autotune", "", kHard, { deEss(), comp (-28.0f, 5.0f, 7.0f), air (55.0f, 2.0f), digital (375.0f, 30.0f, 16.0f), plate (40.0f, 14.0f) }, {} },
            { "Simp", "Trazos", "", kOff, { comp (-28.0f, 5.0f, 6.0f, 3.0f), speaker (0.0f, 62.0f, 46.0f, 55.0f, 8.0f, 14.0f), tape (95.0f, 8.0f, 14.0f), spring (25.0f, 8.0f) }, {} },
            { "Simp", "Vacio", "", hard ({ { "nerve", 85.0f }, { "formant", -1.0f } }),
              { deEss(), comp (-26.0f, 4.0f, 6.0f), harmony (0.0f, -10.0f, 6.0f, -14.0f, 5.0f, -60.0f, 100.0f, 20.0f, -2.0f), drive (1.0f, 38.0f, 58.0f, 55.0f), cassette (25.0f, 18.0f, 30.0f, 28.0f, 8.0f), tape (360.0f, 38.0f, 24.0f), plate (50.0f, 20.0f) }, {} },
            { "Simp", "Robot", "", kHard, { comp (-28.0f, 5.0f, 6.0f), vocoder (0.0f, 1.0f, 100.0f), digital (300.0f, 25.0f, 14.0f), plate (40.0f, 14.0f) }, {} },
            { "Simp", "Coro", "", kModern, { deEss(), comp (-26.0f, 4.0f, 5.0f), harmony (6.0f, -6.0f, 8.0f, -8.0f, 0.0f, -12.0f, 35.0f, 60.0f), plate (55.0f, 22.0f) }, {} },
        };
        return list;
    }

    bool setParam (ParamStore& store, const char* id, float value)
    {
        for (int p = 0; p < store.getNumParams(); ++p)
            if (std::string_view (store.getParamInfo (p).id) == id)
            {
                store.setParam (p, value);
                return true;
            }
       #ifdef KUMVOX_SNAPSHOT_DIR   // tests
        std::fprintf (stderr, "FALLA preset: no existe el parametro %s\n", id);
       #endif
        jassertfalse;   // a typo in the table above
        return false;
    }

    /** The grid state of a preset: a chain with its scenes A Base, B Estribillo, C Mas espacio, D Seco. */
    juce::ValueTree buildGrid (const Preset& preset)
    {
        GridEngine engine;
        engine.prepare (48000.0, 512);

        std::map<std::string, std::shared_ptr<ParamStore>> stores;
        GridModel model;
        NodeId previous = model.addNode (NodeKind::Input);
        for (const auto& block : preset.blocks)
        {
            auto store = engine.createStore (block.type, block.name);
            stores[block.name] = store;
            const NodeId node = model.addNode (NodeKind::Block, store->getId());
            model.connect ({ previous, 0 }, node);
            previous = node;
        }
        model.connect ({ previous, 0 }, model.addNode (NodeKind::Output));
        engine.commitModel (std::move (model));

        const auto applyBase = [&]
        {
            for (const auto& block : preset.blocks)
            {
                auto& store = *stores[block.name];
                store.setBypassed (! block.on);
                for (const auto& [id, value] : block.params)
                    setParam (store, id, value);
            }
        };

        const auto isTimeBlock = [] (BlockType type) { return getBlockTypeInfo (type).category == BlockCategory::Time; };

        applyBase();
        engine.setSceneName (0, "Base");
        engine.storeScene (0);

        for (const auto& change : preset.chorus)
        {
            if (std::string_view (change.param) == "on")
                stores[change.block]->setBypassed (change.value < 0.5f);
            else
                setParam (*stores[change.block], change.param, change.value);
        }
        engine.setSceneName (1, "Estribillo");
        engine.storeScene (1);

        applyBase();
        for (const auto& block : preset.blocks)
            if (const auto type = block.type; type == BlockType::PlateReverb || type == BlockType::SpringReverb
                                              || type == BlockType::CloudReverb || type == BlockType::ShimmerReverb || type == BlockType::HallReverb)
                for (const auto& [id, value] : block.params)
                    if (std::string_view (id) == "mix")
                        setParam (*stores[block.name], "mix", std::min (80.0f, value * 1.6f));
        engine.setSceneName (2, "Mas espacio");
        engine.storeScene (2);

        applyBase();
        for (const auto& block : preset.blocks)
            if (isTimeBlock (block.type) && block.type != BlockType::RepeatPercussion)
                stores[block.name]->setBypassed (true);
        engine.setSceneName (3, "Seco");
        engine.storeScene (3);

        applyBase();
        auto grid = engine.saveState();

        // Named here instead of loaded: the cabinets render on load and the models are the player's files.
        for (const auto& block : preset.blocks)
            if (! block.file.empty())
                for (auto store : grid.getChildWithName ("Stores"))
                    if (store.getProperty ("name").toString() == block.name)
                        store.setProperty ("file_0", juce::String (block.file), nullptr);
        return grid;
    }
} // namespace

static bool writePreset (const juce::File& file, const Preset& preset)
{
    juce::ValueTree globals ("Globals");
    for (const auto& [id, value] : Values { { "gate_on", 1.0f }, { "gate_threshold", -60.0f }, { "gate_release", 160.0f }, { "gate_mode", 0.0f }, { "output_gain", trimDb (preset) } })
        globals.setProperty (id, value, nullptr);
    // Every tune value is written, so a preset does not inherit from the one before.
    for (const auto& [id, value] : Values { { "on", 1.0f }, { "mode", 0.0f }, { "retune", 25.0f }, { "amount", 100.0f }, { "humanize", 0.0f }, { "flex", 0.0f },
                                            { "nerve", 30.0f }, { "glide", 0.0f }, { "vib_depth", 0.0f }, { "vib_rate", 5.5f }, { "vib_delay", 300.0f },
                                            { "transpose", 0.0f }, { "detune", 0.0f }, { "formant", 0.0f }, { "follow", 0.0f }, { "mix", 100.0f }, { "robot_note", 45.0f } })
        globals.setProperty (juce::Identifier ("tune_" + juce::String (id)), value, nullptr);
    for (const auto& [id, value] : preset.tune)
        globals.setProperty (juce::Identifier ("tune_" + juce::String (id)), value, nullptr);

    return file.getParentDirectory().createDirectory()
        && PresetManager::write (file, preset.name, "KumVox", preset.comment, globals, buildGrid (preset)).wasOk();
}

int getNumSimpPresets() noexcept                 { return (int) simpPresets().size(); }
juce::String getSimpPresetName (int preset)      { return simpPresets()[(size_t) preset].name; }

juce::File writeSimpPreset (const juce::File& presetsFolder, int preset)
{
    const auto& entry = simpPresets()[(size_t) preset];
    const auto file = presetsFolder.getChildFile (entry.category).getChildFile (juce::String (entry.name) + PresetManager::kExtension);
    // Once there it is the player's: editing it does not get undone by the next click.
    if (! file.existsAsFile())
        writePreset (file, entry);
    return file;
}

int install (const juce::File& presetsFolder)
{
    const auto root = presetsFolder.getChildFile ("Referencia");
    const auto marker = root.getChildFile (".instalados");
    if (marker.existsAsFile() || ! root.createDirectory())
        return 0;

    int written = 0;
    for (const auto& preset : presets())
    {
        const auto file = root.getChildFile (preset.category).getChildFile (juce::String (preset.name) + PresetManager::kExtension);
        if (writePreset (file, preset))
            ++written;
    }
    marker.replaceWithText ("1\n");
    return written;
}
} // namespace kumvox::factorypresets
