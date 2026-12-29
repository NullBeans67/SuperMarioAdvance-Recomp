#pragma once

#include <cstddef>
#include <cstdint>

namespace gba { class GbaBus; }

// Textos do jogo em portugues do Brasil. So muda dados da copia da ROM em memoria,
// nunca arquivos; so duas funcoes do jogo sao trocadas: a que escreve COURSE CLEAR ! e a que
// escreve PRESS START no titulo do Mario Bros. Para desligar: "ligada = 0" em traducao.ini,
// ao lado do executavel (ou a variavel de ambiente SMA_TRADUCAO=0).
namespace traducao {

// Le a escolha. Chamada ao abrir a ROM, ou seja, depois do JOGAR no launcher.
void configura();

// Opcao do launcher: 0 = portugues, 1 = ingles. Fica na mesma chave "ligada".
int idioma();
void escolhe_idioma(int qual);

// No comeco de cada quadro. A primeira chamada aplica a traducao; "epoca" muda
// quando um estado salvo e carregado.
void quadro(gba::GbaBus& bus, uint64_t epoca);

// Escreve FASE COMPLETA! no lugar de COURSE CLEAR !. false: em ingles, o jogo escreve.
bool letreiro(gba::GbaBus& bus);

// Escreve APERTE START no titulo do Mario Bros., na altura y. false: o jogo escreve.
bool menu_multi(gba::GbaBus& bus);          // CLASSICO e BATALHA no menu do multijogador
bool aperte_start(gba::GbaBus& bus, uint8_t y);

// Partida em rede: cada jogador escolhe o proprio idioma. Cada PC simula os consoles de todos,
// entao os dois precisam da mesma ROM para o mesmo console: a escolha (1 = portugues) viaja
// com o save no comeco da partida e cada console aponta para uma das duas ROMs em memoria.
uint8_t opcao_da_rede();
// Devolve a ROM do idioma pedido e passa a decidir o idioma pela ROM de cada console.
const uint8_t* rom_da_rede(const uint8_t* original, size_t tamanho, bool portugues);

}
