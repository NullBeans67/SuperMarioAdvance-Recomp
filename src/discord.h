#pragma once

#include "discord_presence.h"

// O que aparece no Discord do jogador: fase, personagem, vidas e pontos, ou a partida em rede.
// So le a memoria do console deste jogador; nunca escreve nela.
namespace discord {

// Numero publico do aplicativo no Discord, de assets/discord_app_id.txt. Vazio: recurso desligado.
const char* aplicativo();
void usa_mod(bool mod);
bool descreve(const gbarecomp::GamePresenceInput& in, gbarecomp::GamePresence& p);

}
