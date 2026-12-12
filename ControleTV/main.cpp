// Controle remoto para Samsung UN55BU8000 - M5Stack Cardputer ADV
// Infravermelho (Samsung32 addr 0x07) + Wi-Fi (API WebSocket da TV na porta 8002)
// Extras: apps da TV, digitar na TV, modo mouse, timer, bateria/economia,
// controle pelo celular (pagina web), outros aparelhos via arquivos .ir do SD.

#include <Arduino.h>
#define DISABLE_CODE_FOR_RECEIVER
#define NO_LED_FEEDBACK_CODE
#include <M5Cardputer.h>
#include <IRremote.hpp>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WebSocketsClient.h>
#include <ArduinoJson.h>
#include <SPI.h>
#include <SD.h>
#include <base64.h>
#include <vector>
#include "esp_sleep.h"
#include <algorithm>
#include "marcas_tv.h"

#define IR_PIN 44
#define TV_ADDR 0x07
#define TV_IP_PADRAO "192.168.1.106"
#define TV_MAC_PADRAO "F0:70:4F:CA:57:7C"
#define NOME_B64 "Q2FyZHB1dGVy"  // "Cardputer"

const unsigned long T_ESCURECE = 20000;      // 20 s
const unsigned long T_APAGA = 60000;         // 1 min
const unsigned long T_DORME = 10UL * 60000;  // 10 min
const uint8_t BRILHO = 90;

// ================= Tipos =================
struct Botao { char c; uint8_t ir; const char* net; const char* nome; bool repete; };
enum Modo { M_IR, M_WIFI };
enum Tela { T_LISTA, T_CONTROLE, T_TEXTO, T_AVISO };
enum ListaTipo { L_MENU, L_REDES, L_APPS, L_ARQS, L_SINAIS, L_AJUDA, L_TIMER, L_MARCAS };
enum Destino { D_SENHA, D_IP, D_TV };
enum ItemMenu { MI_IR, MI_WIFI, MI_MARCA, MI_APPS, MI_DIGITAR, MI_OUTROS, MI_UNIVERSAL, MI_TIMER, MI_WEB,
                MI_REDE, MI_IP, MI_PROCURAR, MI_ESQUECER, MI_AJUDA, MI_N };
struct App { String nome, id; int tipo; };
struct IrSinal { String nome, proto, dados; bool raw; uint32_t addr, cmd, freq; };

// ================= Botoes da TV =================
const Botao BOTOES[] = {
  {';', 0x60, "KEY_UP", "CIMA", true},      {'.', 0x61, "KEY_DOWN", "BAIXO", true},
  {',', 0x65, "KEY_LEFT", "ESQUERDA", true}, {'/', 0x62, "KEY_RIGHT", "DIREITA", true},
  {'\n', 0x68, "KEY_ENTER", "OK", false},    {'\b', 0x58, "KEY_RETURN", "VOLTAR", false},
  {'=', 0x07, "KEY_VOLUP", "VOL +", true},   {'-', 0x0B, "KEY_VOLDOWN", "VOL -", true},
  {']', 0x12, "KEY_CHUP", "CANAL +", true},  {'[', 0x10, "KEY_CHDOWN", "CANAL -", true},
  {'p', 0x02, "KEY_POWER", "LIGA/DESL", false}, {'m', 0x0F, "KEY_MUTE", "MUDO", false},
  {'h', 0x79, "KEY_HOME", "HOME", false},    {'s', 0x01, "KEY_SOURCE", "FONTE", false},
  {'u', 0x1A, "KEY_MENU", "MENU", false},    {'i', 0x1F, "KEY_INFO", "INFO", false},
  {'e', 0x2D, "KEY_EXIT", "SAIR", false},    {'g', 0x4F, "KEY_GUIDE", "GUIA", false},
  {'t', 0x4B, "KEY_TOOLS", "TOOLS", false},
  {'1', 0x04, "KEY_1", "1", false}, {'2', 0x05, "KEY_2", "2", false}, {'3', 0x06, "KEY_3", "3", false},
  {'4', 0x08, "KEY_4", "4", false}, {'5', 0x09, "KEY_5", "5", false}, {'6', 0x0A, "KEY_6", "6", false},
  {'7', 0x0C, "KEY_7", "7", false}, {'8', 0x0D, "KEY_8", "8", false}, {'9', 0x0E, "KEY_9", "9", false},
  {'0', 0x11, "KEY_0", "0", false},
  {'k', 0x47, "KEY_PLAY", "PLAY", false},    {'l', 0x4A, "KEY_PAUSE", "PAUSE", false},
  {'r', 0x45, "KEY_REWIND", "<< VOLTA", false}, {'f', 0x48, "KEY_FF", "AVANCA >>", false},
  {'n', 0xF3, nullptr, "NETFLIX", false},    {'y', 0x00, nullptr, "YOUTUBE", false},
};
// Fn + 1..4
const Botao HDMI[] = {
  {'1', 0xE9, "KEY_HDMI1", "HDMI 1", false}, {'2', 0xBE, "KEY_HDMI2", "HDMI 2", false},
  {'3', 0xC2, "KEY_HDMI3", "HDMI 3", false}, {'4', 0xC5, "KEY_HDMI4", "HDMI 4", false},
};
const Botao* achaBotao(char c) {
  for (auto& b : BOTOES) if (b.c == c) return &b;
  return nullptr;
}
const Botao* achaHdmi(char c) {
  for (auto& b : HDMI) if (b.c == c) return &b;
  return nullptr;
}
const Botao BOTAO_DESLIGA = {'~', 0x98, "KEY_POWER", "TIMER: DESLIGOU", false};

// ================= Estado =================
Preferences prefs;
String ssid, senha, tvIp, tvMac, token;
Modo modo = M_IR;
Tela tela = T_LISTA;

WebSocketsClient ws;
bool wsIniciado = false, wsAberto = false, wsAutorizado = false;
String statusRede = "";
unsigned long wifiDesde = 0;

WebServer server(80);
bool webAtivo = false, servidorIniciado = false, mdnsOk = false;

String estadoTv = "";
unsigned long ultimoEstado = 0;

M5Canvas tc(&M5Cardputer.Display);
const uint16_t COR_FUNDO = 0x0841, COR_DESTAQUE = 0x05FF, COR_IR = 0xFD20, COR_WIFI = 0x07E0,
               COR_CINZA = 0x8410, COR_MOUSE = 0xF81F;

String ultimoBotao = "PRONTO";
uint16_t corUltimo = 0x4208;

// Lista generica
struct Lista { String titulo; std::vector<String> itens, dir; int sel = 0; ListaTipo tipo = L_MENU; } lista;
int menuSel = 0;

std::vector<App> apps;
bool aguardandoApps = false;
unsigned long appsPedidoEm = 0;

std::vector<String> arquivosIr;
std::vector<IrSinal> sinais;
String arquivoAtual;
bool sdOk = false;

Destino textoDestino;
String textoTitulo, textoBuf;
String avisoTitulo, avisoMsg;

bool modoMouse = false;

// Marca da TV no modo IR: -1 = Samsung BU8000 (tabela propria), >=0 = MARCAS_TV[i]
int marcaTv = -1;
String pastaAtual = "/BruceIR";
std::vector<bool> ehPasta;
const char* PASTA_RAIZ = "/BruceIR";

String nomeMarca() { return marcaTv < 0 ? String("Samsung") : String(MARCAS_TV[marcaTv].nome); }

// Energia
unsigned long ultimaAtividade = 0;
int nivelTela = 2;  // 2 normal, 1 escuro, 0 apagada
int bateria = -1;
unsigned long ultimaBateria = 0;

// Timer de desligar
const int TIMER_OPCOES[] = {0, 15, 30, 45, 60, 90, 120};
int timerMin = 0;
unsigned long timerFim = 0;

// ================= Prototipos =================
void redesenha();
void desenhaControle();
void desenhaLista();
void desenhaTexto();
void aviso(const String& t, const String& m);
void abreMenu();
void abreTexto(Destino d, const String& titulo, const String& inicial);
void enviaBotao(const Botao* b, bool daWeb);
void enviaTextoTv(bool fim);
void paraWs();
void ligaWifi();
bool esperaWifi(unsigned long ms);
void iniciaWeb();
bool redeAtiva();
int funcDoBotao(const Botao* b);
const SinalFixo* sinalDaMarca(int marca, int func);
bool enviaFixo(const SinalFixo& s);

