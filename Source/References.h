#pragma once
#include <array>
#include "Analyzer.h"

// Referências embutidas: níveis "vs. parte mais alta" e faixa do pico, lidos dos
// gráficos do REFFREY (screenshots de 24/11/2026). Partes sem dado ficam "none".
struct RefPart { bool has = false; float level = 0.f, f0 = 0.f, f1 = 0.f; };
struct Reference { const char* name; std::array<RefPart, NumParts> p; };

namespace refs
{
    constexpr RefPart R (float level, float f0, float f1) { return { true, level, f0, f1 }; }
    constexpr RefPart none {};

    inline const std::array<Reference, 10>& all()
    {
        static const std::array<Reference, 10> list {{
            { "Trap - Future & Metro Boomin - Like That",
              { R (-1, 41, 53),  R (0, 53, 64),  none, R (-26, 293, 6000), R (-7, 539, 1700),  R (-44, 6000, 22000), R (-29, 6000, 22000) } },
            { "Trap - Travis Scott - SICKO MODE",
              { R (0, 29, 41),   R (-3, 41, 53), R (-6, 193, 205), none,   R (-5, 434, 1500),  none, none } },
            { "Trap - Travis Scott - 4X4",
              { R (-2, 53, 64),  R (0, 53, 64),  R (-11, 322, 334), R (-27, 293, 6000), R (-7, 539, 3000), none, none } },
            { "Trap - Central Cee & Lil Baby - BAND4BAND",
              { R (-10, 88, 100), R (0, 53, 64), none, R (-29, 293, 6000), R (-7, 551, 1300),  R (-47, 6000, 22000), R (-32, 6000, 22000) } },
            { "Hip-Hop - 21 Savage - redrum",
              { R (0, 41, 53),   R (-1, 53, 64), none, R (-32, 293, 6000), R (-10, 539, 609),  R (-49, 6000, 22000), R (-34, 6000, 22000) } },
            { "Hip-Hop - Travis Scott - FE!N",
              { R (-4, 29, 41),  R (0, 53, 64),  none, R (-26, 293, 6000), R (-3, 539, 3800),  R (-41, 6000, 22000), none } },
            { "Pop/R&B - Timbaland & J. Timberlake - Carry Out",
              { R (0, 29, 41),   R (-3, 76, 88), none, R (-26, 293, 6000), R (-6, 480, 1900),  R (-46, 6000, 22000), R (-29, 6000, 22000) } },
            { "Dance - ILLENIUM - In My Arms",
              { R (-2, 41, 53),  R (0, 53, 64),  R (-6, 322, 334), R (-24, 293, 6000), R (-3, 574, 2400), R (-39, 6000, 22000), R (-28, 6000, 22000) } },
            { "Afro House - Zakes Bantwini - Osama",
              { R (-13, 64, 76), R (0, 53, 64),  none, R (-29, 293, 6000), R (-9, 352, 3400),  R (-48, 6000, 22000), none } },
            { "Reggaeton - Bad Bunny - VOY A LLeVARTE PA PR",
              { R (-14, 88, 100), R (0, 41, 53), R (-5, 240, 252), R (-29, 293, 6000), R (-10, 539, 5300), none, none } },
        }};
        return list;
    }
}
