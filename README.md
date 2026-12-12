# Controle TV Samsung BU8000 — Cardputer ADV

Firmware que transforma o M5Stack Cardputer ADV num controle remoto da TV Samsung UN55BU8000.

## Recursos
- **Infravermelho** (Samsung32, endereço 0x07) — funciona sem configuração
- **Wi-Fi** (API WebSocket da TV, porta 8002) — na 1ª vez a TV pede "Permitir"; enquanto isso, setas/Enter saem por IR
- Apps instalados da TV (`a`), digitar na TV (`d`), modo mouse (`c`), Netflix (`n`), YouTube (`y`)
- Atalhos HDMI (`Fn`+`1`..`4`), timer para desligar, bateria no topo, tela escurece/apaga, deep sleep (acorda no G0)
- Controle pelo celular: página web em `http://controle.local`
- Outros aparelhos: lê arquivos `.ir` (formato Flipper) das pastas `BruceIR`, `infrared` ou `IR` do SD

## Outras TVs e aparelhos
- **Menu → Marca da TV (IR):** Samsung, LG, TCL, Roku TV (TCL/AOC/Philco/Semp), Sony, Philips/AOC, Panasonic,
  Toshiba/Semp, Hisense, Xiaomi, CCE, Sharp, TV Box Android, Fire TV Stick, Mi Box, Apple TV, Claro TV — embutidas no firmware.
- **Menu → Desligar qualquer TV:** manda o liga/desliga de todas as marcas do banco.
- **Menu → Outros aparelhos:** navega a pasta `BruceIR` do SD (ar-condicionado, soundbars, caixas de som,
  projetores, ventiladores, fitas LED, TV box, decodificadores, DVD/Blu-ray, consoles).

Códigos do [Flipper-IRDB](https://github.com/Lucaslhm/Flipper-IRDB) (CC0). Para regenerar:
```sh
python3 -I tools/gera_biblioteca.py <pasta Flipper-IRDB-main>
```

## Cartão SD
A pasta `sd/` espelha a raiz do cartão (`BruceIR/` + `firmware/`). Com o cartão no Mac:
```sh
tools/copia_sd.sh
```

## Teclas
| Tecla | Função |
|---|---|
| `;` `.` `,` `/` | ↑ ↓ ← → |
| Enter / Del | OK / Voltar |
| `=` `-` | Volume |
| `]` `[` | Canal |
| `p` `m` `h` `s` `u` `i` `e` `g` | Liga, Mudo, Home, Fonte, Menu, Info, Sair, Guia |
| `k` `l` `r` `f` | Play, Pause, Volta, Avança |
| Tab ou `` ` `` | Menu |

## Compilar
```sh
arduino-cli config add board_manager.additional_urls https://m5stack.oss-cn-shenzhen.aliyuncs.com/resource/arduino/package_m5stack_index.json
arduino-cli core install m5stack:esp32
arduino-cli lib install M5Cardputer IRremote WebSockets ArduinoJson
arduino-cli compile -b "m5stack:esp32:m5stack_cardputer:PartitionScheme=default_8MB,FlashSize=8M" --export-binaries ControleTV
```
- **Via M5Launcher:** copie `build/.../ControleTV.ino.merged.bin` para `firmware/` no SD (SPIFFS: não).
- **Via USB sem apagar o launcher:** `esptool --port /dev/cu.usbmodem101 write-flash 0x170000 build/.../ControleTV.ino.bin`

> No ADV a tela já inicia deitada — não force `setRotation(1)`.

## Outros arquivos
- `ir/Samsung_BU8000.ir` — códigos da TV no formato Flipper (para Bruce ou para o menu "Outros aparelhos")
- `tv.mjs` — controle pela rede a partir do Mac (Node): `node tv.mjs KEY_VOLUP`