// ================= Preferencias =================
void carregaPrefs() {
  prefs.begin("controletv", false);
  ssid = prefs.getString("ssid", "");
  senha = prefs.getString("senha", "");
  tvIp = prefs.getString("tvip", TV_IP_PADRAO);
  tvMac = prefs.getString("tvmac", TV_MAC_PADRAO);
  token = prefs.getString("token", "");
  modo = (Modo)prefs.getUChar("modo", M_IR);
  webAtivo = prefs.getBool("web", false);
  marcaTv = prefs.getInt("marca", -1);
  if (marcaTv >= N_MARCAS_TV) marcaTv = -1;
  prefs.end();
}
void salva(const char* k, const String& v) { prefs.begin("controletv", false); prefs.putString(k, v); prefs.end(); }
void salvaModo() { prefs.begin("controletv", false); prefs.putUChar("modo", modo); prefs.end(); }
void salvaMarca() { prefs.begin("controletv", false); prefs.putInt("marca", marcaTv); prefs.end(); }
void salvaWeb() { prefs.begin("controletv", false); prefs.putBool("web", webAtivo); prefs.end(); }

// ================= Energia =================
void atualizaBateria(bool forca = false) {
  if (forca || millis() - ultimaBateria > 15000) {
    ultimaBateria = millis();
    bateria = M5.Power.getBatteryLevel();
  }
}

String textoBateria() {
  if (bateria < 0) return "";
  return String(bateria) + "%";
}

// retorna true se a tecla deve ser ignorada (so acordou a tela)
bool registraAtividade() {
  ultimaAtividade = millis();
  if (nivelTela != 2) {
    bool estavaApagada = nivelTela == 0;
    M5Cardputer.Display.setBrightness(BRILHO);
    nivelTela = 2;
    return estavaApagada;
  }
  return false;
}

void dormir() {
  tc.fillScreen(BLACK);
  tc.setTextColor(WHITE, BLACK);
  tc.setTextDatum(middle_center);
  tc.drawString("Dormindo... aperte G0 para acordar", 120, 67);
  tc.pushSprite(0, 0);
  M5Cardputer.Display.setBrightness(BRILHO);
  delay(1500);
  paraWs();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  M5Cardputer.Display.setBrightness(0);
  M5Cardputer.Display.sleep();
  esp_sleep_enable_ext0_wakeup(GPIO_NUM_0, 0);
  esp_deep_sleep_start();
}

void cuidaEnergia() {
  unsigned long parado = millis() - ultimaAtividade;
  if (nivelTela == 2 && parado > T_ESCURECE) { M5Cardputer.Display.setBrightness(15); nivelTela = 1; }
  if (nivelTela == 1 && parado > T_APAGA) { M5Cardputer.Display.setBrightness(0); nivelTela = 0; }
  if (parado > T_DORME && timerMin == 0 && !webAtivo) dormir();
}

// ================= Desenho =================
void barraTopo(const String& titulo, uint16_t cor, const String& direita = "") {
  tc.fillRect(0, 0, 240, 16, cor);
  tc.setTextColor(BLACK, cor);
  tc.setTextSize(1);
  tc.setTextDatum(middle_left);
  tc.drawString(titulo, 5, 8);
  String d = direita;
  String b = textoBateria();
  if (b.length()) d = d.length() ? d + "  " + b : b;
  if (d.length()) {
    tc.setTextDatum(middle_right);
    tc.drawString(d, 235, 8);
  }
}

void rodape(const char* txt) {
  tc.setTextColor(COR_CINZA, COR_FUNDO);
  tc.setTextDatum(middle_left);
  tc.drawString(txt, 5, 128);
}

String textoTimer() {
  if (!timerMin) return "";
  long rest = ((long)timerFim - (long)millis()) / 60000 + 1;
  return "zZ " + String(rest) + "m";
}

String textoStatusRede() {
  if (WiFi.status() != WL_CONNECTED) return statusRede;
  if (wsAutorizado) return "TV conectada";
  if (estadoTv.length()) return estadoTv;
  return statusRede;
}

void desenhaControle() {
  bool wifi = modo == M_WIFI;
  uint16_t cor = modoMouse ? COR_MOUSE : (wifi ? COR_WIFI : COR_IR);
  tc.fillScreen(COR_FUNDO);
  String titulo = modoMouse ? "MOUSE" : (wifi ? "WI-FI" : "IR " + nomeMarca());
  if (titulo.length() > 22) titulo = titulo.substring(0, 22);
  String t = textoTimer();
  if (t.length()) titulo += "  " + t;
  barraTopo(titulo, cor, wifi ? textoStatusRede() : (webAtivo ? "web" : ""));
  tc.setTextDatum(top_left);
  const char* l[] = {
    "; . , / setas  Enter OK  Del volta",
    "= - volume  ] [ canal  m mudo",
    "p liga  h home  s fonte  e sair",
    "Fn+1-4 HDMI  u menu  i info",
    "k play l pause r << f >>",
    "a apps  d digitar  c mouse",
    "n netflix  y youtube  0-9",
  };
  const char* lm[] = {
    "MODO MOUSE (Wi-Fi)",
    "; . , /  mover o cursor",
    "segure para acelerar",
    "Enter  clicar",
    "Del  voltar",
    "c  sair do modo mouse",
    "",
  };
  tc.setTextColor(0xC618, COR_FUNDO);
  for (int i = 0; i < 7; i++) tc.drawString(modoMouse ? lm[i] : l[i], 5, 20 + i * 12);
  tc.fillRoundRect(3, 106, 234, 18, 4, corUltimo);
  tc.setTextColor(WHITE, corUltimo);
  tc.setTextDatum(middle_center);
  tc.setTextSize(1.5);
  tc.drawString(ultimoBotao, 120, 115);
  tc.setTextSize(1);
  rodape("Tab ou ` = menu");
  tc.pushSprite(0, 0);
}

void desenhaLista() {
  tc.fillScreen(COR_FUNDO);
  barraTopo(lista.titulo, COR_DESTAQUE, lista.tipo == L_MENU ? textoTimer() : "");
  tc.setTextDatum(middle_left);
  int n = lista.itens.size();
  if (n == 0) {
    tc.setTextColor(WHITE, COR_FUNDO);
    tc.drawString("(vazio)", 9, 30);
  }
  const int VIS = 7;
  int inicio = constrain(lista.sel - VIS / 2, 0, max(0, n - VIS));
  bool selecionavel = lista.tipo != L_AJUDA;
  for (int i = inicio; i < n && i < inicio + VIS; i++) {
    int y = 19 + (i - inicio) * 15;
    bool sel = selecionavel && i == lista.sel;
    if (sel) tc.fillRoundRect(3, y, 228, 14, 3, COR_DESTAQUE);
    uint16_t fundo = sel ? COR_DESTAQUE : COR_FUNDO;
    tc.setTextColor(sel ? BLACK : WHITE, fundo);
    String s = lista.itens[i];
    int maxc = (i < (int)lista.dir.size() && lista.dir[i].length()) ? 30 : 37;
    if ((int)s.length() > maxc) s = s.substring(0, maxc);
    tc.drawString(s, 8, y + 7);
    if (i < (int)lista.dir.size() && lista.dir[i].length()) {
      tc.setTextDatum(middle_right);
      tc.setTextColor(sel ? BLACK : COR_CINZA, fundo);
      tc.drawString(lista.dir[i], 228, y + 7);
      tc.setTextDatum(middle_left);
    }
  }
  // barra de rolagem
  if (n > VIS) {
    int h = 105 * VIS / n;
    int y = 19 + (105 - h) * inicio / max(1, n - VIS);
    tc.fillRect(235, y, 3, h, COR_CINZA);
  }
  rodape(lista.tipo == L_AJUDA ? "; . rolar   ` voltar" :
         lista.tipo == L_MENU ? "; . mover   Enter escolher" : "; . mover  Enter ok  ` voltar");
  tc.pushSprite(0, 0);
}

