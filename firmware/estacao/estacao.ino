/*
  Ficheiro:  estacao.ino
  Proposito: programa da estacao meteorologica da Quinta do Colegio de Sao Goncalo
  Autores:   Rodrigo Borges, Jose Bras, Joao Segadaes (Grupo 2 - 121C)
  Data:      06/12/2026
  Versao:    v1.0 - maquina de estados da Fase 4 e tratamento de erros (Etapa 5)

  Estados (Fase 4, Etapa 5): ARRANQUE -> REPOUSO -> MEDIR -> REGISTAR -> ENVIAR -> REPOUSO
                             REPOUSO -> CONTAR_CHUVA -> REPOUSO (basculacao durante o sono)
                             MEDIR / REGISTAR -> ERRO -> (passo seguinte do ciclo)
  Na simulacao (Wokwi) usa-se SIMULACAO 1: ver a explicacao junto do #define.
*/

#include <Wire.h>
#include <SPI.h>
#include <SD.h>
#include "RTClib.h"
#include "DHTesp.h"
#include <Adafruit_BMP085.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Preferences.h>
#include <time.h>
#include "driver/rtc_io.h"

// ================= Configuracao =================
// O Wokwi nao simula o sono profundo: reinicia a placa logo (TG1WDT_SYS_RESET) e apaga a memoria RTC.
// Com SIMULACAO 1 a placa "finge" que dorme (sensores e Wi-Fi desligados, espera pelo relogio).
// Na estacao real poe-se SIMULACAO 0 e usa-se o sono profundo verdadeiro.
#define SIMULACAO 1

const uint32_t INTERVALO_PADRAO_S = 20;          // 20 s na simulacao (600 s = 10 min na estacao real)
const uint32_t FATOR_BATERIA_FRACA = 3;          // bateria fraca: intervalo 3 vezes maior (10 -> 30 min)
const float LIMIAR_GEADA_PADRAO = 2.0;           // C: abaixo disto envia aviso de geada
const float HISTERESE_GEADA = 1.0;               // so volta a avisar depois de subir 1 C acima do limiar
const unsigned long ESPERA_SENSORES_MS = 1000;   // tempo para os sensores arrancarem depois de ligados
const unsigned long JANELA_VENTO_MS = 10000;     // o vento e medido durante 10 s em cada ciclo
const unsigned long DEBOUNCE_MS = 50;            // ignora os ressaltos do contacto
const int TENTATIVAS_SENSOR = 3;                 // Fase 4: sensor sem resposta ao fim de 3 tentativas
const float MM_POR_BASCULACAO = 0.28;            // pluviometro: 0,28 mm por basculacao
const float KMH_POR_IMPULSO_S = 2.4;             // anemometro: 1 impulso/s = 2,4 km/h
const float FATOR_DIVISOR = 1.45;                // divisor da bateria: (100k + 220k) / 220k
const float BAT_FRACA_V = 3.4;
const float BAT_CRITICA_V = 3.2;
const uint32_t DESVIO_MAX_RELOGIO_S = 120;       // Fase 4: acerta o relogio se diferir mais de 2 min do NTP

// Limites plausiveis (Fase 4, tabela 6.4): fora disto a leitura e invalida
const float T_MIN_PLAUSIVEL = -20.0;
const float T_MAX_PLAUSIVEL = 60.0;
const float HR_MIN_PLAUSIVEL = 0.0;
const float HR_MAX_PLAUSIVEL = 100.0;
const float P_MIN_PLAUSIVEL = 870.0;
const float P_MAX_PLAUSIVEL = 1085.0;

// Pinos (Fase 4, tabela de pinos)
const int PINO_SD_CS = 5;
const int PINO_DHT = 15;
const int PINO_CHUVA = 27;       // pino RTC: pode acordar a placa (ext0)
const int PINO_VENTO = 26;
const int PINO_LED = 2;
const int PINO_SENSORES = 32;    // porta do MOSFET P: LOW = sensores e cartao ligados
const int PINO_BATERIA = 35;
const int PINO_TESTE_REDE = 4;   // so na simulacao: interruptor que imita o router desligado (LOW = sem rede)

