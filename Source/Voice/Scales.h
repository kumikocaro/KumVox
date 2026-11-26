#pragma once

#include <array>
#include <cmath>

namespace kumvox
{
/** Scales as interval masks from the root: bit n = n semitones up. */
struct ScaleInfo { const char* name; unsigned mask; };

constexpr unsigned scaleMask (std::initializer_list<int> degrees)
{
    unsigned m = 0;
    for (int d : degrees) m |= 1u << d;
    return m;
}

inline constexpr std::array<ScaleInfo, 20> kScales { {
    { "Crom\xc3\xa1tica",          0xfffu },
    { "Mayor",                     scaleMask ({ 0, 2, 4, 5, 7, 9, 11 }) },
    { "Menor",                     scaleMask ({ 0, 2, 3, 5, 7, 8, 10 }) },
    { "Menor arm\xc3\xb3nica",     scaleMask ({ 0, 2, 3, 5, 7, 8, 11 }) },
    { "Menor mel\xc3\xb3" "dica",  scaleMask ({ 0, 2, 3, 5, 7, 9, 11 }) },
    { "Pentat\xc3\xb3nica mayor",  scaleMask ({ 0, 2, 4, 7, 9 }) },
    { "Pentat\xc3\xb3nica menor",  scaleMask ({ 0, 3, 5, 7, 10 }) },
    { "Blues",                     scaleMask ({ 0, 3, 5, 6, 7, 10 }) },
    { "D\xc3\xb3rica",             scaleMask ({ 0, 2, 3, 5, 7, 9, 10 }) },
    { "Frigia",                    scaleMask ({ 0, 1, 3, 5, 7, 8, 10 }) },
    { "Lidia",                     scaleMask ({ 0, 2, 4, 6, 7, 9, 11 }) },
    { "Mixolidia",                 scaleMask ({ 0, 2, 4, 5, 7, 9, 10 }) },
    { "Hijaz",                     scaleMask ({ 0, 1, 4, 5, 7, 8, 10 }) },
    { "Doble arm\xc3\xb3nica",     scaleMask ({ 0, 1, 4, 5, 7, 8, 11 }) },
    { "H\xc3\xbangara menor",      scaleMask ({ 0, 2, 3, 6, 7, 8, 11 }) },
    { "Tonos enteros",             scaleMask ({ 0, 2, 4, 6, 8, 10 }) },
    { "Disminuida",                scaleMask ({ 0, 2, 3, 5, 6, 8, 9, 11 }) },
    { "Acorde mayor",              scaleMask ({ 0, 4, 7 }) },
    { "Acorde menor",              scaleMask ({ 0, 3, 7 }) },
    { "Quintas",                   scaleMask ({ 0, 7 }) },
} };

inline constexpr std::array<const char*, 12> kNoteNames { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

/** Interval mask from the root -> absolute pitch-class mask (bit 0 = C). */
constexpr unsigned rotateMask (unsigned intervals, int root) noexcept
{
    return ((intervals << root) | (intervals >> (12 - root))) & 0xfffu;
}

inline bool maskHas (unsigned mask, int midi) noexcept { return (mask >> (((midi % 12) + 12) % 12) & 1u) != 0; }

/** Closest allowed note to a (fractional) pitch. An empty mask allows everything. */
inline int nearestNote (float pitch, unsigned mask) noexcept
{
    const int centre = (int) std::lround (pitch);
    if ((mask & 0xfffu) == 0)
        return centre;
    int best = centre;
    float bestDistance = 1.0e9f;
    for (int n = centre - 12; n <= centre + 12; ++n)
        if (const float d = std::abs (pitch - (float) n); maskHas (mask, n) && d < bestDistance)
        {
            bestDistance = d;
            best = n;
        }
    return best;
}

/** Moves a note by scale steps ("third above" = +2). */
inline int stepInScale (int note, int steps, unsigned mask) noexcept
{
    if ((mask & 0xfffu) == 0)
        mask = 0xfffu;
    const int direction = steps < 0 ? -1 : 1;
    for (int left = std::abs (steps); left > 0;)
    {
        note += direction;
        if (maskHas (mask, note))
            --left;
    }
    return note;
}
} // namespace kumvox