void desenhaTexto() {
  tc.fillScreen(COR_FUNDO);
  barraTopo(textoTitulo, COR_DESTAQUE);
  tc.setTextColor(WHITE, COR_FUNDO);
  tc.setTextDatum(middle_left);
  if (textoDestino == D_TV) {
    tc.setTextColor(COR_CINZA, COR_FUNDO);
    tc.drawString("O texto aparece na TV enquanto digita", 6, 28);
  }
  tc.drawRoundRect(4, 40, 232, 24, 4, WHITE);
  tc.setTextColor(WHITE, COR_FUNDO);
  String mostra = textoDestino == D_SENHA && textoBuf.length() ? textoBuf : textoBuf;
  if (mostra.length() > 36) mostra = mostra.substring(mostra.length() - 36);
  tc.drawString(mostra + "_", 10, 52);
  rodape(textoDestino == D_TV ? "Enter concluir  Del apagar  Tab sair" : "Enter salvar  Del apagar  Tab cancelar");
  tc.pushSprite(0, 0);
}

void desenhaAviso() {
  tc.fillScreen(COR_FUNDO);
  barraTopo(avisoTitulo, COR_DESTAQUE);
  tc.setTextColor(WHITE, COR_FUNDO);
  tc.setTextDatum(top_left);
  int y = 24, i = 0;
  String m = avisoMsg + "\n";
  while ((i = m.indexOf('\n')) >= 0) { tc.drawString(m.substring(0, i), 6, y); y += 13; m = m.substring(i + 1); }
  rodape("qualquer tecla para voltar");
  tc.pushSprite(0, 0);
}

bool avisoVoltaControle = false;
void aviso(const String& t, const String& m) {
  avisoVoltaControle = tela == T_CONTROLE;
  avisoTitulo = t; avisoMsg = m; tela = T_AVISO; desenhaAviso();
}

void ocupado(const char* msg) {
  tc.fillScreen(COR_FUNDO);
  barraTopo("AGUARDE", COR_DESTAQUE);
  tc.setTextColor(WHITE, COR_FUNDO);
  tc.setTextDatum(middle_center);
  tc.drawString(msg, 120, 68);
  tc.pushSprite(0, 0);
}

void redesenha() {
  if (nivelTela == 0) return;
  switch (tela) {
    case T_LISTA: desenhaLista(); break;
    case T_CONTROLE: desenhaControle(); break;
    case T_TEXTO: desenhaTexto(); break;
    case T_AVISO: desenhaAviso(); break;
  }
}

// ================= Menu =================
void montaMenu() {
  lista.tipo = L_MENU;
  lista.titulo = "CONTROLE SAMSUNG";
  lista.itens.clear(); lista.dir.clear();
  auto add = [](const String& a, const String& b) { lista.itens.push_back(a); lista.dir.push_back(b); };
  add("Controle Infravermelho", modo == M_IR ? "*" : "");
  add("Controle Wi-Fi", modo == M_WIFI ? "*" : "");
  add("Marca da TV (IR)", nomeMarca().substring(0, 14));
  add("Apps da TV", "Wi-Fi");
  add("Digitar na TV", "Wi-Fi");
  add("Outros aparelhos", "SD");
  add("Desligar qualquer TV", "universal");
  add("Timer para desligar", timerMin ? textoTimer() : "off");
  String w = "off";
  if (webAtivo) w = WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : "ligando";
  add("Controle pelo celular", w);
  add("Rede Wi-Fi", ssid.length() ? ssid : "configurar");
  add("IP da TV", tvIp);
  add("Procurar TV na rede", "");
  add("Esquecer pareamento", "");
  add("Ajuda / teclas", "");
  lista.sel = menuSel;
}

void abreMenu() {
  modoMouse = false;
  montaMenu();
  tela = T_LISTA;
  desenhaLista();
}

void abreLista(ListaTipo tipo, const String& titulo) {
  lista.tipo = tipo; lista.titulo = titulo; lista.sel = 0;
  lista.itens.clear(); lista.dir.clear();
}

void abreAjuda() {
  abreLista(L_AJUDA, "AJUDA");
  const char* l[] = {
    "MODO IR: aponte o topo p/ TV",
    "MODO WI-FI: nao precisa apontar",
    "1a vez no Wi-Fi a TV pede",
    "PERMITIR: setas+Enter saem",
    "por IR para voce aceitar.",
    "--- teclas do controle ---",
    "; . , /  setas",
    "Enter OK   Del voltar",
    "= -  volume   ] [  canal",
    "p liga/desliga   m mudo",
    "h home  s fonte  u menu",
    "i info  g guia  e sair",
    "Fn+1..4  HDMI 1 a 4",
    "k play l pause r << f >>",
    "0-9 numeros",
    "n Netflix  y YouTube",
    "a lista de apps (Wi-Fi)",
    "d digitar na TV (Wi-Fi)",
    "c modo mouse (Wi-Fi)",
    "Tab ou ` volta ao menu",
    "--- energia ---",
    "Tela escurece em 20s e",
    "apaga em 1 min. Dorme em",
    "10 min: acorde com o G0.",
    "--- celular ---",
    "Ative 'Controle pelo celular'",
    "e abra http://controle.local",
    "ou o IP mostrado no menu.",
    "--- outras TVs ---",
    "Menu > Marca da TV: LG, TCL,",
    "Sony, Philips/AOC, Panasonic,",
    "Toshiba/Semp, Hisense, Roku,",
    "Xiaomi, CCE, Sharp, TV box,",
    "Fire TV, Apple TV, Claro TV.",
    "Wi-Fi so funciona na Samsung.",
    "'Desligar qualquer TV' manda",
    "o liga/desliga de todas.",
    "--- outros aparelhos ---",
    "Ar, som, projetor, ventilador",
    "e LED: pasta BruceIR do SD,",
    "organizada por categoria.",
  };
  for (auto s : l) { lista.itens.push_back(s); lista.dir.push_back(""); }
  tela = T_LISTA;
  desenhaLista();
}

// ================= Wi-Fi =================
bool redeAtiva() { return modo == M_WIFI || webAtivo; }

bool montaSd() {
  if (sdOk) return true;
  SPI.begin(40, 39, 14, 12);
  sdOk = SD.begin(12, SPI, 20000000);
  return sdOk;
}

// Le a rede salva pelo M5Launcher em /config.conf
bool importaWifiDoLauncher() {
  if (!montaSd()) return false;
  File f = SD.open("/config.conf");
  if (!f) return false;
  String txt = f.readString();
  f.close();
  int pos = 0;
  while ((pos = txt.indexOf("\"ssid\"", pos)) >= 0) {
    int a = txt.indexOf('"', txt.indexOf(':', pos) + 1) + 1;
    int b = txt.indexOf('"', a);
    String s = txt.substring(a, b);
    int pp = txt.indexOf("\"pwd\"", b);
    int a2 = txt.indexOf('"', txt.indexOf(':', pp) + 1) + 1;
    int b2 = txt.indexOf('"', a2);
    String p = txt.substring(a2, b2);
    pos = b2 + 1;
    if (s.length() && s != "myNetSSID") {
      ssid = s; senha = p;
      salva("ssid", ssid); salva("senha", senha);
      return true;
    }
  }
  return false;
}

void paraWs() {
  if (wsIniciado) ws.disconnect();
  wsIniciado = wsAberto = wsAutorizado = false;
}

void ligaWifi() {
  if (WiFi.status() == WL_CONNECTED) return;
  if (ssid.isEmpty()) importaWifiDoLauncher();
  if (ssid.isEmpty()) { statusRede = "sem rede"; return; }
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.begin(ssid.c_str(), senha.c_str());
  wifiDesde = millis();
  statusRede = "conectando...";
}

bool esperaWifi(unsigned long ms) {
  unsigned long t = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t < ms) delay(100);
  return WiFi.status() == WL_CONNECTED;
}

void abreListaApps();