// Comunicacao
const char* REDE = "Wokwi-GUEST";
const char* PASSWORD = "";
const char* SERVIDOR = "http://httpbin.org/post";          // servidor de testes (devolve o que recebe)
const char* SERVIDOR_AVISOS = "http://httpbin.org/post";   // na estacao real: notificacao no telemovel
const char* URL_CONFIG = "https://raw.githubusercontent.com/rodrigocostaborges/estacao-meteorologica-grupo2/main/config/config.txt";
const char* SERVIDOR_NTP = "pool.ntp.org";
// Fase 4: desiste ao fim de 15 s. No Wokwi a ligacao pode demorar mais (ver teste 7): 30 s
const unsigned long LIMITE_LIGACAO_MS = SIMULACAO ? 30000 : 15000;

const char* FICHEIRO_PENDENTES = "/pendentes.csv";   // registos ainda nao enviados

// ================= Estado do programa =================
enum Estado { ARRANQUE, REPOUSO, CONTAR_CHUVA, MEDIR, REGISTAR, ENVIAR, ERRO };
const char* NOMES_ESTADOS[] = { "ARRANQUE", "REPOUSO", "CONTAR_CHUVA", "MEDIR", "REGISTAR", "ENVIAR", "ERRO" };
Estado estado = ARRANQUE;
Estado estadoDepoisDoErro = REPOUSO;   // o ERRO continua com o que funciona (passo seguinte do ciclo)

// Resultado de uma medicao (a leitura e separada da decisao e da atuacao)
struct Medicao {
  float temperatura, humidade, pressao, vento, chuva, bateria;
  bool temperaturaOk, humidadeOk, pressaoOk, bateriaOk;
};
Medicao medicao;

RTC_DS1307 relogio;
DHTesp sensorTH;
Adafruit_BMP085 sensorPressao;
Preferences memoria;    // configuracao guardada na flash (nao se perde ao desligar)

bool relogioOk = false;
bool cartaoOk = false;
bool pressaoIniciada = false;
uint32_t intervaloS = INTERVALO_PADRAO_S;
float limiarGeada = LIMIAR_GEADA_PADRAO;
int errosNoCiclo = 0;
String errosDoCiclo = "";        // codigos dos erros, para o registo e para o LED
String pendentesEmMemoria = "";  // usado so se o cartao falhar: os dados seguem diretamente pela rede
unsigned long inicioPasso = 0;   // millis() do inicio do passo atual (MEDIR tem varios passos)
int passoMedicao = 0;
uint32_t horaDoCiclo = 0;        // hora (unix) a que o ciclo comecou

// Memoria RTC: sobrevive ao sono profundo (a RAM normal e apagada)
RTC_DATA_ATTR unsigned long chuvaDuranteSono = 0;
RTC_DATA_ATTR uint32_t proximoCiclo = 0;
RTC_DATA_ATTR unsigned long ciclosFeitos = 0;
RTC_DATA_ATTR bool avisoGeadaAtivo = false;
RTC_DATA_ATTR bool avisoBateriaEnviado = false;
RTC_DATA_ATTR uint32_t ultimoAcertoNTP = 0;

// ================= Interrupcoes: chuva e vento =================
volatile unsigned long impulsosChuva = 0;
volatile unsigned long impulsosVento = 0;
volatile unsigned long ultimaMudancaChuva = 0;
volatile unsigned long ultimaMudancaVento = 0;
volatile int nivelAnteriorChuva = HIGH;
volatile int nivelAnteriorVento = HIGH;

// Conta um impulso quando o contacto fecha depois de ter estado estavel durante DEBOUNCE_MS
// (os ressaltos ao carregar e ao largar nao contam a dobrar - erro do teste 3).
// Se o impulso for tao curto que o pino ja voltou a HIGH quando a interrupcao o le,
// o nivel lido e igual ao anterior: houve um impulso completo e tambem conta (v0.4).
void IRAM_ATTR tratarImpulso(int pino, volatile int &nivelAnterior, volatile unsigned long &ultimaMudanca,
                             volatile unsigned long &contador) {
  unsigned long agora = millis();
  int nivel = digitalRead(pino);
  bool estavel = agora - ultimaMudanca >= DEBOUNCE_MS;
  bool fechou = (nivel == LOW && nivelAnterior == HIGH);
  bool impulsoCurto = (nivel == nivelAnterior && nivel == HIGH);
  if (estavel && (fechou || impulsoCurto)) contador++;
  nivelAnterior = nivel;
  ultimaMudanca = agora;
}

