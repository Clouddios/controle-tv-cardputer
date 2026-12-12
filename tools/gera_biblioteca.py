#!/usr/bin/env python3
"""Gera a biblioteca IR do projeto a partir do Flipper-IRDB (CC0).

Uso: python3 -I tools/gera_biblioteca.py <pasta Flipper-IRDB-main>

Saidas:
  sd/BruceIR/<Categoria>/<Marca>/*.ir   -> copiar para a raiz do cartao SD
  ControleTV/marcas_tv.h                -> controles embutidos no firmware
"""
import re
import shutil
import sys
from pathlib import Path

RAIZ = Path(__file__).resolve().parent.parent
IRDB = Path(sys.argv[1]).resolve()

# ---------------- Biblioteca do SD ----------------
# (pasta no IRDB, nome da pasta no SD, marcas ou None = todas)
CATEGORIAS = [
    ("TVs", "TVs", "Samsung LG TCL Sony Philips Panasonic Toshiba Hisense Xiaomi CCE Roku Android Sharp".split()),
    ("ACs", "Ar-condicionado", "Samsung LG Midea Electrolux GREE Daikin Fujitsu Carrier Hitachi Mitsubishi Panasonic "
                                "Hisense TCL Toshiba Xiaomi Sharp Pioneer".split()),
    ("SoundBars", "Soundbars", "Samsung LG Sony JBL Philips TCL Xiaomi Panasonic Yamaha Bose Hisense Denon Toshiba Amazon".split()),
    ("Speakers", "Caixas de som", "JBL Sony Samsung Edifier Logitech Bose Panasonic Toshiba".split()),
    ("Audio_and_Video_Receivers", "Receivers e home theater", "Sony Yamaha Denon Onkyo Pioneer Philips Panasonic Aiwa Edifier Logitech".split()),
    ("Projectors", "Projetores", "Epson BenQ LG Samsung Sony Optoma Acer Wanbo Philips Panasonic Hitachi Sharp".split()),
    ("Streaming_Devices", "TV Box e streaming", None),
    ("Cable_Boxes", "Decodificadores (Claro, DIRECTV)", "Claro DIRECTV Huawei".split()),
    ("Fans", "Ventiladores", None),
    ("LED_Lighting", "Fitas e lampadas LED", None),
    ("DVD_Players", "DVD", "LG Sony Philips Panasonic Toshiba Pioneer".split()),
    ("Blu-Ray", "Blu-ray", "Samsung LG Sony Philips Panasonic Toshiba Pioneer".split()),
    ("Consoles", "Consoles", None),
    ("Universal_TV_Remotes", "Controles universais", None),
]

# ---------------- Marcas embutidas no firmware ----------------
# (nome na tela, [caminhos relativos ao IRDB], [regex de arquivos a ignorar])
MARCAS = [
    ("LG", ["TVs/LG"], []),
    ("TCL", ["TVs/TCL"], [r"(?i)roku"]),
    ("Roku TV (TCL/AOC/Philco/Semp)", ["TVs/Roku", "TVs/TCL/TCL_Roku_TV.ir", "TVs/TCL/TCL_Roku_TV_55S405.ir",
                                       "TVs/TCL/TCL_ROKU_US.ir", "TVs/Hisense/Hisense_RokuTV.ir", "TVs/Sharp/Sharp_Roku_TV.ir",
                                       "Streaming_Devices/Roku"], []),
    ("Sony", ["TVs/Sony"], []),
    ("Philips / AOC", ["TVs/Philips"], []),
    ("Panasonic", ["TVs/Panasonic"], []),
    ("Toshiba / Semp", ["TVs/Toshiba"], [r"(?i)fire"]),
    ("Hisense", ["TVs/Hisense"], [r"(?i)roku"]),
    ("Xiaomi", ["TVs/Xiaomi"], []),
    ("CCE", ["TVs/CCE"], []),
    ("Sharp", ["TVs/Sharp"], [r"(?i)roku", r"(?i)_JP"]),
    ("TV Box Android", ["TVs/Android"], []),
    ("Fire TV Stick", ["Streaming_Devices/Amazon"], []),
    ("Mi Box / Mi Stick", ["Streaming_Devices/Xiaomi"], []),
    ("Apple TV", ["Streaming_Devices/Apple"], []),
    ("Claro TV", ["Cable_Boxes/Claro"], []),
]