void wsEvento(WStype_t tipo, uint8_t* payload, size_t len) {
  switch (tipo) {
    case WStype_CONNECTED:
      wsAberto = true;
      statusRede = token.length() ? "conectando TV" : "PERMITIR NA TV";
      break;
    case WStype_DISCONNECTED:
      wsAberto = wsAutorizado = false;
      statusRede = "TV offline";
      break;
    case WStype_TEXT: {
      String msg((char*)payload, len);
      if (msg.indexOf("ms.channel.connect") >= 0) {
        wsAutorizado = true;
        estadoTv = "";
        int i = msg.indexOf("\"token\":\"");
        if (i >= 0) {
          i += 9;
          String t = msg.substring(i, msg.indexOf('"', i));
          if (t.length() && t != token) { token = t; salva("token", token); }
        }
      } else if (msg.indexOf("ms.channel.unauthorized") >= 0) {
        statusRede = "TV recusou";
      } else if (msg.indexOf("ed.installedApp.get") >= 0) {
        JsonDocument doc;
        if (!deserializeJson(doc, payload, len)) {
          apps.clear();
          for (JsonObject a : doc["data"]["data"].as<JsonArray>()) {
            App ap;
            ap.nome = a["name"] | "?";
            ap.id = a["appId"] | "";
            ap.tipo = a["app_type"] | 2;
            if (ap.id.length()) apps.push_back(ap);
          }
        }
        if (aguardandoApps) { aguardandoApps = false; abreListaApps(); return; }
      } else if (msg.indexOf("ms.remote.imeStart") >= 0) {
        // A TV abriu um teclado na tela: abre a digitacao automaticamente
        if (tela == T_CONTROLE) { abreTexto(D_TV, "DIGITAR NA TV", ""); return; }
      } else if (msg.indexOf("ms.remote.imeEnd") >= 0) {
        if (tela == T_TEXTO && textoDestino == D_TV) { tela = T_CONTROLE; desenhaControle(); return; }
      }
      break;
    }
    default: break;
  }
  if (tela == T_CONTROLE) desenhaControle();
}

void iniciaWs() {
  String url = "/api/v2/channels/samsung.remote.control?name=" NOME_B64;
  if (token.length()) url += "&token=" + token;
  ws.beginSSL(tvIp.c_str(), 8002, url.c_str(), "", "");
  ws.onEvent(wsEvento);
  ws.setReconnectInterval(4000);
  ws.enableHeartbeat(15000, 3000, 2);
  wsIniciado = true;
  statusRede = "procurando TV";
}

void garanteMdns() {
  if (!mdnsOk) {
    mdnsOk = MDNS.begin("controle");
    if (mdnsOk) MDNS.addService("http", "tcp", 80);
  }
}

String procuraTv() {
  garanteMdns();
  if (!mdnsOk) return "";
  int n = MDNS.queryService("samsungmsf", "tcp");
  return n > 0 ? MDNS.address(0).toString() : "";
}

void enviaWol() {
  uint8_t mac[6];
  if (sscanf(tvMac.c_str(), "%hhx:%hhx:%hhx:%hhx:%hhx:%hhx", &mac[0], &mac[1], &mac[2], &mac[3], &mac[4], &mac[5]) != 6) return;
  uint8_t pkt[102];
  memset(pkt, 0xFF, 6);
  for (int i = 0; i < 16; i++) memcpy(pkt + 6 + i * 6, mac, 6);
  WiFiUDP udp;
  for (int r = 0; r < 3; r++) {
    udp.beginPacket(IPAddress(255, 255, 255, 255), 9);
    udp.write(pkt, sizeof(pkt));
    udp.endPacket();
  }
}

// Pergunta para a TV se esta ligada (so quando o WebSocket nao esta autorizado)
void atualizaEstadoTv() {
  if (wsAutorizado || WiFi.status() != WL_CONNECTED || nivelTela == 0) return;
  if (millis() - ultimoEstado < 10000) return;
  ultimoEstado = millis();
  HTTPClient http;
  http.setConnectTimeout(600);
  http.setTimeout(600);
  String novo;
  if (http.begin("http://" + tvIp + ":8001/api/v2/")) {
    int code = http.GET();
    if (code == 200) {
      String body = http.getString();
      novo = body.indexOf("\"PowerState\":\"on\"") >= 0 ? (wsAberto ? "PERMITIR NA TV" : "TV ligada") : "TV em espera";
    } else {
      novo = "TV desligada";
    }
    http.end();
  }
  if (novo != estadoTv) { estadoTv = novo; if (tela == T_CONTROLE) desenhaControle(); }
}

void wifiLoop() {
  if (!redeAtiva()) return;
  if (WiFi.status() != WL_CONNECTED) {
    if (wsIniciado) paraWs();
    if (!ssid.isEmpty() && millis() - wifiDesde > 15000) {
      statusRede = "sem Wi-Fi";
      WiFi.disconnect(); WiFi.begin(ssid.c_str(), senha.c_str()); wifiDesde = millis();
    } else if (ssid.isEmpty() && WiFi.getMode() == WIFI_OFF) {
      ligaWifi();
    }
    return;
  }
  if (!wsIniciado) iniciaWs();
  ws.loop();
  if (webAtivo) {
    if (!servidorIniciado) iniciaWeb();
    server.handleClient();
  }
  atualizaEstadoTv();
}

// ================= Envio =================
void wsComando(const String& json) { ws.sendTXT(json.c_str(), json.length()); }

void wsTecla(const char* key) {
  wsComando(String("{\"method\":\"ms.remote.control\",\"params\":{\"Cmd\":\"Click\",\"DataOfCmd\":\"") + key +
            "\",\"Option\":\"false\",\"TypeOfRemote\":\"SendRemoteKey\"}}");
}

void wsAbreApp(const String& id, int tipo) {
  wsComando(String("{\"method\":\"ms.channel.emit\",\"params\":{\"event\":\"ed.apps.launch\",\"to\":\"host\",\"data\":{\"appId\":\"") +
            id + "\",\"action_type\":\"" + (tipo == 4 ? "NATIVE_LAUNCH" : "DEEP_LINK") + "\"}}}");
}

void marca(const String& nome, uint16_t cor) {
  ultimoBotao = nome; corUltimo = cor;
  if (tela == T_CONTROLE) desenhaControle();
}

void enviaBotao(const Botao* b, bool daWeb) {
  bool viaRede = wsAutorizado && (modo == M_WIFI || daWeb) && marcaTv < 0;
  String origem = daWeb ? " (cel)" : "";
  if (viaRede && (b->net || b->c == 'n' || b->c == 'y')) {
    if (b->c == 'n') wsAbreApp("3201907018807", 2);
    else if (b->c == 'y') wsAbreApp("111299001912", 2);
    else wsTecla(b->net);
    marca(String(b->nome) + origem, 0x03A0);
    return;
  }
  if (marcaTv >= 0) {
    const SinalFixo* s = sinalDaMarca(marcaTv, funcDoBotao(b));
    if (!s) { marca(String(b->nome) + ": nao tem", 0x8000); return; }
    enviaFixo(*s);
    marca(String(b->nome) + origem, 0x7A00);
    return;
  }
  if (b->ir == 0) { marca(String(b->nome) + " so Wi-Fi", 0x8000); return; }
  // TV desligada no modo Wi-Fi: tenta acordar pela rede tambem
  if (b->c == 'p' && WiFi.status() == WL_CONNECTED) enviaWol();
  IrSender.sendSamsung(TV_ADDR, b->ir, 0);
  marca(String(b->nome) + (modo == M_WIFI || daWeb ? " (IR)" : "") + origem, 0x7A00);
}

void enviaTextoTv(bool fim) {
  if (!wsAutorizado) return;
  if (!fim) {
    wsComando(String("{\"method\":\"ms.remote.control\",\"params\":{\"Cmd\":\"") + base64::encode(textoBuf) +
              "\",\"DataOfCmd\":\"base64\",\"TypeOfRemote\":\"SendInputString\"}}");
  } else {
    wsComando("{\"method\":\"ms.remote.control\",\"params\":{\"TypeOfRemote\":\"SendInputEnd\"}}");
  }
}

void mouseMove(int dx, int dy) {
  if (!wsAutorizado) { marca("MOUSE: so Wi-Fi", 0x8000); return; }
  wsComando(String("{\"method\":\"ms.remote.control\",\"params\":{\"Cmd\":\"Move\",\"Position\":{\"x\":") + dx +
            ",\"y\":" + dy + ",\"Time\":\"" + millis() + "\"},\"TypeOfRemote\":\"ProcessMouseDevice\"}}");
}

void mouseClique() {
  if (!wsAutorizado) { marca("MOUSE: so Wi-Fi", 0x8000); return; }
  wsComando("{\"method\":\"ms.remote.control\",\"params\":{\"Cmd\":\"LeftClick\",\"TypeOfRemote\":\"ProcessMouseDevice\"}}");
  marca("CLIQUE", COR_MOUSE);
}

// ================= Envio IR generico =================
std::vector<uint16_t> bufRaw;