void IRAM_ATTR interrupcaoChuva() { tratarImpulso(PINO_CHUVA, nivelAnteriorChuva, ultimaMudancaChuva, impulsosChuva); }
void IRAM_ATTR interrupcaoVento() { tratarImpulso(PINO_VENTO, nivelAnteriorVento, ultimaMudancaVento, impulsosVento); }

// Copia e repoe um contador sem ser interrompido a meio
unsigned long lerEZerar(volatile unsigned long &contador) {
  noInterrupts();
  unsigned long n = contador;
  contador = 0;
  interrupts();
  return n;
}

// ================= Estados: transicao e erro =================
void mudarEstado(Estado novo) {
  Serial.printf("ESTADO: %s -> %s\n", NOMES_ESTADOS[estado], NOMES_ESTADOS[novo]);
  estado = novo;
  inicioPasso = millis();
}

// Regista o erro e vai para o estado ERRO; depois o ciclo continua em "seguinte"
void assinalarErro(const String &codigo, Estado seguinte) {
  errosNoCiclo++;
  if (errosDoCiclo.length() > 0) errosDoCiclo += ";";
  errosDoCiclo += codigo;
  estadoDepoisDoErro = seguinte;
  mudarEstado(ERRO);
}

// ================= Relogio =================
String horaISO() {
  DateTime t = relogio.now();
  char texto[21];
  sprintf(texto, "%04d-%02d-%02dT%02d:%02d:%02dZ", t.year(), t.month(), t.day(), t.hour(), t.minute(), t.second());
  return String(texto);
}

// Fase 4, 6.3: um ficheiro por mes (AAAA-MM.csv)
String ficheiroDoMes() {
  DateTime t = relogio.now();
  char nome[14];
  sprintf(nome, "/%04d-%02d.csv", t.year(), t.month());
  return String(nome);
}

// ================= Registo =================
bool iniciarCartao() {
  if (!SD.begin(PINO_SD_CS)) return false;
  String nome = ficheiroDoMes();
  if (!SD.exists(nome)) {
    File f = SD.open(nome, FILE_WRITE);
    if (!f) return false;
    f.println(F("data_hora,grandeza,valor,unidade,estado"));
    f.close();
  }
  return true;
}

// Escreve uma linha no ficheiro do mes e na lista de pendentes.
// Se o cartao falhar, a linha fica em memoria para seguir diretamente pela rede (Fase 4, 6.4).
bool escreverLinha(const String &linha) {
  Serial.println("REGISTO: " + linha);
  if (cartaoOk) {
    File f = SD.open(ficheiroDoMes(), FILE_APPEND);
    if (f) {
      f.println(linha);
      f.close();
      File p = SD.open(FICHEIRO_PENDENTES, FILE_APPEND);
      if (p) { p.println(linha); p.close(); }
      return true;
    }
    cartaoOk = false;
  }
  pendentesEmMemoria += linha + "\n";
  return false;
}

// Valor invalido: campo vazio e estado INV (nao se inventa um valor)
bool guardarMedicao(const char* grandeza, float valor, const char* unidade, bool valido, int casas = 1) {
  String linha = horaISO() + "," + grandeza + "," + (valido ? String(valor, casas) : String("")) + "," +
                 unidade + "," + (valido ? "OK" : "INV");
  return escreverLinha(linha);
}

// Eventos (SENSOR_FALHA, SD_FALHA, BAT_FRACA, RELOGIO, ARRANQUE) ficam no mesmo ficheiro
bool registarEvento(const String &codigo, float valor = NAN, const char* unidade = "") {
  String linha = horaISO() + ",EVENTO," + (isnan(valor) ? String("") : String(valor, 2)) + "," +
                 String(unidade) + "," + codigo;
  return escreverLinha(linha);
}

// ================= Sensores (so leitura e validacao) =================
bool dentroDaGama(float v, float minimo, float maximo) {
  return !isnan(v) && v >= minimo && v <= maximo;
}

void ligarSensores() {
  pinMode(PINO_SENSORES, OUTPUT);
  digitalWrite(PINO_SENSORES, LOW);
}

void desligarSensores() {
  digitalWrite(PINO_SENSORES, HIGH);   // corta a alimentacao para poupar energia
}