# Funcoes do firmware (mesmos nomes de KEY_* do main.cpp)
FUNCS = ["KEY_POWER", "KEY_VOLUP", "KEY_VOLDOWN", "KEY_MUTE", "KEY_CHUP", "KEY_CHDOWN",
         "KEY_UP", "KEY_DOWN", "KEY_LEFT", "KEY_RIGHT", "KEY_ENTER", "KEY_RETURN", "KEY_EXIT",
         "KEY_HOME", "KEY_MENU", "KEY_SOURCE", "KEY_INFO", "KEY_GUIDE", "KEY_TOOLS",
         "KEY_0", "KEY_1", "KEY_2", "KEY_3", "KEY_4", "KEY_5", "KEY_6", "KEY_7", "KEY_8", "KEY_9",
         "KEY_PLAY", "KEY_PAUSE", "KEY_REWIND", "KEY_FF", "NETFLIX", "YOUTUBE",
         "KEY_HDMI1", "KEY_HDMI2", "KEY_HDMI3", "KEY_HDMI4"]

ALIASES = {
    "KEY_POWER": "power pwr onoff powertoggle standby powerbutton",
    "KEY_VOLUP": "volup volumeup volplus vplus volumeplus volupp",
    "KEY_VOLDOWN": "voldn voldown volumedown volminus vminus volumeminus voldwn",
    "KEY_MUTE": "mute",
    "KEY_CHUP": "chnext chup channelup chplus prnext pplus progup channelplus",
    "KEY_CHDOWN": "chprev chdown chdn channeldown chminus prprev pminus progdown channelminus",
    "KEY_UP": "up arrowup cursorup navup",
    "KEY_DOWN": "down arrowdown cursordown navdown dn",
    "KEY_LEFT": "left arrowleft cursorleft navleft",
    "KEY_RIGHT": "right arrowright cursorright navright",
    "KEY_ENTER": "ok enter select center okay",
    "KEY_RETURN": "back return ret goback",
    "KEY_EXIT": "exit",
    "KEY_HOME": "home smarthub smart homebutton",
    "KEY_MENU": "menu settings setup",
    "KEY_SOURCE": "input source src inputsource tvav av inputselect",
    "KEY_INFO": "info display",
    "KEY_GUIDE": "guide epg",
    "KEY_TOOLS": "tools options option",
    "KEY_PLAY": "play",
    "KEY_PAUSE": "pause",
    "KEY_REWIND": "rewind rew rwd fastback fastrewind",
    "KEY_FF": "ff fastforward fastfo fastfwd ffwd fwd forward",
    "NETFLIX": "netflix",
    "YOUTUBE": "youtube",
    "KEY_HDMI1": "hdmi1", "KEY_HDMI2": "hdmi2", "KEY_HDMI3": "hdmi3", "KEY_HDMI4": "hdmi4",
}
for d in range(10):
    ALIASES[f"KEY_{d}"] = f"{d} num{d} key{d} digit{d} n{d} btn{d}"
ALIAS = {}
for f, a in ALIASES.items():
    for n in a.split():
        ALIAS[n] = f

PROTOS = {"NEC": "P_NEC", "NECext": "P_NECEXT", "Samsung32": "P_SAMSUNG", "RC5": "P_RC5", "RC5X": "P_RC5X",
          "RC6": "P_RC6", "SIRC": "P_SIRC", "SIRC15": "P_SIRC15", "SIRC20": "P_SIRC20", "RCA": "P_RCA",
          "Kaseikyo": "P_KASEIKYO"}


