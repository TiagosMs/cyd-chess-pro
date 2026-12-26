# Xadrez CYD Pro (`cyd-chess-pro`)

Jogo de xadrez completo em **PT-BR** para **ESP32 CYD (Cheap Yellow Display — ESP32-2432S028R 2-USB ST7789)**, baseado em [xXQuantumSmokeXx/xXCYD-ChessXx](https://github.com/xXQuantumSmokeXx/xXCYD-ChessXx) com overhaul de engine, interface zero-flicker, animações suaves e regras FIDE completas.

## Principais Melhorias

### Hardware & Display
- **Suporte nativo a ST7789 (CYD 2-USB):** corrige o bug do driver `ILI9341` que ativava `XMV` via `0xC0 0x23` no ST7789 (tela cortada/retrato) e configura `TFT_RGB_ORDER=BGR` + `TFT_INVERSION_OFF`.
- **Renderização zero-flicker:** cada casa (29×29), status, relógio e Eval Bar usam `TFT_eSprite` *offscreen* pré-alocados, eliminando `fillScreen()` durante a partida.
- **Animação suave de deslizamento:** peças do jogador e da IA (incluindo a torre no roque) deslizam com curva *ease-out* via compositor *offscreen* 56×56.
- **Auto-dim no backlight (PWM `GPIO 21`):** reduz o brilho suavemente após 2 min inativo e acorda no primeiro toque sem mover peça por acidente.
- **LED RGB integrado (`GPIO 4/16/17`) e SFX opcional (`GPIO 26` / conector `P3`):** feedback sutil para sua vez, IA pensando, xeque e fim de jogo.

### Engine & Regras FIDE
- **3 níveis de dificuldade:**
  - **Fácil (`F`):** 1-ply + aleatoriedade controlada.
  - **Médio (`M`):** 2-ply + leve variação de desempate.
  - **Difícil (`D`):** 3-ply + *quiescence search* de capturas + limite de 2.4s + indicador vivo de progresso.
- **Correção de recursão profunda:** buffers por ply (`s_moves[ENGINE_MAX_PLY][256]`) sem risco de corrupção em `depth >= 3`.
- **Livro de aberturas (22 linhas clássicas):** lookup por hash FNV-1a (reconhece transposições) com resposta instantânea nas aberturas.
- **Botão de Dica (`DCA`):** destaca origem e destino da melhor jogada recomendada.
- **Regras FIDE completas:** roque, *en passant*, promoção com escolha, afogamento, regra dos 50 lances, material insuficiente e repetição tríplice.

### UI & UX em PT-BR
- **Peças 2-tons sólidas:** aproveita os detalhes nativos dos bitmaps 30×30 (olho do cavalo, cruz do bispo, coroa) em renderização de 2 passes.
- **5 temas curados:** `OBSIDIANA` (tons de preto, padrão), `ARDOSIA`, `ESMERALDA`, `MADEIRA` e `CYBER` (neon original).
- **Eval Bar ao vivo (5×232px):** barra lateral animada indicando vantagem em tempo real.
- **Coordenadas `a-h` / `1-8`:** micro-fonte 3×5 integrada às bordas do tabuleiro (acompanha o *flip* ao jogar de Pretas).
- **Painel de jogo completo:** relógio opcional (`3/5/10 min`), peças capturadas + vantagem material (`+N`), notação algébrica SAN em português (`Cf3`, `Dxd5+`, `O-O`), confirmação em 2 toques no `NOVO` (`OK?`), popup 2×2 de promoção (`D/T/B/C`), modal de resultado (`REVANCHE` / `VER JOGO`), modo **2 Jogadores** local e opção de **Jogar de Pretas**.

## Flash Rápido (CYD 2-USB ST7789)

O arquivo [CYD-Chess-2usb.bin](CYD-Chess-2usb.bin) é uma imagem *merged* pronta para gravar no offset `0x0`:

```bash
esptool --chip esp32 --port /dev/ttyUSB0 --baud 460800 write-flash --flash-mode dio --flash-size 4MB 0x0 CYD-Chess-2usb.bin
```

## Build com PlatformIO

```bash
pio run -e cyd_chess_2usb -t upload    # CYD 2-USB (ST7789)
pio run -e cyd_chess -t upload         # CYD 1-USB (ILI9341)
```

## Comandos Seriais (115200 baud)

- `M` — gira a tela 180° (salva na NVS)
- `I` — inverte cores do display (salva na NVS)
- `T` — cicla rotação do touch `0..3` (também via toque longo no ícone de tema)
- `L` — cicla dificuldade da IA
- `H` — aciona dica (`DCA`)
- `D` — imprime tabuleiro e status na serial

## Créditos

- Projeto base: [xXQuantumSmokeXx/xXCYD-ChessXx](https://github.com/xXQuantumSmokeXx/xXCYD-ChessXx)
- Bitmaps de peças: [maotek/ESP32-Chess](https://github.com/maotek/ESP32-Chess)
- Camada de hardware CYD: [xXQuantumSmokeXx/CYD-Poker](https://github.com/xXQuantumSmokeXx/CYD-Poker)