// RCA (TCL antigas): 56 kHz, 4 bits endereco + 8 bits comando + complementos
void enviaRca(uint32_t addr, uint32_t cmd) {
  uint32_t dados = ((addr & 0xF) << 20) | ((cmd & 0xFF) << 12) | ((~addr & 0xF) << 8) | (~cmd & 0xFF);
  bufRaw.clear();
  bufRaw.push_back(4000); bufRaw.push_back(4000);
  for (int i = 23; i >= 0; i--) { bufRaw.push_back(500); bufRaw.push_back((dados >> i) & 1 ? 2000 : 1000); }
  bufRaw.push_back(500);
  IrSender.sendRaw(bufRaw.data(), bufRaw.size(), 56);
  delay(8);
  IrSender.sendRaw(bufRaw.data(), bufRaw.size(), 56);
}

// Kaseikyo (Panasonic), no formato de endereco/comando do Flipper
void enviaKaseikyo(uint32_t addr, uint32_t cmd) {
  uint8_t id = (addr >> 24) & 3;
  uint16_t vendor = (addr >> 8) & 0xFFFF;
  uint8_t g1 = (addr >> 4) & 0xF, g2 = addr & 0xF;
  uint8_t vp = (vendor >> 8) ^ (vendor & 0xFF);
  vp = (vp & 0xF) ^ (vp >> 4);
  uint8_t d[6];
  d[0] = vendor & 0xFF; d[1] = vendor >> 8;
  d[2] = (vp & 0xF) | (g1 << 4);
  d[3] = (g2 & 0xF) | ((cmd & 0xF) << 4);
  d[4] = (id << 6) | ((cmd >> 4) & 0x3F);
  d[5] = d[2] ^ d[3] ^ d[4];
  bufRaw.clear();
  bufRaw.push_back(3456); bufRaw.push_back(1728);
  for (int b = 0; b < 6; b++)
    for (int i = 0; i < 8; i++) { bufRaw.push_back(432); bufRaw.push_back((d[b] >> i) & 1 ? 1296 : 432); }
  bufRaw.push_back(432);
  IrSender.sendRaw(bufRaw.data(), bufRaw.size(), 37);
}

bool enviaProto(uint8_t p, uint32_t addr, uint32_t cmd, uint16_t freq, const uint16_t* raw, uint16_t rawLen) {
  switch (p) {
    case P_RAW:
      if (!raw || !rawLen) return false;
      IrSender.sendRaw(raw, rawLen, (uint8_t)((freq ? freq : 38000) / 1000));
      return true;
    case P_NEC: IrSender.sendNEC(addr & 0xFF, cmd & 0xFF, 0); return true;
    case P_NECEXT: IrSender.sendNECRaw((addr & 0xFFFF) | ((cmd & 0xFFFF) << 16), 0); return true;
    case P_SAMSUNG: IrSender.sendSamsung(addr & 0xFF, cmd & 0xFF, 0); return true;
    case P_RC5: IrSender.sendRC5(addr & 0x1F, cmd & 0x3F, 0, true); return true;
    case P_RC5X: IrSender.sendRC5(addr & 0x1F, (cmd & 0x3F) | 0x40, 0, true); return true;
    case P_RC6: IrSender.sendRC6(addr & 0xFF, cmd & 0xFF, 0, true); return true;
    case P_SIRC: IrSender.sendSony(addr, cmd & 0x7F, 2, 12); return true;
    case P_SIRC15: IrSender.sendSony(addr, cmd & 0x7F, 2, 15); return true;
    case P_SIRC20: IrSender.sendSony(addr, cmd & 0x7F, 2, 20); return true;
    case P_RCA: enviaRca(addr, cmd); return true;
    case P_KASEIKYO: enviaKaseikyo(addr, cmd); return true;
  }
  return false;
}

bool enviaFixo(const SinalFixo& s) { return enviaProto(s.proto, s.addr, s.cmd, s.freq, s.raw, s.rawLen); }

int funcDoBotao(const Botao* b) {
  const char* nome = b->net;
  if (b->c == 'n') nome = "NETFLIX";
  if (b->c == 'y') nome = "YOUTUBE";
  if (!nome) return -1;
  for (int i = 0; i < TV_NFUNCS; i++) if (!strcmp(TV_FUNCS[i], nome)) return i;
  return -1;
}

const SinalFixo* sinalDaMarca(int marca, int func) {
  if (marca < 0 || func < 0) return nullptr;
  const MarcaTv& m = MARCAS_TV[marca];
  for (int i = 0; i < m.n; i++) if (m.sinais[i].func == func) return &m.sinais[i];
  return nullptr;
}

// Manda o liga/desliga de todas as marcas. Qualquer tecla cancela.
void desligaUniversal() {
  int total = N_POWER_UNIVERSAL + N_MARCAS_TV + 1;
  int enviados = 0;
  auto progresso = [&](int i) {
    tc.fillScreen(COR_FUNDO);
    barraTopo("DESLIGAR QUALQUER TV", COR_IR);
    tc.setTextColor(WHITE, COR_FUNDO);
    tc.setTextDatum(middle_center);
    tc.drawString("Aponte para a TV", 120, 40);
    tc.drawString(String(i) + " / " + String(total), 120, 62);
    tc.drawRect(20, 78, 200, 12, WHITE);
    tc.fillRect(22, 80, 196 * i / total, 8, COR_IR);
    rodape("qualquer tecla cancela");
    tc.pushSprite(0, 0);
  };
  auto cancelou = [&]() {
    M5Cardputer.update();
    return M5Cardputer.Keyboard.isChange() && M5Cardputer.Keyboard.isPressed();
  };
  // Samsung propria primeiro, depois as marcas embutidas, depois o banco universal
  IrSender.sendSamsung(TV_ADDR, 0x02, 0);
  progresso(++enviados); delay(150);
  for (int m = 0; m < N_MARCAS_TV; m++) {
    if (auto s = sinalDaMarca(m, 0)) enviaFixo(*s);
    progresso(++enviados); delay(150);
    if (cancelou()) { aviso("CANCELADO", "Parei no codigo " + String(enviados) + "."); return; }
  }
  for (int i = 0; i < N_POWER_UNIVERSAL; i++) {
    enviaFixo(POWER_UNIVERSAL[i]);
    if (i % 3 == 0) progresso(enviados + 1);
    enviados++;
    delay(150);
    if (cancelou()) { aviso("CANCELADO", "Parei no codigo " + String(enviados) + "."); return; }
  }
  aviso("PRONTO", "Enviei " + String(enviados) + " codigos de\nliga/desliga. Se a TV nao\nrespondeu, ela nao esta\nno banco de codigos.");
}

// ================= Timer =================
void cuidaTimer() {
  if (!timerMin) return;
  if ((long)(millis() - timerFim) >= 0) {
    timerMin = 0;
    if (wsAutorizado) wsTecla("KEY_POWER");
    else IrSender.sendSamsung(TV_ADDR, BOTAO_DESLIGA.ir, 1);
    registraAtividade();
    marca(BOTAO_DESLIGA.nome, 0x8000);
    if (tela == T_LISTA && lista.tipo == L_MENU) abreMenu();
  }
}