def normaliza(nome):
    n = nome.lower().replace("+", "plus").replace("-", "minus")
    return re.sub(r"[^a-z0-9]", "", n)


def hexbytes(s):
    v = 0
    for i, b in enumerate(s.split()[:4]):
        v |= int(b, 16) << (8 * i)
    return v


def le_ir(caminho):
    sinais, atual = [], {}
    for linha in caminho.read_text(errors="replace").splitlines():
        linha = linha.strip()
        if linha.startswith("#"):
            if atual.get("name"):
                sinais.append(atual)
            atual = {}
            continue
        if ":" not in linha:
            continue
        k, v = linha.split(":", 1)
        atual[k.strip()] = v.strip()
    if atual.get("name"):
        sinais.append(atual)
    return sinais


def converte(s):
    """Converte um sinal do .ir para tupla (proto, addr, cmd, freq, raw) ou None."""
    try:
        if s.get("type") == "raw":
            raw = [abs(int(x)) for x in s.get("data", "").split()]
            if not raw or len(raw) > 600 or max(raw) > 65535:
                return None
            return ("P_RAW", 0, 0, int(s.get("frequency", 38000)), raw)
        p = PROTOS.get(s.get("protocol", ""))
        if not p:
            return None
        return (p, hexbytes(s.get("address", "0")), hexbytes(s.get("command", "0")), 0, None)
    except ValueError:
        return None


def mapeia(arquivo):
    """Retorna {func: sinal convertido} para um arquivo."""
    res = {}
    for s in le_ir(arquivo):
        n = normaliza(s["name"])
        f = ALIAS.get(n)
        if not f:
            if n.startswith("playpause") or n == "playpause":
                f = "KEY_PLAY"
            elif n.startswith("power") and n not in ("poweron", "poweroff"):
                f = "KEY_POWER"
            else:
                continue
        c = converte(s)
        if c and f not in res:
            res[f] = c
    return res


def arquivos(fontes, ignora):
    out = []
    for f in fontes:
        p = IRDB / f
        lista = sorted(p.rglob("*.ir")) if p.is_dir() else ([p] if p.exists() else [])
        for a in lista:
            if not any(re.search(r, a.name) for r in ignora):
                out.append(a)
    return out


def melhor_controle(arqs):
    mapas = [(a, mapeia(a)) for a in arqs]
    com_power = [(a, m) for a, m in mapas if "KEY_POWER" in m]
    mapas = com_power or [(a, m) for a, m in mapas if m]
    if not mapas:
        return None, {}
    # mais funcoes; desempate: menos raw
    a, m = max(mapas, key=lambda x: (len(x[1]), -sum(1 for v in x[1].values() if v[0] == "P_RAW")))
    m = dict(m)
    # familia dominante (protocolo + endereco)
    fam = {}
    for v in m.values():
        if v[0] != "P_RAW":
            fam[(v[0], v[1])] = fam.get((v[0], v[1]), 0) + 1
    if fam:
        dom = max(fam, key=fam.get)
        for _, outro in mapas:
            for f, v in outro.items():
                if f not in m and v[0] != "P_RAW" and (v[0], v[1]) == dom:
                    m[f] = v
    return a, m