// Ate 3 tentativas: um sensor desligado da NaN em todas
void lerTemperaturaHumidade() {
  TempAndHumidity d = { NAN, NAN };
  for (int i = 0; i < TENTATIVAS_SENSOR && (isnan(d.temperature) || isnan(d.humidity)); i++) {
    d = sensorTH.getTempAndHumidity();
  }
  medicao.temperatura = d.temperature;
  medicao.humidade = d.humidity;
  medicao.temperaturaOk = dentroDaGama(d.temperature, T_MIN_PLAUSIVEL, T_MAX_PLAUSIVEL);
  medicao.humidadeOk = dentroDaGama(d.humidity, HR_MIN_PLAUSIVEL, HR_MAX_PLAUSIVEL);
}

void lerPressao() {
  for (int i = 0; i < TENTATIVAS_SENSOR && !pressaoIniciada; i++) pressaoIniciada = sensorPressao.begin();
  medicao.pressao = pressaoIniciada ? sensorPressao.readPressure() / 100.0 : NAN;   // Pa -> hPa
  medicao.pressaoOk = dentroDaGama(medicao.pressao, P_MIN_PLAUSIVEL, P_MAX_PLAUSIVEL);
}

void lerBateria() {
  medicao.bateria = analogReadMilliVolts(PINO_BATERIA) / 1000.0 * FATOR_DIVISOR;
  medicao.bateriaOk = medicao.bateria > 0.5 && medicao.bateria < 5.0;
}

bool bateriaFraca()   { return medicao.bateriaOk && medicao.bateria < BAT_FRACA_V; }
bool bateriaCritica() { return medicao.bateriaOk && medicao.bateria < BAT_CRITICA_V; }

// ================= Interface (LED) =================
// 1 piscar = ciclo normal; 3 piscares = houve erro (Fase 4)
void sinalizarEstado() {
  int vezes = errosNoCiclo == 0 ? 1 : 3;
  for (int i = 0; i < vezes; i++) {
    digitalWrite(PINO_LED, HIGH); delay(100);
    digitalWrite(PINO_LED, LOW);  delay(100);
  }
}

// ================= Configuracao =================
void carregarConfiguracao() {
  memoria.begin("estacao", true);
  intervaloS = memoria.getUInt("intervalo", INTERVALO_PADRAO_S);
  limiarGeada = memoria.getFloat("limiar", LIMIAR_GEADA_PADRAO);
  memoria.end();
  Serial.printf("CONFIG: intervalo %lu s, limiar de geada %.1f C\n", (unsigned long)intervaloS, limiarGeada);
}

// Le config/config.txt do repositorio (chave=valor). So aceita valores dentro de limites seguros.
void lerConfiguracaoRemota() {
  WiFiClientSecure cliente;
  cliente.setInsecure();   // simulacao: nao verifica o certificado
  HTTPClient http;
  http.begin(cliente, String(URL_CONFIG) + "?t=" + String(millis()));
  int codigo = http.GET();
  if (codigo != 200) { http.end(); Serial.printf("CONFIG: nao lida (HTTP %d)\n", codigo); return; }
  String texto = http.getString();
  http.end();

  uint32_t novoIntervalo = intervaloS;
  float novoLimiar = limiarGeada;
  int inicio = 0;
  while (inicio < (int)texto.length()) {
    int fim = texto.indexOf('\n', inicio);
    if (fim < 0) fim = texto.length();
    String linha = texto.substring(inicio, fim);
    linha.trim();
    inicio = fim + 1;
    if (linha.startsWith("intervalo_s=")) {
      long v = linha.substring(12).toInt();
      if (v >= 10 && v <= 3600) novoIntervalo = v;
    } else if (linha.startsWith("limiar_geada=")) {
      float v = linha.substring(13).toFloat();
      if (v >= -10.0 && v <= 10.0) novoLimiar = v;
    }
  }
  if (novoIntervalo != intervaloS || novoLimiar != limiarGeada) {
    intervaloS = novoIntervalo;
    limiarGeada = novoLimiar;
    memoria.begin("estacao", false);
    memoria.putUInt("intervalo", intervaloS);
    memoria.putFloat("limiar", limiarGeada);
    memoria.end();
    Serial.printf("CONFIG: alterada -> intervalo %lu s, limiar de geada %.1f C\n", (unsigned long)intervaloS, limiarGeada);
  }
}

