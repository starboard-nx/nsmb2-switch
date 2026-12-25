#pragma once

// Localized Settings UI strings for New Super Mario Bros. 2 (pure ASCII UTF-8
// escapes so source files stay strictly 7-bit ASCII).

#include "starboard_title_ui_i18n.h"

#include <string_view>

namespace StarboardTitle {

namespace detail {

inline constexpr StarboardCtr::TitleUiTranslationEntry kNsmb2Ui_de[] = {
    {"Two-player co-op", "2-Spieler-Koop"},
    {"Mario & Luigi local co-op (connect 2 controllers via Co-op Play)",
     "Mario & Luigi lokaler Koop (2 Controller \xC3\xBC""ber Koop verbinden)"},
    {"A (Jump)", "A (Springen)"},
    {"B (Jump)", "B (Springen)"},
    {"X (Run / Fire)", "X (Rennen / Feuer)"},
    {"Y (Run / Fire)", "Y (Rennen / Feuer)"},
    {"L (Spin / World Prev)", "L (Drehen / Vorh. Welt)"},
    {"R (Spin / World Next)", "R (Drehen / N\xC3\xA4""chste Welt)"},
    {"ZL (Ground Pound / Crouch)", "ZL (Stampfattacke / Ducken)"},
    {"ZR (Spin / World Next)", "ZR (Drehen / N\xC3\xA4""chste Welt)"},
    {"Start (+ Pause)", "Start (+ Pause)"},
    {"Select (- Reserve Item / Map)", "Select (- Reserve-Item / Karte)"},
    {"Add Player 2", "Spieler 2 hinzuf\xC3\xBC""gen"},
    {"Remove Player 2", "Spieler 2 entfernen"},
};

inline constexpr StarboardCtr::TitleUiTranslationEntry kNsmb2Ui_fr[] = {
    {"Two-player co-op", "Coop \xC3\xA0 2 joueurs"},
    {"Mario & Luigi local co-op (connect 2 controllers via Co-op Play)",
     "Coop locale Mario & Luigi (connectez 2 manettes via Coop)"},
    {"A (Jump)", "A (Sauter)"},
    {"B (Jump)", "B (Sauter)"},
    {"X (Run / Fire)", "X (Courir / Feu)"},
    {"Y (Run / Fire)", "Y (Courir / Feu)"},
    {"L (Spin / World Prev)", "L (Tournoiement / Monde pr\xC3\xA9""c.)"},
    {"R (Spin / World Next)", "R (Tournoiement / Monde suiv.)"},
    {"ZL (Ground Pound / Crouch)", "ZL (Charge au sol / S'accroupir)"},
    {"ZR (Spin / World Next)", "ZR (Tournoiement / Monde suiv.)"},
    {"Start (+ Pause)", "Start (+ Pause)"},
    {"Select (- Reserve Item / Map)", "Select (- Objet / Carte)"},
    {"Add Player 2", "Ajouter Joueur 2"},
    {"Remove Player 2", "Retirer Joueur 2"},
};

inline constexpr StarboardCtr::TitleUiTranslationEntry kNsmb2Ui_es[] = {
    {"Two-player co-op", "Cooperativo (2 jugadores)"},
    {"Mario & Luigi local co-op (connect 2 controllers via Co-op Play)",
     "Cooperativo local Mario y Luigi (conecta 2 mandos en Cooperativo)"},
    {"A (Jump)", "A (Saltar)"},
    {"B (Jump)", "B (Saltar)"},
    {"X (Run / Fire)", "X (Correr / Fuego)"},
    {"Y (Run / Fire)", "Y (Correr / Fuego)"},
    {"L (Spin / World Prev)", "L (Giro / Mundo ant.)"},
    {"R (Spin / World Next)", "R (Giro / Mundo sig.)"},
    {"ZL (Ground Pound / Crouch)", "ZL (Salto bomba / Agacharse)"},
    {"ZR (Spin / World Next)", "ZR (Giro / Mundo sig.)"},
    {"Start (+ Pause)", "Start (+ Pausa)"},
    {"Select (- Reserve Item / Map)", "Select (- Reserva / Mapa)"},
    {"Add Player 2", "A\xC3\xB1""adir Jugador 2"},
    {"Remove Player 2", "Quitar Jugador 2"},
};

inline constexpr StarboardCtr::TitleUiTranslationEntry kNsmb2Ui_it[] = {
    {"Two-player co-op", "Cooperativa 2 giocatori"},
    {"Mario & Luigi local co-op (connect 2 controllers via Co-op Play)",
     "Co-op locale Mario e Luigi (collega 2 controller in Co-op)"},
    {"A (Jump)", "A (Salta)"},
    {"B (Jump)", "B (Salta)"},
    {"X (Run / Fire)", "X (Corri / Fuoco)"},
    {"Y (Run / Fire)", "Y (Corri / Fuoco)"},
    {"L (Spin / World Prev)", "L (Piroetta / Mondo prec.)"},
    {"R (Spin / World Next)", "R (Piroetta / Mondo succ.)"},
    {"ZL (Ground Pound / Crouch)", "ZL (Schianto / Accovacciati)"},
    {"ZR (Spin / World Next)", "ZR (Piroetta / Mondo succ.)"},
    {"Start (+ Pause)", "Start (+ Pausa)"},
    {"Select (- Reserve Item / Map)", "Select (- Riserva / Mappa)"},
    {"Add Player 2", "Aggiungi Giocatore 2"},
    {"Remove Player 2", "Rimuovi Giocatore 2"},
};

inline constexpr StarboardCtr::TitleUiTranslationEntry kNsmb2Ui_nl[] = {
    {"Two-player co-op", "Co-op voor 2 spelers"},
    {"Mario & Luigi local co-op (connect 2 controllers via Co-op Play)",
     "Lokale co-op Mario & Luigi (koppel 2 controllers via Co-op)"},
    {"A (Jump)", "A (Springen)"},
    {"B (Jump)", "B (Springen)"},
    {"X (Run / Fire)", "X (Rennen / Vuur)"},
    {"Y (Run / Fire)", "Y (Rennen / Vuur)"},
    {"L (Spin / World Prev)", "L (Draai / Vorige wereld)"},
    {"R (Spin / World Next)", "R (Draai / Volgende wereld)"},
    {"ZL (Ground Pound / Crouch)", "ZL (Grondstamp / Bukken)"},
    {"ZR (Spin / World Next)", "ZR (Draai / Volgende wereld)"},
    {"Start (+ Pause)", "Start (+ Pauze)"},
    {"Select (- Reserve Item / Map)", "Select (- Reserve-item / Kaart)"},
    {"Add Player 2", "Speler 2 toevoegen"},
    {"Remove Player 2", "Speler 2 verwijderen"},
};

inline constexpr StarboardCtr::TitleUiTranslationEntry kNsmb2Ui_pt[] = {
    {"Two-player co-op", "Cooperativo (2 jogadores)"},
    {"Mario & Luigi local co-op (connect 2 controllers via Co-op Play)",
     "Co-op local Mario e Luigi (ligue 2 comandos em Cooperativo)"},
    {"A (Jump)", "A (Saltar)"},
    {"B (Jump)", "B (Saltar)"},
    {"X (Run / Fire)", "X (Correr / Fogo)"},
    {"Y (Run / Fire)", "Y (Correr / Fogo)"},
    {"L (Spin / World Prev)", "L (Giro / Mundo ant.)"},
    {"R (Spin / World Next)", "R (Giro / Mundo seg.)"},
    {"ZL (Ground Pound / Crouch)", "ZL (Golpe no ch\xC3\xA3o / Agachar)"},
    {"ZR (Spin / World Next)", "ZR (Giro / Mundo seg.)"},
    {"Start (+ Pause)", "Start (+ Pausa)"},
    {"Select (- Reserve Item / Map)", "Select (- Reserva / Mapa)"},
    {"Add Player 2", "Adicionar Jogador 2"},
    {"Remove Player 2", "Remover Jogador 2"},
};

inline constexpr StarboardCtr::TitleUiTranslationEntry kNsmb2Ui_ru[] = {
    {"Two-player co-op",
     "\xD0\x9A\xD0\xBE\xD0\xBE\xD0\xBF\xD0\xB5\xD1\x80\xD0\xB0\xD1\x82\xD0\xB8\xD0\xB2 \xD0\xBD\xD0\xB0 \xD0\xB4\xD0\xB2\xD0\xBE\xD0\xB8\xD1\x85"},
    {"Mario & Luigi local co-op (connect 2 controllers via Co-op Play)",
     "\xD0\x9B\xD0\xBE\xD0\xBA\xD0\xB0\xD0\xBB\xD1\x8C\xD0\xBD\xD1\x8B\xD0\xB9 \xD0\xBA\xD0\xBE\xD0\xBE\xD0\xBF\xD0\xB5\xD1\x80\xD0\xB0\xD1\x82\xD0\xB8\xD0\xB2 \xD0\x9C\xD0\xB0\xD1\x80\xD0\xB8\xD0\xBE \xD0\xB8 \xD0\x9B\xD1\x83\xD0\xB8\xD0\xB4\xD0\xB6\xD0\xB8"},
    {"A (Jump)", "A (\xD0\x9F\xD1\x80\xD1\x8B\xD0\xB6\xD0\xBE\xD0\xBA)"},
    {"B (Jump)", "B (\xD0\x9F\xD1\x80\xD1\x8B\xD0\xB6\xD0\xBE\xD0\xBA)"},
    {"X (Run / Fire)", "X (\xD0\x91\xD0\xB5\xD0\xB3 / \xD0\x9E\xD0\xB3\xD0\xBE\xD0\xBD\xD1\x8C)"},
    {"Y (Run / Fire)", "Y (\xD0\x91\xD0\xB5\xD0\xB3 / \xD0\x9E\xD0\xB3\xD0\xBE\xD0\xBD\xD1\x8C)"},
    {"L (Spin / World Prev)",
     "L (\xD0\x92\xD1\x80\xD0\xB0\xD1\x89\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5 / \xD0\x9F\xD1\x80\xD0\xB5\xD0\xB4. \xD0\xBC\xD0\xB8\xD1\x80)"},
    {"R (Spin / World Next)",
     "R (\xD0\x92\xD1\x80\xD0\xB0\xD1\x89\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5 / \xD0\xA1\xD0\xBB\xD0\xB5\xD0\xB4. \xD0\xBC\xD0\xB8\xD1\x80)"},
    {"ZL (Ground Pound / Crouch)",
     "ZL (\xD0\xA3\xD0\xB4\xD0\xB0\xD1\x80 \xD0\xBE \xD0\xB7\xD0\xB5\xD0\xBC\xD0\xBB\xD1\x8E / \xD0\x9F\xD1\x80\xD0\xB8\xD1\x81\xD0\xB5\xD1\x81\xD1\x82\xD1\x8C)"},
    {"ZR (Spin / World Next)",
     "ZR (\xD0\x92\xD1\x80\xD0\xB0\xD1\x89\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5 / \xD0\xA1\xD0\xBB\xD0\xB5\xD0\xB4. \xD0\xBC\xD0\xB8\xD1\x80)"},
    {"Start (+ Pause)", "Start (+ \xD0\x9F\xD0\xB0\xD1\x83\xD0\xB7\xD0\xB0)"},
    {"Select (- Reserve Item / Map)",
     "Select (- \xD0\x9F\xD1\x80\xD0\xB5\xD0\xB4\xD0\xBC\xD0\xB5\xD1\x82 / \xD0\x9A\xD0\xB0\xD1\x80\xD1\x82\xD0\xB0)"},
    {"Add Player 2",
     "\xD0\x94\xD0\xBE\xD0\xB1\xD0\xB0\xD0\xB2\xD0\xB8\xD1\x82\xD1\x8C \xD0\xB8\xD0\xB3\xD1\x80\xD0\xBE\xD0\xBA\xD0\xB0 2"},
    {"Remove Player 2",
     "\xD0\xA3\xD0\xB1\xD1\x80\xD0\xB0\xD1\x82\xD1\x8C \xD0\xB8\xD0\xB3\xD1\x80\xD0\xBE\xD0\xBA\xD0\xB0 2"},
};

inline constexpr StarboardCtr::TitleUiTranslationEntry kNsmb2Ui_ja[] = {
    {"Two-player co-op", "2\xE4\xBA\xBA\xE5\x8D\x94\xE5\x8A\x9B\xE3\x83\x97\xE3\x83\xAC\xE3\x82\xA4"},
    {"Mario & Luigi local co-op (connect 2 controllers via Co-op Play)",
     "\xE3\x83\x9E\xE3\x83\xAA\xE3\x82\xAA\xEF\xBC\x86\xE3\x83\xAB\xE3\x82\xA4\xE3\x83\xBC\xE3\x82\xB8""2\xE4\xBA\xBA\xE5\x8D\x94\xE5\x8A\x9B\xE3\x83\x97\xE3\x83\xAC\xE3\x82\xA4"},
    {"A (Jump)", "A\xEF\xBC\x88\xE3\x82\xB8\xE3\x83\xA3\xE3\x83\xB3\xE3\x83\x97\xEF\xBC\x89"},
    {"B (Jump)", "B\xEF\xBC\x88\xE3\x82\xB8\xE3\x83\xA3\xE3\x83\xB3\xE3\x83\x97\xEF\xBC\x89"},
    {"X (Run / Fire)",
     "X\xEF\xBC\x88\xE3\x83\x80\xE3\x83\x83\xE3\x82\xB7\xE3\x83\xA5\xEF\xBC\x8F\xE3\x83\x95\xE3\x82\xA1\xE3\x82\xA4\xE3\x82\xA2\xEF\xBC\x89"},
    {"Y (Run / Fire)",
     "Y\xEF\xBC\x88\xE3\x83\x80\xE3\x83\x83\xE3\x82\xB7\xE3\x83\xA5\xEF\xBC\x8F\xE3\x83\x95\xE3\x82\xA1\xE3\x82\xA4\xE3\x82\xA2\xEF\xBC\x89"},
    {"L (Spin / World Prev)",
     "L\xEF\xBC\x88\xE3\x82\xB9\xE3\x83\x94\xE3\x83\xB3\xEF\xBC\x8F\xE5\x89\x8D\xE3\x81\xAE\xE3\x83\xAF\xE3\x83\xBC\xE3\x83\xAB\xE3\x83\x89\xEF\xBC\x89"},
    {"R (Spin / World Next)",
     "R\xEF\xBC\x88\xE3\x82\xB9\xE3\x83\x94\xE3\x83\xB3\xEF\xBC\x8F\xE6\xAC\xA1\xE3\x81\xAE\xE3\x83\xAF\xE3\x83\xBC\xE3\x83\xAB\xE3\x83\x89\xEF\xBC\x89"},
    {"ZL (Ground Pound / Crouch)",
     "ZL\xEF\xBC\x88\xE3\x83\x92\xE3\x83\x83\xE3\x83\x97\xE3\x83\x89\xE3\x83\xAD\xE3\x83\x83\xE3\x83\x97\xEF\xBC\x8F\xE3\x81\x97\xE3\x82\x83\xE3\x81\x8C\xE3\x82\x80\xEF\xBC\x89"},
    {"ZR (Spin / World Next)",
     "ZR\xEF\xBC\x88\xE3\x82\xB9\xE3\x83\x94\xE3\x83\xB3\xEF\xBC\x8F\xE6\xAC\xA1\xE3\x81\xAE\xE3\x83\xAF\xE3\x83\xBC\xE3\x83\xAB\xE3\x83\x89\xEF\xBC\x89"},
    {"Start (+ Pause)", "Start\xEF\xBC\x88\xEF\xBC\x8B\xE3\x83\x9D\xE3\x83\xBC\xE3\x82\xBA\xEF\xBC\x89"},
    {"Select (- Reserve Item / Map)",
     "Select\xEF\xBC\x88\xEF\xBC\x8D\xE3\x82\xB9\xE3\x83\x88\xE3\x83\x83\xE3\x82\xAF\xEF\xBC\x8F\xE3\x83\x9E\xE3\x83\x83\xE3\x83\x97\xEF\xBC\x89"},
    {"Add Player 2",
     "2P\xE3\x82\x92\xE5\x8F\x82\xE5\x8A\xA0\xE3\x81\x95\xE3\x81\x9B\xE3\x82\x8B"},
    {"Remove Player 2",
     "2P\xE3\x82\x92\xE5\xA4\x96\xE3\x81\x99"},
};

inline constexpr StarboardCtr::TitleUiTranslationEntry kNsmb2Ui_ko[] = {
    {"Two-player co-op", "2\xEC\x9D\xB8 \xED\x98\x91\xEB\x8F\x99 \xED\x94\x8C\xEB\xA0\x88\xEC\x9D\xB4"},
    {"Mario & Luigi local co-op (connect 2 controllers via Co-op Play)",
     "\xEB\xA7\x88\xEB\xA6\xAC\xEC\x98\xA4 & \xEB\xA3\xA8\xEC\x9D\xB4\xEC\xA7\x80 2\xEC\x9D\xB8 \xED\x98\x91\xEB\x8F\x99"},
    {"A (Jump)", "A (\xEC\xA0\x90\xED\x94\x84)"},
    {"B (Jump)", "B (\xEC\xA0\x90\xED\x94\x84)"},
    {"X (Run / Fire)", "X (\xEB\x8C\x80\xEC\x8B\x9C / \xED\x8C\x8C\xEC\x9D\xB4\xEC\x96\xB4)"},
    {"Y (Run / Fire)", "Y (\xEB\x8C\x80\xEC\x8B\x9C / \xED\x8C\x8C\xEC\x9D\xB4\xEC\x96\xB4)"},
    {"L (Spin / World Prev)",
     "L (\xEC\x8A\xA4\xED\x95\x80 / \xEC\x9D\xB4\xEC\xA0\x84 \xEC\x9B\x94\xEB\x93\x9C)"},
    {"R (Spin / World Next)",
     "R (\xEC\x8A\xA4\xED\x95\x80 / \xEB\x8B\xA4\xEC\x9D\x8C \xEC\x9B\x94\xEB\x93\x9C)"},
    {"ZL (Ground Pound / Crouch)", "ZL (\xED\x9E\x99\xEB\x93\x9C\xEB\xA1\xAD / \xEC\x95\x89\xEA\xB8\xB0)"},
    {"ZR (Spin / World Next)",
     "ZR (\xEC\x8A\xA4\xED\x95\x80 / \xEB\x8B\xA4\xEC\x9D\x8C \xEC\x9B\x94\xEB\x93\x9C)"},
    {"Start (+ Pause)", "Start (+ \xEC\x9D\xBC\xEC\x8B\x9C \xEC\xA0\x95\xEC\xA7\x80)"},
    {"Select (- Reserve Item / Map)", "Select (- \xEC\x8A\xA4\xED\x86\xA1 / \xEB\xA7\xB5)"},
    {"Add Player 2",
     "\xED\x94\x8C\xEB\xA0\x88\xEC\x9D\xB4\xEC\x96\xB4 2 \xEC\xB6\x94\xEA\xB0\x80"},
    {"Remove Player 2",
     "\xED\x94\x8C\xEB\xA0\x88\xEC\x9D\xB4\xEC\x96\xB4 2 \xEC\xA0\x9C\xEA\xB1\xB0"},
};

inline constexpr StarboardCtr::TitleUiTranslationEntry kNsmb2Ui_zh_Hans[] = {
    {"Two-player co-op", "\xE5\x8F\x8C\xE4\xBA\xBA\xE5\x90\x88\xE4\xBD\x9C\xE6\xA8\xA1\xE5\xBC\x8F"},
    {"Mario & Luigi local co-op (connect 2 controllers via Co-op Play)",
     "\xE9\xA9\xAC\xE5\x8A\x9B\xE6\xAC\xA7\xE4\xB8\x8E\xE8\xB7\xAF\xE6\x98\x93\xE5\x90\x89\xE6\x9C\xAC\xE5\x9C\xB0\xE5\x90\x88\xE4\xBD\x9C"},
    {"A (Jump)", "A\xEF\xBC\x88\xE8\xB7\xB3\xE8\xB7\x83\xEF\xBC\x89"},
    {"B (Jump)", "B\xEF\xBC\x88\xE8\xB7\xB3\xE8\xB7\x83\xEF\xBC\x89"},
    {"X (Run / Fire)", "X\xEF\xBC\x88\xE5\x8A\xA0\xE9\x80\x9F\xEF\xBC\x8F\xE7\x81\xAB\xE7\x90\x83\xEF\xBC\x89"},
    {"Y (Run / Fire)", "Y\xEF\xBC\x88\xE5\x8A\xA0\xE9\x80\x9F\xEF\xBC\x8F\xE7\x81\xAB\xE7\x90\x83\xEF\xBC\x89"},
    {"L (Spin / World Prev)",
     "L\xEF\xBC\x88\xE6\x97\x8B\xE8\xBD\xAC\xEF\xBC\x8F\xE4\xB8\x8A\xE4\xB8\x80\xE4\xB8\x96\xE7\x95\x8C\xEF\xBC\x89"},
    {"R (Spin / World Next)",
     "R\xEF\xBC\x88\xE6\x97\x8B\xE8\xBD\xAC\xEF\xBC\x8F\xE4\xB8\x8B\xE4\xB8\x80\xE4\xB8\x96\xE7\x95\x8C\xEF\xBC\x89"},
    {"ZL (Ground Pound / Crouch)",
     "ZL\xEF\xBC\x88\xE8\x87\x80\xE9\x83\xA8\xE6\x92\x9E\xE5\x9C\xB0\xEF\xBC\x8F\xE4\xB8\x8B\xE8\xB9\xB2\xEF\xBC\x89"},
    {"ZR (Spin / World Next)",
     "ZR\xEF\xBC\x88\xE6\x97\x8B\xE8\xBD\xAC\xEF\xBC\x8F\xE4\xB8\x8B\xE4\xB8\x80\xE4\xB8\x96\xE7\x95\x8C\xEF\xBC\x89"},
    {"Start (+ Pause)", "Start\xEF\xBC\x88\xEF\xBC\x8B\xE6\x9A\x82\xE5\x81\x9C\xEF\xBC\x89"},
    {"Select (- Reserve Item / Map)",
     "Select\xEF\xBC\x88\xEF\xBC\x8D\xE5\x82\xA8\xE5\xA4\x87\xE9\x81\x93\xE5\x85\xB7\xEF\xBC\x8F\xE5\x9C\xB0\xE5\x9B\xBE\xEF\xBC\x89"},
    {"Add Player 2",
     "\xE6\xB7\xBB\xE5\x8A\xA0\xE7\x8E\xA9\xE5\xAE\xB6 2"},
    {"Remove Player 2",
     "\xE7\xA7\xBB\xE9\x99\xA4\xE7\x8E\xA9\xE5\xAE\xB6 2"},
};

inline constexpr StarboardCtr::TitleUiTranslationEntry kNsmb2Ui_zh_Hant[] = {
    {"Two-player co-op", "\xE9\x9B\x99\xE4\xBA\xBA\xE5\x90\x88\xE4\xBD\x9C\xE6\xA8\xA1\xE5\xBC\x8F"},
    {"Mario & Luigi local co-op (connect 2 controllers via Co-op Play)",
     "\xE7\x91\xAA\xE5\x88\xA9\xE6\xAD\x90\xE8\x88\x87\xE8\xB7\xAF\xE6\x98\x93\xE5\x90\x89\xE6\x9C\xAC\xE6\xA9\x9F\xE5\x90\x88\xE4\xBD\x9C"},
    {"A (Jump)", "A\xEF\xBC\x88\xE8\xB7\xB3\xE8\xBA\x8D\xEF\xBC\x89"},
    {"B (Jump)", "B\xEF\xBC\x88\xE8\xB7\xB3\xE8\xBA\x8D\xEF\xBC\x89"},
    {"X (Run / Fire)", "X\xEF\xBC\x88\xE8\xA1\x9D\xE5\x88\xBA\xEF\xBC\x8F\xE7\x81\xAB\xE7\x90\x83\xEF\xBC\x89"},
    {"Y (Run / Fire)", "Y\xEF\xBC\x88\xE8\xA1\x9D\xE5\x88\xBA\xEF\xBC\x8F\xE7\x81\xAB\xE7\x90\x83\xEF\xBC\x89"},
    {"L (Spin / World Prev)",
     "L\xEF\xBC\x88\xE6\x97\x8B\xE8\xBD\x89\xEF\xBC\x8F\xE4\xB8\x8A\xE5\x80\x8B\xE4\xB8\x96\xE7\x95\x8C\xEF\xBC\x89"},
    {"R (Spin / World Next)",
     "R\xEF\xBC\x88\xE6\x97\x8B\xE8\xBD\x89\xEF\xBC\x8F\xE4\xB8\x8B\xE5\x80\x8B\xE4\xB8\x96\xE7\x95\x8C\xEF\xBC\x89"},
    {"ZL (Ground Pound / Crouch)",
     "ZL\xEF\xBC\x88\xE8\x87\x80\xE9\x83\xA8\xE6\x92\x9E\xE5\x9C\xB0\xEF\xBC\x8F\xE8\xB9\xB2\xE4\xB8\x8B\xEF\xBC\x89"},
    {"ZR (Spin / World Next)",
     "ZR\xEF\xBC\x88\xE6\x97\x8B\xE8\xBD\x89\xEF\xBC\x8F\xE4\xB8\x8B\xE5\x80\x8B\xE4\xB8\x96\xE7\x95\x8C\xEF\xBC\x89"},
    {"Start (+ Pause)", "Start\xEF\xBC\x88\xEF\xBC\x8B\xE6\x9A\xAB\xE5\x81\x9C\xEF\xBC\x89"},
    {"Select (- Reserve Item / Map)",
     "Select\xEF\xBC\x88\xEF\xBC\x8D\xE5\x84\xB2\xE5\x82\x99\xE9\x81\x93\xE5\x85\xB7\xEF\xBC\x8F\xE5\x9C\xB0\xE5\x9C\x96\xEF\xBC\x89"},
    {"Add Player 2",
     "\xE6\x96\xB0\xE5\xA2\x9E\xE7\x8E\xA9\xE5\xAE\xB6 2"},
    {"Remove Player 2",
     "\xE7\xA7\xBB\xE9\x99\xA4\xE7\x8E\xA9\xE5\xAE\xB6 2"},
};

inline constexpr StarboardCtr::TitleUiLanguageTables kNsmb2UiTables{
    .De = kNsmb2Ui_de,
    .Fr = kNsmb2Ui_fr,
    .Es = kNsmb2Ui_es,
    .It = kNsmb2Ui_it,
    .Nl = kNsmb2Ui_nl,
    .Pt = kNsmb2Ui_pt,
    .Ru = kNsmb2Ui_ru,
    .Ja = kNsmb2Ui_ja,
    .Ko = kNsmb2Ui_ko,
    .ZhHans = kNsmb2Ui_zh_Hans,
    .ZhHant = kNsmb2Ui_zh_Hant,
};

static_assert(StarboardCtr::ValidateTitleUiLanguageTables(kNsmb2UiTables, true),
              "NSMB2 UI translation tables must be non-empty and free of duplicate keys");

} // namespace detail

[[nodiscard]] inline const char* TranslateNsmb2UiText(std::string_view enText,
                                                      std::string_view langCode) noexcept {
    return StarboardCtr::LookupTitleUiText(enText, langCode, detail::kNsmb2UiTables);
}

} // namespace StarboardTitle
