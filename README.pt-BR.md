# Super Mario Advance: port nativo para PC

**[Read in English](README.md)**

Um port nativo para Windows do *Super Mario Advance* (Game Boy Advance), feito por recompilação estática, com tela larga, som melhor, tradução para o português e multiplayer online de 2 a 4 jogadores. **O launcher monta o jogo no seu próprio PC, sem internet, a partir dos seus arquivos.**

> **Não existe jogo dentro do download.** Nem ROM, nem BIOS, nem hack, nem programa feito a partir deles. Você usa as suas próprias cópias, e ninguém aqui pode fornecê-las. Este é um projeto de fã, gratuito e sem fins lucrativos. Não tem afiliação, patrocínio nem apoio da Nintendo.

![O launcher pedindo a ROM e a BIOS](docs/launcher-pt.png)

## Imagens do jogo

| ![Fase 1-1 em tela larga](docs/game-world-1-1.png) | ![A roleta da Chance Bônus](docs/game-bonus-chance.png) |
|:---:|:---:|
| Fase 1-1 na tela Enhanced | Chance Bônus |

## Recursos

- **Programa nativo**: 60 quadros por segundo no ritmo da sua tela, com um modo opcional de 59,73 Hz para monitores com VRR.
- **Tela Enhanced**: tela larga de 320 x 180, que mostra mais da fase. A tela original de 240 x 160 fica a um clique.
- **Som melhor**: música misturada em 16 bits na taxa da sua placa de som, ou o som original, se você preferir.
- **Preparado no seu PC**: o pacote traz o launcher, o recompilador e um pequeno compilador portátil. Não precisa de internet, de instalação nem de ferramentas de programação.
- **Cores da tela**: cores puras (Raw) ou a aparência de cada tela do Game Boy Advance (sem luz, SP com luz frontal, SP com luz de fundo) e uma clássica. A troca é no launcher ou no menu do `ESC`.
- **Status no Discord**: mostra a fase, o personagem, as vidas e os pontos, ou a sua partida multiplayer. Dá para desligar no launcher.
- **Mod opcional**: jogue o original ou, se você tiver, o jogo com um mod baixado por você. Cada um é preparado uma vez só, e a troca é com um clique.
- **Dois idiomas**: launcher e jogo em português do Brasil ou inglês. A troca é com um clique.
- **Multiplayer de 2 a 4 jogadores**, cada um no seu PC: modos Classic e Battle, na rede local ou pela Internet com um código de sala. Usa rollback, então os seus botões respondem rápido mesmo numa conexão de verdade.
- **Partidas criptografadas**: toda partida é criptografada de ponta a ponta com libsodium e CPace. Se a negociação segura falhar, a conexão é recusada; não existe modo sem criptografia.

## Como jogar

Você precisa do Windows 10 ou 11 (64 bits), de uma placa de vídeo com OpenGL 3.0 ou mais novo e de dois arquivos seus:

| Arquivo | Versão exata | Tamanho | SHA-256 |
|---|---|---|---|
| ROM | *Super Mario Advance (USA, Europe)*, `.gba` limpa, sem modificações | 4.194.304 bytes | `d29dec02caacbf449e2a93c6042258b0669542e102eb0e6fd0eb92a5411e0244` |
| BIOS | BIOS do Game Boy Advance, `gba_bios.bin` | 16.384 bytes | `fd2547724b505f487e6dcb29ec2ecff3af35a841a77ab2e85fd87350abd36570` |

1. Extraia a pasta inteira em um lugar onde você possa gravar e abra `Super Mario Advance.exe`.
2. Escolha a sua ROM e a sua BIOS. Cada uma ganha uma marca verde quando é o arquivo certo. Quando não é, o launcher diz o que há de errado com ela.
3. Opcional: escolha um mod (veja abaixo).
4. Aperte **PREPARAR**. O launcher confere os arquivos, traduz o jogo e o compila, com uma barra de progresso. Isso acontece **uma vez só**: cerca de 5 minutos em um PC rápido de seis núcleos, e uma estimativa de 10 a 30 minutos em um PC simples. Dá para cancelar quando quiser.
5. O botão **JOGAR** é liberado. Daí em diante o jogo abre na hora.

Ele só é preparado de novo quando algo muda: outra versão do port, ou a primeira vez que você liga um mod. Se algo falhar, o launcher avisa e deixa os detalhes em `local/prepare-log.txt`.

Os jogos salvos ficam na pasta `saves`. `ESC` abre o menu do jogo, em português ou inglês.

### Mod (opcional)

Nenhum mod está incluído. **É recomendado o uso deste hack:** <https://www.romhacking.net/hacks/10314/> (*SNES Restoration*, de Yutuz). Baixe na página dele e escolha o arquivo na linha **MOD** do launcher, tanto o `.zip` do jeito que vem quanto o `.bps` de dentro dele. O launcher reconhece o arquivo pelo SHA-256:

`930d3a9a574581931258f5c92580c56b96edf54e7e304d140f03ca211ed76b7f` (`SMAFIXMUSIC.bps`)

Continue usando a ROM **limpa**: o mod é aplicado numa cópia na memória, e o seu arquivo nunca é alterado. Dá para desligar ou remover o mod quando quiser. Tela larga, som, tradução, jogos salvos e multiplayer funcionam dos dois jeitos.

### Status no Discord