// ================= Comunicacao =================
bool ligarWiFi() {
  if (digitalRead(PINO_TESTE_REDE) == LOW) return false;   // simulacao: router desligado
  unsigned long inicio = millis();
  WiFi.mode(WIFI_STA);
  WiFi.begin(REDE, PASSWORD, 6);
  while (WiFi.status() != WL_CONNECTED && millis() - inicio < LIMITE_LIGACAO_MS) delay(100);
  return WiFi.status() == WL_CONNECTED;
}

bool enviarTexto(const char* url, const String &corpo, const char* tipo, String* resposta = nullptr) {
  HTTPClient http;
  http.begin(url);
  http.addHeader("Content-Type", tipo);
  int codigo = http.POST(corpo);
  if (resposta) *resposta = http.getString();
  http.end();
  return codigo == 200;
}

// Envia os pendentes (cartao e memoria). So os apaga se o servidor devolver a ultima linha enviada.
void enviarPendentes() {
  String corpo = "";
  if (cartaoOk) {
    File p = SD.open(FICHEIRO_PENDENTES);
    if (p) {
      while (p.available()) {
        String l = p.readStringUntil('\n');
        l.trim();
        if (l.length() > 0) corpo += l + "\n";
      }
      p.close();
    }
  }
  corpo += pendentesEmMemoria;
  if (corpo.length() == 0) return;

  String resposta;
  String ultima = corpo.substring(corpo.lastIndexOf('\n', corpo.length() - 2) + 1);
  ultima.trim();
  int linhas = 0;
  for (unsigned int i = 0; i < corpo.length(); i++) if (corpo[i] == '\n') linhas++;
  if (enviarTexto(SERVIDOR, corpo, "text/csv", &resposta) && resposta.indexOf(ultima) >= 0) {
    if (cartaoOk) SD.remove(FICHEIRO_PENDENTES);
    pendentesEmMemoria = "";
    Serial.printf("ENVIO: %d registos enviados e confirmados\n", linhas);
  } else {
    Serial.printf("ENVIO: falhou - %d registos ficam pendentes\n", linhas);
  }
}

// Decide se e preciso avisar: temperatura valida abaixo do limiar e ainda nao avisado
bool precisaAvisoGeada() {
  if (!medicao.temperaturaOk) return false;   // nao se avisa com um valor invalido
  if (avisoGeadaAtivo && medicao.temperatura > limiarGeada + HISTERESE_GEADA) {
    avisoGeadaAtivo = false;
    Serial.println(F("GEADA: temperatura recuperou, aviso rearmado"));
  }
  return !avisoGeadaAtivo && medicao.temperatura < limiarGeada;
}

void enviarAvisos() {
  if (precisaAvisoGeada()) {
    String texto = "AVISO_GEADA," + horaISO() + ",TEMP_AR=" + String(medicao.temperatura, 1) +
                   "C,limiar=" + String(limiarGeada, 1) + "C";
    if (enviarTexto(SERVIDOR_AVISOS, texto, "text/plain")) {
      avisoGeadaAtivo = true;
      Serial.println("AVISO: " + texto);
    }
  }
  if (bateriaFraca() && !avisoBateriaEnviado) {
    String texto = "AVISO_BATERIA_FRACA," + horaISO() + ",BAT=" + String(medicao.bateria, 2) + "V";
    if (enviarTexto(SERVIDOR_AVISOS, texto, "text/plain")) {
      avisoBateriaEnviado = true;
      Serial.println("AVISO: " + texto);
    }
  } else if (!bateriaFraca()) {
    avisoBateriaEnviado = false;
  }
}

// Fase 4: acerta o relogio pelo NTP uma vez por dia; regista o evento se o desvio for grande
void acertarRelogioNTP() {
  uint32_t agora = relogio.now().unixtime();
  if (ultimoAcertoNTP != 0 && agora - ultimoAcertoNTP < 86400) return;
  configTime(0, 0, SERVIDOR_NTP);
  struct tm t;
  if (!getLocalTime(&t, 10000)) { Serial.println(F("NTP: sem resposta")); return; }
  uint32_t ntp = mktime(&t);
  long desvio = (long)ntp - (long)agora;
  Serial.printf("NTP: desvio do relogio = %ld s\n", desvio);
  if (labs(desvio) > (long)DESVIO_MAX_RELOGIO_S) {
    relogio.adjust(DateTime(ntp));
    registarEvento("RELOGIO", desvio, "s");
  }
  ultimoAcertoNTP = ntp;
}