def gera_header():
    linhas = ["// Gerado por tools/gera_biblioteca.py a partir do Flipper-IRDB (CC0). Nao editar.",
              "#pragma once", "#include <stdint.h>", "",
              "enum ProtoIr : uint8_t { P_NEC, P_NECEXT, P_SAMSUNG, P_RC5, P_RC5X, P_RC6, P_SIRC, P_SIRC15, P_SIRC20,",
              "                         P_RCA, P_KASEIKYO, P_RAW };",
              "struct SinalFixo { uint8_t func; uint8_t proto; uint32_t addr; uint32_t cmd; uint16_t freq; uint16_t rawLen; const uint16_t* raw; };",
              "struct MarcaTv { const char* nome; const char* origem; const SinalFixo* sinais; uint16_t n; };", "",
              "static const char* const TV_FUNCS[] = {" + ", ".join(f'"{f}"' for f in FUNCS) + "};",
              f"static const int TV_NFUNCS = {len(FUNCS)};", ""]
    marcas_ok = []
    resumo = []
    for i, (nome, fontes, ignora) in enumerate(MARCAS):
        a, m = melhor_controle(arquivos(fontes, ignora))
        if not m:
            print(f"  ! {nome}: nada encontrado")
            continue
        itens = []
        for f in FUNCS:
            if f not in m:
                continue
            p, addr, cmd, freq, raw = m[f]
            rawname = "nullptr"
            if raw:
                rawname = f"RAW_{i}_{FUNCS.index(f)}"
                linhas.append(f"static const uint16_t {rawname}[] = {{{','.join(map(str, raw))}}};")
            itens.append(f"  {{{FUNCS.index(f)}, {p}, 0x{addr:X}, 0x{cmd:X}, {freq}, {len(raw) if raw else 0}, {rawname}}},")
        linhas.append(f"static const SinalFixo MARCA_{i}[] = {{")
        linhas += itens
        linhas.append("};")
        origem = a.relative_to(IRDB).as_posix()
        marcas_ok.append(f'  {{"{nome}", "{origem}", MARCA_{i}, {len(itens)}}},')
        resumo.append(f"  {nome:32s} {len(itens):2d} botoes  <- {origem}")
    linhas.append("")
    linhas.append("static const MarcaTv MARCAS_TV[] = {")
    linhas += marcas_ok
    linhas.append("};")
    linhas.append(f"static const int N_MARCAS_TV = {len(marcas_ok)};")

    # Universal: botao Power de todas as TVs do IRDB (so protocolos parseados), sem repetir
    prioridade = ["Samsung", "LG", "TCL", "Philips", "Sony", "Panasonic", "Toshiba", "Hisense", "CCE", "Sharp", "Roku"]
    tvs = sorted((IRDB / "TVs").iterdir(), key=lambda p: (prioridade.index(p.name) if p.name in prioridade else 99, p.name))
    vistos, uni = set(), []
    for marca in tvs:
        if not marca.is_dir():
            continue
        for a in sorted(marca.rglob("*.ir")):
            m = mapeia(a)
            v = m.get("KEY_POWER")
            if v and v[0] != "P_RAW" and (v[0], v[1], v[2]) not in vistos:
                vistos.add((v[0], v[1], v[2]))
                uni.append(f"  {{0, {v[0]}, 0x{v[1]:X}, 0x{v[2]:X}, 0, 0, nullptr}},")
    linhas.append("")
    linhas.append("// Liga/desliga de todas as TVs do banco (modo universal)")
    linhas.append("static const SinalFixo POWER_UNIVERSAL[] = {")
    linhas += uni
    linhas.append("};")
    linhas.append(f"static const int N_POWER_UNIVERSAL = {len(uni)};")
    (RAIZ / "ControleTV" / "marcas_tv.h").write_text("\n".join(linhas) + "\n")
    print("Marcas embutidas:")
    print("\n".join(resumo))
    print(f"Universal: {len(uni)} codigos de liga/desliga")


def gera_sd():
    destino = RAIZ / "sd" / "BruceIR"
    for _, pasta, _ in CATEGORIAS:
        shutil.rmtree(destino / pasta, ignore_errors=True)
    total = 0
    for origem, pasta, marcas in CATEGORIAS:
        base = IRDB / origem
        for m in sorted(base.iterdir()):
            if marcas is not None and m.name not in marcas:
                continue
            arqs = [m] if m.is_file() else sorted(m.rglob("*.ir"))
            for a in arqs:
                if a.suffix != ".ir":
                    continue
                rel = a.relative_to(base)
                d = destino / pasta / rel
                d.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(a, d)
                total += 1
    print(f"SD: {total} arquivos .ir em {destino}")


if __name__ == "__main__":
    gera_sd()
    gera_header()