// ================= Pagina web (controle pelo celular) =================
const char PAGINA[] PROGMEM = R"HTML(<!doctype html><html lang="pt-br"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,user-scalable=no">
<title>Controle TV</title><style>
:root{color-scheme:dark}body{margin:0;font-family:system-ui,sans-serif;background:#111;color:#eee;padding:12px;max-width:420px;margin:auto}
h1{font-size:18px;margin:4px 0 12px}.g{display:grid;gap:8px;margin-bottom:12px}.g3{grid-template-columns:repeat(3,1fr)}.g4{grid-template-columns:repeat(4,1fr)}
button{font-size:16px;padding:14px 0;border:0;border-radius:12px;background:#2a2a2a;color:#eee;-webkit-tap-highlight-color:transparent}
button:active{background:#0a84ff}.p{background:#b3261e}.ok{background:#0a84ff}.x{visibility:hidden}
input{width:100%;box-sizing:border-box;font-size:16px;padding:12px;border-radius:12px;border:1px solid #444;background:#1c1c1c;color:#eee}
#s{font-size:13px;color:#888;margin:8px 0}</style></head><body>
<h1>Controle Samsung BU8000</h1>
<div class="g g3"><button class="p" onclick="k('p')">Liga/Desl</button><button onclick="k('s')">Fonte</button><button onclick="k('m')">Mudo</button></div>
<div class="g g4"><button onclick="k('H1')">HDMI1</button><button onclick="k('H2')">HDMI2</button><button onclick="k('H3')">HDMI3</button><button onclick="k('H4')">HDMI4</button></div>
<div class="g g3"><button onclick="k('h')">Home</button><button onclick="k(';')">&#9650;</button><button onclick="k('u')">Menu</button>
<button onclick="k(',')">&#9664;</button><button class="ok" onclick="k('ENTER')">OK</button><button onclick="k('/')">&#9654;</button>
<button onclick="k('DEL')">Voltar</button><button onclick="k('.')">&#9660;</button><button onclick="k('e')">Sair</button></div>
<div class="g g4"><button onclick="k('=')">Vol +</button><button onclick="k('-')">Vol -</button><button onclick="k(']')">Ch +</button><button onclick="k('[')">Ch -</button></div>
<div class="g g4"><button onclick="k('r')">&#9194;</button><button onclick="k('k')">&#9654;</button><button onclick="k('l')">&#10074;&#10074;</button><button onclick="k('f')">&#9193;</button></div>
<div class="g g3"><button onclick="k('1')">1</button><button onclick="k('2')">2</button><button onclick="k('3')">3</button>
<button onclick="k('4')">4</button><button onclick="k('5')">5</button><button onclick="k('6')">6</button>
<button onclick="k('7')">7</button><button onclick="k('8')">8</button><button onclick="k('9')">9</button>
<button class="x"></button><button onclick="k('0')">0</button><button onclick="k('i')">Info</button></div>
<div class="g g3"><button onclick="k('n')">Netflix</button><button onclick="k('y')">YouTube</button><button onclick="k('g')">Guia</button></div>
<input id="t" placeholder="Digitar na TV (Wi-Fi)" oninput="fetch('/t?s='+encodeURIComponent(this.value))" onkeydown="if(event.key=='Enter'){fetch('/te');this.value=''}">
<div id="s"></div>
<script>function k(c){fetch('/k?c='+encodeURIComponent(c)).then(r=>r.text()).then(t=>s.textContent=t).catch(e=>s.textContent='sem conexao')}</script>
</body></html>)HTML";

void iniciaWeb() {
  server.on("/", []() { server.send_P(200, "text/html; charset=utf-8", PAGINA); });
  server.on("/k", []() {
    String c = server.arg("c");
    const Botao* b = nullptr;
    if (c == "ENTER") b = achaBotao('\n');
    else if (c == "DEL") b = achaBotao('\b');
    else if (c.length() == 2 && c[0] == 'H') b = achaHdmi(c[1]);
    else if (c.length() == 1) b = achaBotao(c[0]);
    if (!b) { server.send(404, "text/plain", "tecla?"); return; }
    registraAtividade();
    enviaBotao(b, true);
    server.send(200, "text/plain; charset=utf-8", ultimoBotao);
  });
  server.on("/t", []() {
    if (!wsAutorizado) { server.send(200, "text/plain", "digitar precisa do Wi-Fi autorizado na TV"); return; }
    textoBuf = server.arg("s");
    enviaTextoTv(false);
    server.send(200, "text/plain", "ok");
  });
  server.on("/te", []() { enviaTextoTv(true); textoBuf = ""; server.send(200, "text/plain", "ok"); });
  server.begin();
  garanteMdns();
  servidorIniciado = true;
}

// ================= Apps =================
void abreListaApps() {
  abreLista(L_APPS, "APPS DA TV");
  for (auto& a : apps) { lista.itens.push_back(a.nome); lista.dir.push_back(""); }
  tela = T_LISTA;
  desenhaLista();
}

bool exigeWifiAutorizado() {
  if (wsAutorizado) return true;
  aviso("PRECISA DO WI-FI", "Entre em 'Controle Wi-Fi' e\nespere 'TV conectada' no\ntopo. Na 1a vez, aceite o\nPERMITIR na TV (setas+Enter).");
  return false;
}

void pedeApps() {
  if (!exigeWifiAutorizado()) return;
  if (!apps.empty()) { abreListaApps(); return; }
  ocupado("Pedindo lista de apps a TV...");
  aguardandoApps = true;
  appsPedidoEm = millis();
  wsComando("{\"method\":\"ms.channel.emit\",\"params\":{\"event\":\"ed.installedApp.get\",\"to\":\"host\"}}");
}

// ================= Outros aparelhos (.ir do SD) =================
uint32_t hexBytes(const String& s) {
  uint32_t v = 0; int shift = 0, i = 0;
  while (i < (int)s.length() && shift < 32) {
    while (i < (int)s.length() && s[i] == ' ') i++;
    if (i + 1 >= (int)s.length() + 1) break;
    String b = s.substring(i, i + 2);
    if (b.length() < 2) break;
    v |= (uint32_t)strtoul(b.c_str(), nullptr, 16) << shift;
    shift += 8; i += 2;
  }
  return v;
}

void abrePasta(const String& caminho) {
  if (!montaSd()) { aviso("SEM CARTAO", "Coloque o cartao SD com a\npasta BruceIR (biblioteca\nde controles)."); return; }
  File d = SD.open(caminho);
  if (!d || !d.isDirectory()) {
    if (caminho == PASTA_RAIZ) { aviso("SEM BIBLIOTECA", "Nao achei a pasta BruceIR\nno cartao SD."); return; }
    abrePasta(PASTA_RAIZ); return;
  }
  pastaAtual = caminho;
  std::vector<std::pair<String, bool>> itens;
  File f;
  while ((f = d.openNextFile())) {
    String n = f.name();
    bool dir = f.isDirectory();
    if (!n.startsWith(".") && (dir || n.endsWith(".ir"))) itens.push_back({n, dir});
    f.close();
  }
  d.close();
  std::sort(itens.begin(), itens.end(), [](const std::pair<String, bool>& a, const std::pair<String, bool>& b) {
    if (a.second != b.second) return a.second;
    return a.first.compareTo(b.first) < 0;
  });
  String titulo = caminho == PASTA_RAIZ ? String("OUTROS APARELHOS") : caminho.substring(caminho.lastIndexOf('/') + 1);
  titulo.toUpperCase();
  abreLista(L_ARQS, titulo);
  arquivosIr.clear(); ehPasta.clear();
  for (auto& it : itens) {
    String n = it.first;
    if (!it.second) n.replace(".ir", "");
    lista.itens.push_back(n);
    lista.dir.push_back(it.second ? ">" : "");
    arquivosIr.push_back(caminho + "/" + it.first);
    ehPasta.push_back(it.second);
  }
  tela = T_LISTA;
  desenhaLista();
}

void listaArquivosIr() { abrePasta(pastaAtual); }

void carregaArquivoIr(const String& caminho) {
  sinais.clear();
  File f = SD.open(caminho);
  if (!f) { aviso("ERRO", "Nao abriu o arquivo."); return; }
  IrSinal atual; bool tem = false;
  auto fecha = [&]() { if (tem && atual.nome.length()) sinais.push_back(atual); atual = IrSinal(); atual.freq = 38000; tem = false; };
  atual.freq = 38000;
  while (f.available()) {
    String l = f.readStringUntil('\n'); l.trim();
    if (l.startsWith("#")) { fecha(); continue; }
    int c = l.indexOf(':');
    if (c < 0) continue;
    String k = l.substring(0, c), v = l.substring(c + 1); v.trim();
    if (k == "name") { if (tem) fecha(); atual.nome = v; tem = true; }
    else if (k == "type") atual.raw = v == "raw";
    else if (k == "protocol") atual.proto = v;
    else if (k == "address") atual.addr = hexBytes(v);
    else if (k == "command") atual.cmd = hexBytes(v);
    else if (k == "frequency") atual.freq = v.toInt();
    else if (k == "data") atual.dados = v;
  }
  fecha();
  f.close();
  arquivoAtual = caminho.substring(caminho.lastIndexOf('/') + 1);
  arquivoAtual.replace(".ir", "");
  abreLista(L_SINAIS, arquivoAtual);
  for (auto& s : sinais) { lista.itens.push_back(s.nome); lista.dir.push_back(s.raw ? "raw" : s.proto); }
  tela = T_LISTA;
  desenhaLista();
}

bool enviaSinal(const IrSinal& s) {
  if (s.raw) {
    std::vector<uint16_t> buf;
    int i = 0; String d = s.dados + " ";
    while (i < (int)d.length()) {
      int j = d.indexOf(' ', i);
      if (j < 0) break;
      if (j > i) buf.push_back((uint16_t)abs(d.substring(i, j).toInt()));
      i = j + 1;
    }
    return enviaProto(P_RAW, 0, 0, s.freq, buf.data(), buf.size());
  }
  struct { const char* n; uint8_t p; } mapa[] = {
    {"NEC", P_NEC}, {"NECext", P_NECEXT}, {"Samsung32", P_SAMSUNG}, {"RC5", P_RC5}, {"RC5X", P_RC5X},
    {"RC6", P_RC6}, {"SIRC", P_SIRC}, {"SIRC15", P_SIRC15}, {"SIRC20", P_SIRC20}, {"RCA", P_RCA},
    {"Kaseikyo", P_KASEIKYO},
  };
  for (auto& m : mapa) if (s.proto == m.n) return enviaProto(m.p, s.addr, s.cmd, 0, nullptr, 0);
  return false;
}

void abreMarcas() {
  abreLista(L_MARCAS, "MARCA DA TV (IR)");
  lista.itens.push_back("Samsung (BU8000 e outras)");
  lista.dir.push_back(marcaTv < 0 ? "*" : "");
  for (int i = 0; i < N_MARCAS_TV; i++) {
    lista.itens.push_back(MARCAS_TV[i].nome);
    lista.dir.push_back(marcaTv == i ? "*" : String(MARCAS_TV[i].n) + " bt");
  }
  lista.sel = marcaTv + 1;
  tela = T_LISTA;
  desenhaLista();
}

// ================= Acoes =================
void entraControle(Modo m) {
  modo = m; salvaModo();
  modoMouse = false;
  ultimoBotao = "PRONTO"; corUltimo = 0x4208;
  if (m == M_WIFI) {
    ligaWifi();
  } else if (!webAtivo) {
    paraWs();
    WiFi.disconnect(true); WiFi.mode(WIFI_OFF);
  }
  tela = T_CONTROLE;
  desenhaControle();
}

void abreTexto(Destino d, const String& titulo, const String& inicial) {
  textoDestino = d; textoTitulo = titulo; textoBuf = inicial;
  tela = T_TEXTO;
  desenhaTexto();
}

void abreTimer() {
  abreLista(L_TIMER, "DESLIGAR A TV EM...");
  for (int m : TIMER_OPCOES) {
    lista.itens.push_back(m ? String(m) + " minutos" : String("Desligado"));
    lista.dir.push_back(m == timerMin ? "*" : "");
  }
  tela = T_LISTA;
  desenhaLista();
}

void escolheMenu(int item) {
  menuSel = item;
  switch (item) {
    case MI_IR: entraControle(M_IR); break;
    case MI_WIFI: entraControle(M_WIFI); break;
    case MI_APPS:
      if (modo != M_WIFI) { entraControle(M_WIFI); aviso("WI-FI LIGADO", "Mudei para o modo Wi-Fi.\nQuando aparecer 'TV conectada'\naperte 'a' para ver os apps."); break; }
      pedeApps();
      break;
    case MI_DIGITAR:
      if (modo != M_WIFI) { entraControle(M_WIFI); aviso("WI-FI LIGADO", "Mudei para o modo Wi-Fi.\nQuando aparecer 'TV conectada'\naperte 'd' para digitar."); break; }
      if (exigeWifiAutorizado()) abreTexto(D_TV, "DIGITAR NA TV", "");
      break;
    case MI_OUTROS: abrePasta(PASTA_RAIZ); break;
    case MI_MARCA: abreMarcas(); break;
    case MI_UNIVERSAL: desligaUniversal(); break;
    case MI_TIMER: abreTimer(); break;
    case MI_WEB:
      webAtivo = !webAtivo; salvaWeb();
      if (webAtivo) {
        ocupado("Ligando Wi-Fi...");
        ligaWifi();
        if (esperaWifi(12000)) {
          iniciaWeb();
          aviso("CONTROLE PELO CELULAR", "No celular (mesmo Wi-Fi) abra:\n\nhttp://" + WiFi.localIP().toString() +
                "\nou http://controle.local\n\nO Cardputer repassa para a TV.\nFica ligado: nao dorme.");
        } else {
          aviso("ERRO", "Nao conectou no Wi-Fi.\nConfigure a rede no menu.");
        }
      } else {
        if (servidorIniciado) { server.stop(); servidorIniciado = false; }
        if (modo == M_IR) { paraWs(); WiFi.disconnect(true); WiFi.mode(WIFI_OFF); }
        abreMenu();
      }
      break;
    case MI_REDE:
      ocupado("Procurando redes Wi-Fi...");
      paraWs();
      WiFi.mode(WIFI_STA); WiFi.disconnect();
      {
        int n = WiFi.scanNetworks();
        abreLista(L_REDES, "ESCOLHA A REDE WI-FI");
        for (int i = 0; i < n; i++) { lista.itens.push_back(WiFi.SSID(i)); lista.dir.push_back(String(WiFi.RSSI(i))); }
      }
      tela = T_LISTA; desenhaLista();
      break;
    case MI_IP: abreTexto(D_IP, "IP DA TV", tvIp); break;
    case MI_PROCURAR: {
      ocupado("Procurando a TV na rede...");
      ligaWifi();
      if (!esperaWifi(12000)) { aviso("ERRO", "Nao conectou no Wi-Fi.\nConfigure a rede no menu."); break; }
      String ip = procuraTv();
      if (ip.length()) { tvIp = ip; salva("tvip", tvIp); paraWs(); aviso("TV ENCONTRADA", "IP: " + ip); }
      else aviso("NAO ACHEI", "TV nao respondeu na rede.\nConfira se esta ligada e\nno mesmo Wi-Fi.");
      if (!redeAtiva()) { WiFi.disconnect(true); WiFi.mode(WIFI_OFF); }
      break;
    }
    case MI_ESQUECER:
      token = ""; salva("token", ""); paraWs();
      aviso("PAREAMENTO", "Pareamento apagado.\nNo modo Wi-Fi a TV vai\npedir PERMITIR de novo.");
      break;
    case MI_AJUDA: abreAjuda(); break;
  }
}

// ================= Teclado =================
unsigned long inicioSegurar = 0, ultimoRepete = 0;

bool ehVoltar(Keyboard_Class::KeysState& st) {
  if (st.tab) return true;
  for (char c : st.word) if (c == '`') return true;
  return false;
}

void voltaDaLista() {
  switch (lista.tipo) {
    case L_SINAIS: abrePasta(pastaAtual); break;
    case L_ARQS:
      if (pastaAtual == PASTA_RAIZ) abreMenu();
      else abrePasta(pastaAtual.substring(0, pastaAtual.lastIndexOf('/')));
      break;
    case L_MENU: break;
    default: abreMenu(); break;
  }
}

void teclaLista(Keyboard_Class::KeysState& st) {
  if (ehVoltar(st)) { voltaDaLista(); return; }
  int n = lista.itens.size();
  for (char c : st.word) {
    if (n && c == ';') lista.sel = (lista.sel + n - 1) % n;
    if (n && c == '.') lista.sel = (lista.sel + 1) % n;
  }
  if (lista.tipo == L_MENU) menuSel = lista.sel;
  if (st.enter && n > 0) {
    int s = lista.sel;
    switch (lista.tipo) {
      case L_MENU: escolheMenu(s); return;
      case L_REDES:
        ssid = lista.itens[s]; salva("ssid", ssid);
        abreTexto(D_SENHA, "SENHA DE " + ssid, "");
        return;
      case L_APPS:
        wsAbreApp(apps[s].id, apps[s].tipo);
        tela = T_CONTROLE;
        marca("ABRINDO " + apps[s].nome, 0x03A0);
        return;
      case L_ARQS:
        if (ehPasta[s]) abrePasta(arquivosIr[s]);
        else carregaArquivoIr(arquivosIr[s]);
        return;
      case L_MARCAS:
        marcaTv = s - 1; salvaMarca();
        if (marcaTv >= 0 && modo == M_WIFI) { modo = M_IR; salvaModo(); }
        entraControle(M_IR);
        marca("MARCA: " + nomeMarca(), 0x4208);
        return;
      case L_SINAIS: {
        bool ok = enviaSinal(sinais[s]);
        lista.dir[s] = ok ? "enviado" : "nao suportado";
        break;
      }
      case L_TIMER:
        timerMin = TIMER_OPCOES[s];
        timerFim = millis() + (unsigned long)timerMin * 60000UL;
        abreMenu();
        return;
      default: break;
    }
  }
  desenhaLista();
}

void teclaControle(Keyboard_Class::KeysState& st) {
  if (ehVoltar(st)) { abreMenu(); return; }
  if (st.del) { enviaBotao(achaBotao('\b'), false); return; }
  if (modoMouse) {
    if (st.enter) { mouseClique(); return; }
    for (char c : st.word) {
      char l = tolower(c);
      if (l == 'c') { modoMouse = false; marca("MODO CONTROLE", 0x4208); return; }
      if (l == ';') { mouseMove(0, -15); return; }
      if (l == '.') { mouseMove(0, 15); return; }
      if (l == ',') { mouseMove(-15, 0); return; }
      if (l == '/') { mouseMove(15, 0); return; }
    }
    return;
  }
  if (st.enter) { enviaBotao(achaBotao('\n'), false); return; }
  for (char c : st.word) {
    char l = tolower(c);
    if (st.fn) { if (auto h = achaHdmi(l)) { enviaBotao(h, false); return; } }
    if (l == 'a') { pedeApps(); return; }
    if (l == 'd') { if (exigeWifiAutorizado()) abreTexto(D_TV, "DIGITAR NA TV", ""); return; }
    if (l == 'c') {
      if (!wsAutorizado) { marca("MOUSE: so Wi-Fi", 0x8000); return; }
      modoMouse = true; marca("MODO MOUSE", COR_MOUSE); return;
    }
    if (auto b = achaBotao(l)) { enviaBotao(b, false); return; }
  }
}

void teclaTexto(Keyboard_Class::KeysState& st) {
  if (st.tab) {
    if (textoDestino == D_TV) { enviaTextoTv(true); tela = T_CONTROLE; desenhaControle(); }
    else abreMenu();
    return;
  }
  if (st.enter) {
    switch (textoDestino) {
      case D_SENHA:
        senha = textoBuf; salva("senha", senha);
        ocupado("Conectando no Wi-Fi...");
        WiFi.disconnect();
        ligaWifi();
        if (esperaWifi(12000)) aviso("WI-FI OK", "Conectado em " + ssid + "\nIP: " + WiFi.localIP().toString());
        else aviso("ERRO", "Nao conectou em " + ssid + ".\nConfira a senha.");
        break;
      case D_IP:
        tvIp = textoBuf; tvIp.trim(); salva("tvip", tvIp); paraWs();
        abreMenu();
        break;
      case D_TV:
        enviaTextoTv(true);
        tela = T_CONTROLE;
        marca("TEXTO ENVIADO", 0x03A0);
        break;
    }
    return;
  }
  bool mudou = false;
  if (st.del) { if (textoBuf.length()) { textoBuf.remove(textoBuf.length() - 1); mudou = true; } }
  else for (char c : st.word) { textoBuf += c; mudou = true; }
  if (mudou && textoDestino == D_TV) enviaTextoTv(false);
  desenhaTexto();
}

void trataTecla(Keyboard_Class::KeysState& st) {
  switch (tela) {
    case T_LISTA: teclaLista(st); break;
    case T_CONTROLE: teclaControle(st); break;
    case T_TEXTO: teclaTexto(st); break;
    case T_AVISO:
      if (avisoVoltaControle) { tela = T_CONTROLE; desenhaControle(); }
      else abreMenu();
      break;
  }
}

// Segurar repete setas/volume/canal; no modo mouse acelera
void repeticao() {
  auto& kb = M5Cardputer.Keyboard;
  if (!kb.isPressed()) return;
  unsigned long agora = millis(), segurando = agora - inicioSegurar;
  if (tela == T_CONTROLE) {
    if (modoMouse) {
      if (segurando > 250 && agora - ultimoRepete > 60) {
        int passo = segurando > 1500 ? 45 : segurando > 700 ? 25 : 12;
        auto st = kb.keysState();
        for (char c : st.word) {
          char l = tolower(c);
          if (l == ';') mouseMove(0, -passo);
          else if (l == '.') mouseMove(0, passo);
          else if (l == ',') mouseMove(-passo, 0);
          else if (l == '/') mouseMove(passo, 0);
          else continue;
          ultimoRepete = agora; break;
        }
      }
      return;
    }
    if (segurando > 450 && agora - ultimoRepete > 150) {
      auto st = kb.keysState();
      for (char c : st.word) {
        auto b = achaBotao(tolower(c));
        if (b && b->repete) { enviaBotao(b, false); ultimoRepete = agora; break; }
      }
    }
  } else if (tela == T_LISTA && segurando > 450 && agora - ultimoRepete > 120) {
    auto st = kb.keysState();
    int n = lista.itens.size();
    for (char c : st.word) {
      if (n && c == ';') lista.sel = (lista.sel + n - 1) % n;
      else if (n && c == '.') lista.sel = (lista.sel + 1) % n;
      else continue;
      if (lista.tipo == L_MENU) menuSel = lista.sel;
      ultimoRepete = agora; desenhaLista(); break;
    }
  }
}

// ================= Principal =================
void setup() {
  Serial.begin(115200);
  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);
  // O ADV ja inicia deitado; so corrige se vier em pe
  if (M5Cardputer.Display.width() < M5Cardputer.Display.height())
    M5Cardputer.Display.setRotation(M5Cardputer.Display.getRotation() ^ 1);
  M5Cardputer.Display.setBrightness(BRILHO);
  tc.setColorDepth(16);
  tc.createSprite(240, 135);
  IrSender.begin(IR_PIN);
  carregaPrefs();
  atualizaBateria(true);
  ultimaAtividade = millis();
  menuSel = modo == M_WIFI ? MI_WIFI : MI_IR;
  if (webAtivo) ligaWifi();
  abreMenu();
  // Mostra o motivo se o ultimo reinicio foi por problema
  esp_reset_reason_t motivo = esp_reset_reason();
  Serial.printf("[CTV] reset=%d bateria=%d\n", (int)motivo, bateria);
  if (motivo == ESP_RST_BROWNOUT) {
    aviso("BATERIA FRACA", "Reiniciou por falta de energia\n(bateria " + textoBateria() + ").\nCarregue o Cardputer ou use\no modo IR (gasta menos).");
  } else if (motivo == ESP_RST_PANIC || motivo == ESP_RST_INT_WDT || motivo == ESP_RST_TASK_WDT || motivo == ESP_RST_WDT) {
    aviso("REINICIOU POR ERRO", "O programa travou (codigo " + String((int)motivo) + ").\nLigue no USB e me mande o log.");
  }
  Serial.println("[CTV] pronto");
}

unsigned long ultimoRefresh = 0;

void loop() {
  M5Cardputer.update();
  wifiLoop();
  cuidaTimer();

  auto& kb = M5Cardputer.Keyboard;
  if (kb.isChange() && kb.isPressed()) {
    bool soAcordou = registraAtividade();
    inicioSegurar = ultimoRepete = millis();
    if (soAcordou) { redesenha(); return; }
    auto st = kb.keysState();
    trataTecla(st);
    return;
  }
  if (kb.isPressed()) { ultimaAtividade = millis(); repeticao(); }

  if (aguardandoApps && millis() - appsPedidoEm > 6000) {
    aguardandoApps = false;
    aviso("SEM RESPOSTA", "A TV nao mandou a lista\nde apps. Tente de novo.");
  }

  // Atualiza bateria, timer e status a cada 2 s
  if (millis() - ultimoRefresh > 2000) {
    ultimoRefresh = millis();
    int antes = bateria;
    atualizaBateria();
    static String statusAntes, timerAntes;
    String s = textoStatusRede(), t = textoTimer();
    if (bateria != antes || s != statusAntes || t != timerAntes) {
      statusAntes = s; timerAntes = t;
      if (tela == T_CONTROLE || (tela == T_LISTA && lista.tipo == L_MENU)) {
        if (tela == T_LISTA) { int sel = lista.sel; montaMenu(); lista.sel = sel; }
        redesenha();
      }
    }
  }

  cuidaEnergia();
}