// ================= Sono =================
// Espera que o contacto do pluviometro abra (com limite), para nao acordar logo outra vez
void esperarContactoAbrir() {
  unsigned long inicio = millis();
  while (digitalRead(PINO_CHUVA) == LOW && millis() - inicio < 2000) delay(5);
  delay(DEBOUNCE_MS);
}

void dormir() {
  uint32_t agora = relogio.now().unixtime();
  if (proximoCiclo <= agora) proximoCiclo = agora + 1;
  uint32_t segundos = proximoCiclo - agora;
  Serial.printf("SONO: a dormir %lu s (ciclos feitos: %lu)\n", (unsigned long)segundos, ciclosFeitos);
  Serial.flush();
#if !SIMULACAO
  esp_sleep_enable_timer_wakeup((uint64_t)segundos * 1000000ULL);
  rtc_gpio_pullup_en(GPIO_NUM_27);                // na estacao real ha pull-up externo de 10 kOhm
  esp_sleep_enable_ext0_wakeup(GPIO_NUM_27, 0);   // acorda quando o pluviometro fecha o contacto
  esp_deep_sleep_start();
#endif
}

// ================= Estados =================
void estadoArranque() {
  relogioOk = relogio.begin() && relogio.isrunning();
  Serial.println(relogioOk ? F("Relogio OK") : F("ERRO: relogio nao encontrado"));
  carregarConfiguracao();
  ligarSensores();
  cartaoOk = iniciarCartao();
  Serial.println(cartaoOk ? F("Cartao OK") : F("ERRO: cartao nao encontrado"));
  sensorTH.setup(PINO_DHT, DHTesp::DHT22);
  pressaoIniciada = sensorPressao.begin();

  pinMode(PINO_LED, OUTPUT);
  pinMode(PINO_TESTE_REDE, INPUT_PULLUP);
  pinMode(PINO_VENTO, INPUT_PULLUP);   // na estacao real: pull-up externo de 10 kOhm
  attachInterrupt(digitalPinToInterrupt(PINO_CHUVA), interrupcaoChuva, CHANGE);
  attachInterrupt(digitalPinToInterrupt(PINO_VENTO), interrupcaoVento, CHANGE);

  registarEvento("ARRANQUE");
  if (!cartaoOk) { assinalarErro("SD_FALHA", MEDIR); return; }
  if (!relogioOk) { assinalarErro("RELOGIO_FALHA", MEDIR); return; }
  mudarEstado(MEDIR);   // a primeira medicao e logo no arranque
}

void estadoRepouso() {
#if SIMULACAO
  // Simulacao do sono: a chuva continua a ser contada pela interrupcao (equivale a CONTAR_CHUVA)
  if (relogio.now().unixtime() >= proximoCiclo) {
    Serial.println(F("SONO: acordou pelo temporizador"));
    ligarSensores();
    mudarEstado(MEDIR);
  }
#endif
}

// Na estacao real so se chega aqui ao acordar com uma basculacao (ver setup)
void estadoContarChuva() {
  chuvaDuranteSono++;
  Serial.printf("CHUVA: basculacao contada durante o sono (%lu ate agora)\n", chuvaDuranteSono);
  esperarContactoAbrir();
  estado = REPOUSO;
  dormir();
}

// MEDIR tem passos para nao bloquear o programa: esperar os sensores, ler, janela do vento
void estadoMedir() {
  if (passoMedicao == 0) {
    errosNoCiclo = 0;
    errosDoCiclo = "";
    horaDoCiclo = relogio.now().unixtime();
    lerEZerar(impulsosVento);
    passoMedicao = 1;
    return;
  }
  if (passoMedicao == 1 && millis() - inicioPasso >= ESPERA_SENSORES_MS) {
    lerTemperaturaHumidade();
    lerPressao();
    lerBateria();
    lerEZerar(impulsosVento);      // a janela do vento comeca agora
    inicioPasso = millis();
    passoMedicao = 2;
    return;
  }
  if (passoMedicao == 2 && millis() - inicioPasso >= JANELA_VENTO_MS) {
    unsigned long n = lerEZerar(impulsosVento);
    medicao.vento = n / ((millis() - inicioPasso) / 1000.0) * KMH_POR_IMPULSO_S;
    medicao.chuva = (lerEZerar(impulsosChuva) + chuvaDuranteSono) * MM_POR_BASCULACAO;
    chuvaDuranteSono = 0;
    passoMedicao = 0;
    // Fase 4: sensor sem resposta -> ERRO; o ciclo continua com o que funciona (REGISTAR)
    String falhas = "";
    if (isnan(medicao.temperatura) && isnan(medicao.humidade)) falhas = "SENSOR_FALHA_TH";
    if (!pressaoIniciada) falhas += String(falhas.length() ? ";" : "") + "SENSOR_FALHA_PRESS";
    if (falhas.length() > 0) assinalarErro(falhas, REGISTAR);
    else mudarEstado(REGISTAR);
  }
}

