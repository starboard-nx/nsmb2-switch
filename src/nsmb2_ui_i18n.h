#pragma once

// Localized Settings UI strings for New Super Mario Bros. 2 (pure ASCII UTF-8
// escapes so source files stay strictly 7-bit ASCII).

#include <cstddef>
#include <string_view>

namespace StarboardTitle {

namespace detail {

struct Nsmb2UiPair {
    std::string_view Key;
    const char* Value;
};

constexpr Nsmb2UiPair kNsmb2Ui_de[] = {
    {"Two-player co-op", "2-Spieler-Koop"},
    {"Mario & Luigi couch co-op (press L+R or SL+SR on controller 2)",
     "Mario & Luigi Sofa-Koop (L+R oder SL+SR auf Controller 2 dr\xC3\xBC""cken)"},
    {"A (Jump)", "A (Springen)"},
    {"B (Jump)", "B (Springen)"},
    {"X (Run / Fire)", "X (Rennen / Feuer)"},
    {"Y (Run / Fire)", "Y (Rennen / Feuer)"},
    {"L (World Prev / Bubble)", "L (Vorh. Welt / Blase)"},
    {"R (World Next / Bubble)", "R (N\xC3\xA4""chste Welt / Blase)"},
    {"ZL (Drop Reserve Item)", "ZL (Reserve-Item)"},
    {"ZR (Drop Reserve Item)", "ZR (Reserve-Item)"},
    {"Start (+ Pause)", "Start (+ Pause)"},
    {"Select (- World Map)", "Select (- Weltkarte)"},
};

constexpr Nsmb2UiPair kNsmb2Ui_fr[] = {
    {"Two-player co-op", "Coop \xC3\xA0 2 joueurs"},
    {"Mario & Luigi couch co-op (press L+R or SL+SR on controller 2)",
     "Coop locale Mario & Luigi (L+R ou SL+SR sur la manette 2)"},
    {"A (Jump)", "A (Sauter)"},
    {"B (Jump)", "B (Sauter)"},
    {"X (Run / Fire)", "X (Courir / Feu)"},
    {"Y (Run / Fire)", "Y (Courir / Feu)"},
    {"L (World Prev / Bubble)", "L (Monde pr\xC3\xA9""c. / Bulle)"},
    {"R (World Next / Bubble)", "R (Monde suiv. / Bulle)"},
    {"ZL (Drop Reserve Item)", "ZL (Objet en r\xC3\xA9serve)"},
    {"ZR (Drop Reserve Item)", "ZR (Objet en r\xC3\xA9serve)"},
    {"Start (+ Pause)", "Start (+ Pause)"},
    {"Select (- World Map)", "Select (- Carte du monde)"},
};

constexpr Nsmb2UiPair kNsmb2Ui_es[] = {
    {"Two-player co-op", "Cooperativo (2 jugadores)"},
    {"Mario & Luigi couch co-op (press L+R or SL+SR on controller 2)",
     "Cooperativo local Mario y Luigi (pulsa L+R o SL+SR en el mando 2)"},
    {"A (Jump)", "A (Saltar)"},
    {"B (Jump)", "B (Saltar)"},
    {"X (Run / Fire)", "X (Correr / Fuego)"},
    {"Y (Run / Fire)", "Y (Correr / Fuego)"},
    {"L (World Prev / Bubble)", "L (Mundo ant. / Burbuja)"},
    {"R (World Next / Bubble)", "R (Mundo sig. / Burbuja)"},
    {"ZL (Drop Reserve Item)", "ZL (Soltar reserva)"},
    {"ZR (Drop Reserve Item)", "ZR (Soltar reserva)"},
    {"Start (+ Pause)", "Start (+ Pausa)"},
    {"Select (- World Map)", "Select (- Mapa del mundo)"},
};

constexpr Nsmb2UiPair kNsmb2Ui_it[] = {
    {"Two-player co-op", "Cooperativa 2 giocatori"},
    {"Mario & Luigi couch co-op (press L+R or SL+SR on controller 2)",
     "Co-op locale Mario e Luigi (premi L+R o SL+SR sul controller 2)"},
    {"A (Jump)", "A (Salta)"},
    {"B (Jump)", "B (Salta)"},
    {"X (Run / Fire)", "X (Corri / Fuoco)"},
    {"Y (Run / Fire)", "Y (Corri / Fuoco)"},
    {"L (World Prev / Bubble)", "L (Mondo prec. / Bolla)"},
    {"R (World Next / Bubble)", "R (Mondo succ. / Bolla)"},
    {"ZL (Drop Reserve Item)", "ZL (Oggetto di riserva)"},
    {"ZR (Drop Reserve Item)", "ZR (Oggetto di riserva)"},
    {"Start (+ Pause)", "Start (+ Pausa)"},
    {"Select (- World Map)", "Select (- Mappa del mondo)"},
};

constexpr Nsmb2UiPair kNsmb2Ui_nl[] = {
    {"Two-player co-op", "Co-op voor 2 spelers"},
    {"Mario & Luigi couch co-op (press L+R or SL+SR on controller 2)",
     "Lokale co-op Mario & Luigi (druk L+R of SL+SR op controller 2)"},
    {"A (Jump)", "A (Springen)"},
    {"B (Jump)", "B (Springen)"},
    {"X (Run / Fire)", "X (Rennen / Vuur)"},
    {"Y (Run / Fire)", "Y (Rennen / Vuur)"},
    {"L (World Prev / Bubble)", "L (Vorige wereld / Bel)"},
    {"R (World Next / Bubble)", "R (Volgende wereld / Bel)"},
    {"ZL (Drop Reserve Item)", "ZL (Reserve-item)"},
    {"ZR (Drop Reserve Item)", "ZR (Reserve-item)"},
    {"Start (+ Pause)", "Start (+ Pauze)"},
    {"Select (- World Map)", "Select (- Wereldkaart)"},
};

constexpr Nsmb2UiPair kNsmb2Ui_pt[] = {
    {"Two-player co-op", "Cooperativo (2 jogadores)"},
    {"Mario & Luigi couch co-op (press L+R or SL+SR on controller 2)",
     "Co-op local Mario e Luigi (prima L+R ou SL+SR no comando 2)"},
    {"A (Jump)", "A (Saltar)"},
    {"B (Jump)", "B (Saltar)"},
    {"X (Run / Fire)", "X (Correr / Fogo)"},
    {"Y (Run / Fire)", "Y (Correr / Fogo)"},
    {"L (World Prev / Bubble)", "L (Mundo ant. / Bolha)"},
    {"R (World Next / Bubble)", "R (Mundo seg. / Bolha)"},
    {"ZL (Drop Reserve Item)", "ZL (Item de reserva)"},
    {"ZR (Drop Reserve Item)", "ZR (Item de reserva)"},
    {"Start (+ Pause)", "Start (+ Pausa)"},
    {"Select (- World Map)", "Select (- Mapa do mundo)"},
};

constexpr Nsmb2UiPair kNsmb2Ui_ru[] = {
    {"Two-player co-op",
     "\xD0\x9A\xD0\xBE\xD0\xBE\xD0\xBF\xD0\xB5\xD1\x80\xD0\xB0\xD1\x82\xD0\xB8\xD0\xB2 \xD0\xBD\xD0\xB0 \xD0\xB4\xD0\xB2\xD0\xBE\xD0\xB8\xD1\x85"},
    {"Mario & Luigi couch co-op (press L+R or SL+SR on controller 2)",
     "\xD0\x9B\xD0\xBE\xD0\xBA\xD0\xB0\xD0\xBB\xD1\x8C\xD0\xBD\xD1\x8B\xD0\xB9 \xD0\xBA\xD0\xBE\xD0\xBE\xD0\xBF\xD0\xB5\xD1\x80\xD0\xB0\xD1\x82\xD0\xB8\xD0\xB2 \xD0\x9C\xD0\xB0\xD1\x80\xD0\xB8\xD0\xBE \xD0\xB8 \xD0\x9B\xD1\x83\xD0\xB8\xD0\xB4\xD0\xB6\xD0\xB8 (L+R \xD0\xB8\xD0\xBB\xD0\xB8 SL+SR \xD0\xBD\xD0\xB0 2-\xD0\xBC \xD0\xBA\xD0\xBE\xD0\xBD\xD1\x82\xD1\x80\xD0\xBE\xD0\xBB\xD0\xBB\xD0\xB5\xD1\x80\xD0\xB5)"},
    {"A (Jump)", "A (\xD0\x9F\xD1\x80\xD1\x8B\xD0\xB6\xD0\xBE\xD0\xBA)"},
    {"B (Jump)", "B (\xD0\x9F\xD1\x80\xD1\x8B\xD0\xB6\xD0\xBE\xD0\xBA)"},
    {"X (Run / Fire)", "X (\xD0\x91\xD0\xB5\xD0\xB3 / \xD0\x9E\xD0\xB3\xD0\xBE\xD0\xBD\xD1\x8C)"},
    {"Y (Run / Fire)", "Y (\xD0\x91\xD0\xB5\xD0\xB3 / \xD0\x9E\xD0\xB3\xD0\xBE\xD0\xBD\xD1\x8C)"},
    {"L (World Prev / Bubble)",
     "L (\xD0\x9F\xD1\x80\xD0\xB5\xD0\xB4. \xD0\xBC\xD0\xB8\xD1\x80 / \xD0\x9F\xD1\x83\xD0\xB7\xD1\x8B\xD1\x80\xD1\x8C)"},
    {"R (World Next / Bubble)",
     "R (\xD0\xA1\xD0\xBB\xD0\xB5\xD0\xB4. \xD0\xBC\xD0\xB8\xD1\x80 / \xD0\x9F\xD1\x83\xD0\xB7\xD1\x8B\xD1\x80\xD1\x8C)"},
    {"ZL (Drop Reserve Item)",
     "ZL (\xD0\x9F\xD1\x80\xD0\xB5\xD0\xB4\xD0\xBC\xD0\xB5\xD1\x82 \xD0\xB8\xD0\xB7 \xD0\xB7\xD0\xB0\xD0\xBF\xD0\xB0\xD1\x81\xD0\xB0)"},
    {"ZR (Drop Reserve Item)",
     "ZR (\xD0\x9F\xD1\x80\xD0\xB5\xD0\xB4\xD0\xBC\xD0\xB5\xD1\x82 \xD0\xB8\xD0\xB7 \xD0\xB7\xD0\xB0\xD0\xBF\xD0\xB0\xD1\x81\xD0\xB0)"},
    {"Start (+ Pause)", "Start (+ \xD0\x9F\xD0\xB0\xD1\x83\xD0\xB7\xD0\xB0)"},
    {"Select (- World Map)",
     "Select (- \xD0\x9A\xD0\xB0\xD1\x80\xD1\x82\xD0\xB0 \xD0\xBC\xD0\xB8\xD1\x80\xD0\xB0)"},
};

constexpr Nsmb2UiPair kNsmb2Ui_ja[] = {
    {"Two-player co-op", "2\xE4\xBA\xBA\xE5\x8D\x94\xE5\x8A\x9B\xE3\x83\x97\xE3\x83\xAC\xE3\x82\xA4"},
    {"Mario & Luigi couch co-op (press L+R or SL+SR on controller 2)",
     "\xE3\x83\x9E\xE3\x83\xAA\xE3\x82\xAA\xEF\xBC\x86\xE3\x83\xAB\xE3\x82\xA4\xE3\x83\xBC\xE3\x82\xB8\xE5\x8D\x94\xE5\x8A\x9B\xE3\x83\x97\xE3\x83\xAC\xE3\x82\xA4\xEF\xBC\x88""2P\xE3\x82\xB3\xE3\x83\xB3\xE3\x83\x88\xE3\x83\xAD\xE3\x83\xBC\xE3\x83\xA9\xE3\x83\xBC\xE3\x81\xA7L+R\xE3\x81\xBE\xE3\x81\x9F\xE3\x81\xAFSL+SR\xEF\xBC\x89"},
    {"A (Jump)", "A\xEF\xBC\x88\xE3\x82\xB8\xE3\x83\xA3\xE3\x83\xB3\xE3\x83\x97\xEF\xBC\x89"},
    {"B (Jump)", "B\xEF\xBC\x88\xE3\x82\xB8\xE3\x83\xA3\xE3\x83\xB3\xE3\x83\x97\xEF\xBC\x89"},
    {"X (Run / Fire)",
     "X\xEF\xBC\x88\xE3\x83\x80\xE3\x83\x83\xE3\x82\xB7\xE3\x83\xA5\xEF\xBC\x8F\xE3\x83\x95\xE3\x82\xA1\xE3\x82\xA4\xE3\x82\xA2\xEF\xBC\x89"},
    {"Y (Run / Fire)",
     "Y\xEF\xBC\x88\xE3\x83\x80\xE3\x83\x83\xE3\x82\xB7\xE3\x83\xA5\xEF\xBC\x8F\xE3\x83\x95\xE3\x82\xA1\xE3\x82\xA4\xE3\x82\xA2\xEF\xBC\x89"},
    {"L (World Prev / Bubble)",
     "L\xEF\xBC\x88\xE5\x89\x8D\xE3\x81\xAE\xE3\x83\xAF\xE3\x83\xBC\xE3\x83\xAB\xE3\x83\x89\xEF\xBC\x8F\xE3\x82\xB7\xE3\x83\xA3\xE3\x83\x9C\xE3\x83\xB3\xEF\xBC\x89"},
    {"R (World Next / Bubble)",
     "R\xEF\xBC\x88\xE6\xAC\xA1\xE3\x81\xAE\xE3\x83\xAF\xE3\x83\xBC\xE3\x83\xAB\xE3\x83\x89\xEF\xBC\x8F\xE3\x82\xB7\xE3\x83\xA3\xE3\x83\x9C\xE3\x83\xB3\xEF\xBC\x89"},
    {"ZL (Drop Reserve Item)",
     "ZL\xEF\xBC\x88\xE3\x82\xB9\xE3\x83\x88\xE3\x83\x83\xE3\x82\xAF\xE3\x82\xA2\xE3\x82\xA4\xE3\x83\x86\xE3\x83\xA0\xEF\xBC\x89"},
    {"ZR (Drop Reserve Item)",
     "ZR\xEF\xBC\x88\xE3\x82\xB9\xE3\x83\x88\xE3\x83\x83\xE3\x82\xAF\xE3\x82\xA2\xE3\x82\xA4\xE3\x83\x86\xE3\x83\xA0\xEF\xBC\x89"},
    {"Start (+ Pause)", "Start\xEF\xBC\x88\xEF\xBC\x8B\xE3\x83\x9D\xE3\x83\xBC\xE3\x82\xBA\xEF\xBC\x89"},
    {"Select (- World Map)",
     "Select\xEF\xBC\x88\xEF\xBC\x8D\xE3\x83\xAF\xE3\x83\xBC\xE3\x83\xAB\xE3\x83\x89\xE3\x83\x9E\xE3\x83\x83\xE3\x83\x97\xEF\xBC\x89"},
};

constexpr Nsmb2UiPair kNsmb2Ui_ko[] = {
    {"Two-player co-op", "2\xEC\x9D\xB8 \xED\x98\x91\xEB\x8F\x99 \xED\x94\x8C\xEB\xA0\x88\xEC\x9D\xB4"},
    {"Mario & Luigi couch co-op (press L+R or SL+SR on controller 2)",
     "\xEB\xA7\x88\xEB\xA6\xAC\xEC\x98\xA4 & \xEB\xA3\xA8\xEC\x9D\xB4\xEC\xA7\x80 2\xEC\x9D\xB8 \xED\x98\x91\xEB\x8F\x99 (2P \xEC\xBB\xA8\xED\x8A\xB8\xEB\xA1\xA4\xEB\x9F\xAC\xEC\x97\x90\xEC\x84\x9C L+R \xEB\x98\x90\xEB\x8A\x94 SL+SR)"},
    {"A (Jump)", "A (\xEC\xA0\x90\xED\x94\x84)"},
    {"B (Jump)", "B (\xEC\xA0\x90\xED\x94\x84)"},
    {"X (Run / Fire)", "X (\xEB\x8C\x80\xEC\x8B\x9C / \xED\x8C\x8C\xEC\x9D\xB4\xEC\x96\xB4)"},
    {"Y (Run / Fire)", "Y (\xEB\x8C\x80\xEC\x8B\x9C / \xED\x8C\x8C\xEC\x9D\xB4\xEC\x96\xB4)"},
    {"L (World Prev / Bubble)",
     "L (\xEC\x9D\xB4\xEC\xA0\x84 \xEC\x9B\x94\xEB\x93\x9C / \xEB\xB9\x84\xEB\x88\x97\xEB\xB0\xA9\xEC\x9A\xB8)"},
    {"R (World Next / Bubble)",
     "R (\xEB\x8B\xA4\xEC\x9D\x8C \xEC\x9B\x94\xEB\x93\x9C / \xEB\xB9\x84\xEB\x88\x97\xEB\xB0\xA9\xEC\x9A\xB8)"},
    {"ZL (Drop Reserve Item)", "ZL (\xEC\x8A\xA4\xED\x86\xA1 \xEC\x95\x84\xEC\x9D\xB4\xED\x85\x9C)"},
    {"ZR (Drop Reserve Item)", "ZR (\xEC\x8A\xA4\xED\x86\xA1 \xEC\x95\x84\xEC\x9D\xB4\xED\x85\x9C)"},
    {"Start (+ Pause)", "Start (+ \xEC\x9D\xBC\xEC\x8B\x9C \xEC\xA0\x95\xEC\xA7\x80)"},
    {"Select (- World Map)", "Select (- \xEC\x9B\x94\xEB\x93\x9C \xEB\xA7\xB5)"},
};

constexpr Nsmb2UiPair kNsmb2Ui_zh_Hans[] = {
    {"Two-player co-op", "\xE5\x8F\x8C\xE4\xBA\xBA\xE5\x90\x88\xE4\xBD\x9C\xE6\xA8\xA1\xE5\xBC\x8F"},
    {"Mario & Luigi couch co-op (press L+R or SL+SR on controller 2)",
     "\xE9\xA9\xAC\xE5\x8A\x9B\xE6\xAC\xA7\xE4\xB8\x8E\xE8\xB7\xAF\xE6\x98\x93\xE5\x90\x89\xE6\x9C\xAC\xE5\x9C\xB0\xE5\x90\x88\xE4\xBD\x9C\xEF\xBC\x88""2P \xE6\x89\x8B\xE6\x9F\x84\xE6\x8C\x89 L+R \xE6\x88\x96 SL+SR \xE5\x8A\xA0\xE5\x85\xA5\xEF\xBC\x89"},
    {"A (Jump)", "A\xEF\xBC\x88\xE8\xB7\xB3\xE8\xB7\x83\xEF\xBC\x89"},
    {"B (Jump)", "B\xEF\xBC\x88\xE8\xB7\xB3\xE8\xB7\x83\xEF\xBC\x89"},
    {"X (Run / Fire)", "X\xEF\xBC\x88\xE5\x8A\xA0\xE9\x80\x9F\xEF\xBC\x8F\xE7\x81\xAB\xE7\x90\x83\xEF\xBC\x89"},
    {"Y (Run / Fire)", "Y\xEF\xBC\x88\xE5\x8A\xA0\xE9\x80\x9F\xEF\xBC\x8F\xE7\x81\xAB\xE7\x90\x83\xEF\xBC\x89"},
    {"L (World Prev / Bubble)",
     "L\xEF\xBC\x88\xE4\xB8\x8A\xE4\xB8\x80\xE4\xB8\x96\xE7\x95\x8C\xEF\xBC\x8F\xE6\xB3\xA1\xE6\xB3\xA1\xEF\xBC\x89"},
    {"R (World Next / Bubble)",
     "R\xEF\xBC\x88\xE4\xB8\x8B\xE4\xB8\x80\xE4\xB8\x96\xE7\x95\x8C\xEF\xBC\x8F\xE6\xB3\xA1\xE6\xB3\xA1\xEF\xBC\x89"},
    {"ZL (Drop Reserve Item)",
     "ZL\xEF\xBC\x88\xE4\xBD\xBF\xE7\x94\xA8\xE5\x82\xA8\xE5\xA4\x87\xE9\x81\x93\xE5\x85\xB7\xEF\xBC\x89"},
    {"ZR (Drop Reserve Item)",
     "ZR\xEF\xBC\x88\xE4\xBD\xBF\xE7\x94\xA8\xE5\x82\xA8\xE5\xA4\x87\xE9\x81\x93\xE5\x85\xB7\xEF\xBC\x89"},
    {"Start (+ Pause)", "Start\xEF\xBC\x88\xEF\xBC\x8B\xE6\x9A\x82\xE5\x81\x9C\xEF\xBC\x89"},
    {"Select (- World Map)",
     "Select\xEF\xBC\x88\xEF\xBC\x8D\xE4\xB8\x96\xE7\x95\x8C\xE5\x9C\xB0\xE5\x9B\xBE\xEF\xBC\x89"},
};

constexpr Nsmb2UiPair kNsmb2Ui_zh_Hant[] = {
    {"Two-player co-op", "\xE9\x9B\x99\xE4\xBA\xBA\xE5\x90\x88\xE4\xBD\x9C\xE6\xA8\xA1\xE5\xBC\x8F"},
    {"Mario & Luigi couch co-op (press L+R or SL+SR on controller 2)",
     "\xE7\x91\xAA\xE5\x88\xA9\xE6\xAD\x90\xE8\x88\x87\xE8\xB7\xAF\xE6\x98\x93\xE5\x90\x89\xE6\x9C\xAC\xE6\xA9\x9F\xE5\x90\x88\xE4\xBD\x9C\xEF\xBC\x88""2P \xE6\x8E\xA7\xE5\x88\xB6\xE5\x99\xA8\xE6\x8C\x89 L+R \xE6\x88\x96 SL+SR \xE5\x8A\xA0\xE5\x85\xA5\xEF\xBC\x89"},
    {"A (Jump)", "A\xEF\xBC\x88\xE8\xB7\xB3\xE8\xBA\x8D\xEF\xBC\x89"},
    {"B (Jump)", "B\xEF\xBC\x88\xE8\xB7\xB3\xE8\xBA\x8D\xEF\xBC\x89"},
    {"X (Run / Fire)", "X\xEF\xBC\x88\xE8\xA1\x9D\xE5\x88\xBA\xEF\xBC\x8F\xE7\x81\xAB\xE7\x90\x83\xEF\xBC\x89"},
    {"Y (Run / Fire)", "Y\xEF\xBC\x88\xE8\xA1\x9D\xE5\x88\xBA\xEF\xBC\x8F\xE7\x81\xAB\xE7\x90\x83\xEF\xBC\x89"},
    {"L (World Prev / Bubble)",
     "L\xEF\xBC\x88\xE4\xB8\x8A\xE5\x80\x8B\xE4\xB8\x96\xE7\x95\x8C\xEF\xBC\x8F\xE6\xB3\xA1\xE6\xB3\xA1\xEF\xBC\x89"},
    {"R (World Next / Bubble)",
     "R\xEF\xBC\x88\xE4\xB8\x8B\xE5\x80\x8B\xE4\xB8\x96\xE7\x95\x8C\xEF\xBC\x8F\xE6\xB3\xA1\xE6\xB3\xA1\xEF\xBC\x89"},
    {"ZL (Drop Reserve Item)",
     "ZL\xEF\xBC\x88\xE4\xBD\xBF\xE7\x94\xA8\xE5\x84\xB2\xE5\x82\x99\xE9\x81\x93\xE5\x85\xB7\xEF\xBC\x89"},
    {"ZR (Drop Reserve Item)",
     "ZR\xEF\xBC\x88\xE4\xBD\xBF\xE7\x94\xA8\xE5\x84\xB2\xE5\x82\x99\xE9\x81\x93\xE5\x85\xB7\xEF\xBC\x89"},
    {"Start (+ Pause)", "Start\xEF\xBC\x88\xEF\xBC\x8B\xE6\x9A\xAB\xE5\x81\x9C\xEF\xBC\x89"},
    {"Select (- World Map)",
     "Select\xEF\xBC\x88\xEF\xBC\x8D\xE4\xB8\x96\xE7\x95\x8C\xE5\x9C\xB0\xE5\x9C\x96\xEF\xBC\x89"},
};

template <size_t N>
[[nodiscard]] constexpr const char* FindNsmb2Ui(const Nsmb2UiPair (&table)[N],
                                                std::string_view key) noexcept {
    for (const Nsmb2UiPair& entry : table) {
        if (entry.Key == key) {
            return entry.Value;
        }
    }
    return nullptr;
}

} // namespace detail

[[nodiscard]] inline const char* TranslateNsmb2UiText(std::string_view enText,
                                                      std::string_view langCode) noexcept {
    if (enText.empty() || langCode.empty() || langCode == "en") {
        return nullptr;
    }
    if (langCode == "de") return detail::FindNsmb2Ui(detail::kNsmb2Ui_de, enText);
    if (langCode == "fr") return detail::FindNsmb2Ui(detail::kNsmb2Ui_fr, enText);
    if (langCode == "es") return detail::FindNsmb2Ui(detail::kNsmb2Ui_es, enText);
    if (langCode == "it") return detail::FindNsmb2Ui(detail::kNsmb2Ui_it, enText);
    if (langCode == "nl") return detail::FindNsmb2Ui(detail::kNsmb2Ui_nl, enText);
    if (langCode == "pt") return detail::FindNsmb2Ui(detail::kNsmb2Ui_pt, enText);
    if (langCode == "ru") return detail::FindNsmb2Ui(detail::kNsmb2Ui_ru, enText);
    if (langCode == "ja") return detail::FindNsmb2Ui(detail::kNsmb2Ui_ja, enText);
    if (langCode == "ko") return detail::FindNsmb2Ui(detail::kNsmb2Ui_ko, enText);
    if (langCode == "zh-Hans") return detail::FindNsmb2Ui(detail::kNsmb2Ui_zh_Hans, enText);
    if (langCode == "zh-Hant") return detail::FindNsmb2Ui(detail::kNsmb2Ui_zh_Hant, enText);
    return nullptr;
}

} // namespace StarboardTitle