Se o Discord estiver aberto no mesmo PC, o seu perfil pode mostrar o que você está jogando. O jogo conversa só com esse programa, dentro do seu computador, e não fala com nenhum servidor. Ele envia o jogo e o mod em uso, a fase, o personagem, as vidas, os pontos, o tempo de jogo e, no multiplayer, o modo e o número de jogadores. Nunca envia nomes de arquivos, nomes de jogadores, códigos de sala nem endereços. Para desligar, deixe **Mostrar no Discord** em **Desligado** no launcher.

### Se o seu antivírus reclamar

Os programas do pacote não têm assinatura digital, porque o certificado é pago, e programas novos sem assinatura às vezes recebem um alerta de "aprendizado de máquina" por engano. Eles são a saída comum do compilador, sem compactador. Você pode comparar o seu download com o `SHA256SUMS.txt` ou compilar tudo com os passos abaixo. Não desligue o seu antivírus.

Não peça ROM nem BIOS nas issues. Esses pedidos são fechados.

## Multiplayer e a sua privacidade

- Todos precisam da **mesma versão** do port e do **mesmo modo**: todos com a ROM original, ou todos com o mod. O launcher confere isso antes da partida e diz o que está diferente.
- Cada PC roda os consoles de todos da partida, então 4 jogadores pedem mais do computador do que 2. Um PC simples pode ficar abaixo de 60 quadros por segundo com 4.
- As partidas são **ponto a ponto**: os computadores dos jogadores conversam direto entre si. **As pessoas da sua sala conseguem ver o seu endereço IP**, e você vê o delas. A criptografia protege o conteúdo da partida, não o seu endereço. Pela Internet, jogue com quem você confia.
- **O código da sala contém o endereço de quem criou a sala** e a chave para entrar. Envie em particular e não publique.
- **Escolha uma senha para a sala** em redes compartilhadas, como escolas, hotéis e cafés, e mande a senha separada do código.
- Para descobrir o seu endereço público, o modo Internet consulta um servidor STUN público (o do Google e depois o da Cloudflare). Eles veem o seu IP, como qualquer site. Nada é enviado aos autores deste projeto, e o modo de rede local não fala com nenhum servidor.
- As salas usam a porta UDP 7777, e a lista da rede local usa a porta UDP 48777. O port nunca abre nada no seu roteador. Algumas redes móveis e de empresas bloqueiam conexões diretas, e não há servidor intermediário para elas.

## Como compilar

Instale o [MSYS2](https://www.msys2.org/), abra o terminal **MSYS2 UCRT64** e rode:

```sh
pacman -S --needed git mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,python,sdl2-compat,sdl3,zlib}
```

Depois, na pasta do projeto:

```sh
python tools/build.py            # launcher, motor e recompilador. Não precisa de ROM nem de BIOS
python tools/package.py          # dist/: o pacote offline, o .zip e o SHA256SUMS.txt
```

O arquivo `launcher/discord_app_id.txt` guarda o número público do aplicativo do Discord que dá nome ao jogo. Com o arquivo vazio, o status simplesmente não aparece.

É o mesmo que o [GitHub Actions faz](.github/workflows/release.yml), e o resultado é o pacote completo que os jogadores baixam.

### O que é nosso e o que vem da sua ROM

| Parte | Onde | Está neste repositório? |
|---|---|---|
| Código do port, ganchos, tradução, ferramentas | `src/`, `tools/` | Sim |
| Recompilador, motor, rede, launcher | `engine/`, `recomp-ui/` | Sim, veja [UPSTREAM.md](UPSTREAM.md) |
| Imagens do launcher e ícone do programa | `launcher/`, `src/programa.ico`, desenhados por `tools/art.py` | Sim, desenhos originais |
| Compilador portátil | GCC e GNU binutils, tirados do MSYS2 por `tools/compilador.py` | Não, só no pacote |
| Endereços dentro do jogo | `game.toml`, `src/traducao_dados.h` | Sim: posições e as nossas diferenças, sem trechos da ROM |
| Código do jogo e da BIOS traduzido | `local/`, no PC do jogador | **Não.** O launcher o cria ali, a partir dos arquivos do próprio jogador |
| ROM, BIOS e mods | onde o jogador os guarda | **Nunca** |

O que o launcher deixa na pasta `local` é derivado da sua ROM e da sua BIOS. Não compartilhe essa pasta.

`python tools/audit.py CAMINHO` procura, numa pasta, num zip ou no repositório com todo o seu histórico, arquivos ou trechos de ROM, BIOS e mods, saves, programas compactados e caminhos pessoais.

## Créditos

- **[NullBeans67](https://github.com/NullBeans67)**, que criou este port: ideia, direção, escolhas de design e testes
- **gbarecomp**, o recompilador e motor, de Matthew Stanley e colaboradores
- Todos os citados em [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md)

## Licença

O projeto está sob a [PolyForm Noncommercial License 1.0.0](LICENSE), a licença do motor em que ele é feito. Você pode usar, estudar, modificar e compartilhar para qualquer fim **não comercial**. Por causa desse limite, o código é aberto para consulta e uso, mas não é "open source" na definição da OSI. Algumas partes têm termos mais permissivos; [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) diz quais.

## Aviso legal

*Super Mario Advance*, Mario, Game Boy Advance e todos os nomes e personagens relacionados pertencem à Nintendo. São citados apenas para dizer com o que este programa funciona. O projeto é gratuito, não gera receita e não contém ROM, BIOS, trechos delas nem programa feito a partir delas. O mod recomendado é obra do seu autor, não está incluído aqui e não faz parte deste projeto. Você é responsável por usar cópias que tenha o direito legal de usar.

Se você tem direitos sobre algo daqui e quer que seja mudado ou retirado, abra uma issue.