void estadoRegistar() {
  if (cartaoOk) cartaoOk = SD.exists(ficheiroDoMes()) || iniciarCartao();
  // O evento SD_FALHA tem de seguir com os dados deste ciclo (vai pela rede, porque o cartao falhou)
  if (!cartaoOk && errosDoCiclo.indexOf("SD_FALHA") < 0) {
    errosNoCiclo++;
    errosDoCiclo += String(errosDoCiclo.length() ? ";" : "") + "SD_FALHA";
  }
  guardarMedicao("TEMP_AR", medicao.temperatura, "C", medicao.temperaturaOk);
  guardarMedicao("HUM_AR", medicao.humidade, "%", medicao.humidadeOk);
  guardarMedicao("PRESS", medicao.pressao, "hPa", medicao.pressaoOk);
  guardarMedicao("VENTO", medicao.vento, "km/h", true);
  guardarMedicao("CHUVA", medicao.chuva, "mm", true, 2);
  guardarMedicao("BAT", medicao.bateria, "V", medicao.bateriaOk, 2);
  if (errosDoCiclo.length() > 0) registarEvento(errosDoCiclo);
  if (bateriaCritica()) Serial.println(F("BATERIA: CRITICA - so registo local"));
  else if (bateriaFraca()) { Serial.println(F("BATERIA: FRACA - intervalo maior")); registarEvento("BAT_FRACA", medicao.bateria, "V"); }

  if (!cartaoOk) {   // Fase 4: envia os dados diretamente se houver rede
    estadoDepoisDoErro = ENVIAR;
    mudarEstado(ERRO);
  } else {
    mudarEstado(ENVIAR);
  }
}

void estadoEnviar() {
  if (bateriaCritica()) {
    Serial.println(F("ENVIO: bateria critica, Wi-Fi nao e ligado"));
  } else if (ligarWiFi()) {
    enviarPendentes();
    enviarAvisos();
    lerConfiguracaoRemota();
    acertarRelogioNTP();
  } else {
    Serial.printf("ENVIO: sem rede (estado Wi-Fi %d) - registos ficam pendentes\n", WiFi.status());
  }
  WiFi.disconnect(true);   // desliga o Wi-Fi entre ciclos para poupar energia

  sinalizarEstado();
  desligarSensores();
  ciclosFeitos++;
  uint32_t intervalo = bateriaFraca() ? intervaloS * FATOR_BATERIA_FRACA : intervaloS;
  // A proxima medicao conta a partir da hora marcada (e nao de quando acabou), para o ciclo nao atrasar
  proximoCiclo = (proximoCiclo == 0 ? horaDoCiclo : proximoCiclo) + intervalo;
  mudarEstado(REPOUSO);
  dormir();
}

void estadoErro() {
  Serial.println("ERRO: " + errosDoCiclo + " - continua em " + NOMES_ESTADOS[estadoDepoisDoErro]);
  mudarEstado(estadoDepoisDoErro);
}

// ================= Programa principal =================
void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);
  rtc_gpio_deinit(GPIO_NUM_27);   // devolve o pino ao uso normal depois do sono
  pinMode(PINO_CHUVA, INPUT_PULLUP);
  Serial.println(F("Estacao meteorologica - v1.0"));

  // Acordou por uma basculacao do pluviometro: conta-a e volta a dormir
  if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0) {
    relogio.begin();
    estado = CONTAR_CHUVA;
    estadoContarChuva();
    return;
  }
  estadoArranque();
}

void loop() {
  switch (estado) {
    case ARRANQUE:     estadoArranque();    break;
    case REPOUSO:      estadoRepouso();     break;
    case CONTAR_CHUVA: estadoContarChuva(); break;
    case MEDIR:        estadoMedir();       break;
    case REGISTAR:     estadoRegistar();    break;
    case ENVIAR:       estadoEnviar();      break;
    case ERRO:         estadoErro();        break;
  }
}
