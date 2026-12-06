/*
  Ficheiro:  estacao.ino
  Proposito: programa da estacao meteorologica (integracao passo a passo)
  Autores:   Rodrigo Borges, Jose Bras, Joao Segadaes (Grupo 2 - 121C)
  Data:      06/12/2026
  Versao:    v0.7 - + aviso de geada e configuracao remota (intervalo e limiar)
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
#include "driver/rtc_io.h"

// ---------- Configuracao ----------
// O Wokwi nao simula o sono profundo: reinicia a placa logo (TG1WDT_SYS_RESET) e apaga a memoria RTC.
// Com SIMULACAO 1 a placa "finge" que dorme (sensores e Wi-Fi desligados, espera pelo relogio).
// Na estacao real poe-se SIMULACAO 0 e usa-se o sono profundo verdadeiro.
#define SIMULACAO 1
const uint32_t INTERVALO_PADRAO_S = 20;             // 20 s na simulacao (600 s = 10 min na estacao real)
const float LIMIAR_GEADA_PADRAO = 2.0;              // C: abaixo disto envia aviso de geada
const float HISTERESE_GEADA = 1.0;                  // so volta a avisar depois de subir 1 C acima do limiar
const unsigned long ESPERA_SENSORES_MS = 1000;     // tempo para os sensores arrancarem depois de ligados
const unsigned long JANELA_VENTO_MS = 10000;       // o vento e medido durante 10 s em cada ciclo
const unsigned long DEBOUNCE_MS = 50;              // ignora os ressaltos do contacto
const float MM_POR_BASCULACAO = 0.28;              // pluviometro: 0,28 mm por basculacao
const float KMH_POR_IMPULSO_S = 2.4;               // anemometro: 1 impulso/s = 2,4 km/h
const int PINO_SD_CS = 5;
const int PINO_DHT = 15;
const int PINO_CHUVA = 27;
const int PINO_VENTO = 26;
const int PINO_LED = 2;          // LED de estado
const int PINO_SENSORES = 32;    // porta do MOSFET P: LOW = sensores e cartao ligados
const int PINO_BATERIA = 35;     // divisor 100k/220k (potenciometro na simulacao)
const float FATOR_DIVISOR = 1.45;       // (100k + 220k) / 220k
const float BAT_FRACA_V = 3.4;
const float BAT_CRITICA_V = 3.2;
const char* FICHEIRO_DADOS = "/dados.csv";
const char* FICHEIRO_PENDENTES = "/pendentes.csv";   // registos ainda nao enviados

// Comunicacao
const char* REDE = "Wokwi-GUEST";                      // rede simulada do Wokwi
const char* PASSWORD = "";
const char* SERVIDOR = "http://httpbin.org/post";      // servidor de testes (devolve o que recebe)
// Fase 4: desiste ao fim de 15 s. No Wokwi a ligacao pode demorar mais (ver teste 7): 30 s
const unsigned long LIMITE_LIGACAO_MS = SIMULACAO ? 30000 : 15000;
const char* SERVIDOR_AVISOS = "http://httpbin.org/post";   // na estacao real: servico de notificacoes no telemovel
// Configuracao editada no repositorio (ficheiro config/config.txt); a estacao le-a em cada envio
const char* URL_CONFIG = "https://raw.githubusercontent.com/Borgesdacrica/estacao-meteorologica-grupo2/main/config/config.txt";
const int PINO_TESTE_REDE = 4;   // so na simulacao: interruptor que imita o router desligado (LOW = sem rede)

// Limites plausiveis (Fase 4, tabela 6.4): fora disto a leitura e invalida
const float T_MIN_PLAUSIVEL = -20.0;
const float T_MAX_PLAUSIVEL = 60.0;
const float HR_MIN_PLAUSIVEL = 0.0;
const float HR_MAX_PLAUSIVEL = 100.0;
const float P_MIN_PLAUSIVEL = 870.0;    // hPa (recorde mundial minimo ~870)
const float P_MAX_PLAUSIVEL = 1085.0;   // hPa (recorde mundial maximo ~1084)

RTC_DS1307 relogio;
DHTesp sensorTH;
Adafruit_BMP085 sensorPressao;
bool pressaoOk = false;
bool relogioOk = false;
bool cartaoOk = false;
String ultimaLinha = "";
int errosNoCiclo = 0;
bool cicloIniciado = false;
unsigned long sensoresLigadosEm = 0;
uint32_t inicioCiclo = 0;
bool aDormir = false;   // so usado em SIMULACAO
float ultimaTemperatura = NAN;
Preferences memoria;    // guarda a configuracao na flash (nao se perde ao desligar)
uint32_t intervaloS = INTERVALO_PADRAO_S;
float limiarGeada = LIMIAR_GEADA_PADRAO;

// Variaveis na memoria RTC: sobrevivem ao sono profundo (a RAM normal e apagada)
RTC_DATA_ATTR unsigned long chuvaDuranteSono = 0;   // basculacoes contadas enquanto a placa dormia
RTC_DATA_ATTR uint32_t proximoCiclo = 0;            // hora (unix) da proxima medicao
RTC_DATA_ATTR unsigned long ciclosFeitos = 0;
RTC_DATA_ATTR bool avisoGeadaAtivo = false;         // evita repetir o aviso em todos os ciclos
bool janelaVentoAberta = false;
unsigned long inicioJanelaVento = 0;

// Contadores alterados dentro das interrupcoes (volatile)
volatile unsigned long impulsosChuva = 0;
volatile unsigned long impulsosVento = 0;
volatile unsigned long ultimaMudancaChuva = 0;
volatile unsigned long ultimaMudancaVento = 0;
volatile int nivelAnteriorChuva = HIGH;
volatile int nivelAnteriorVento = HIGH;

// Conta um impulso quando o contacto fecha depois de ter estado estavel durante DEBOUNCE_MS.
// Assim os ressaltos ao carregar e ao largar nao contam a dobrar (erro encontrado no teste 3).
// Se o impulso for tao curto que o pino ja voltou a HIGH quando a interrupcao o le,
// o nivel lido e igual ao anterior: houve um impulso completo e tambem conta.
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

void IRAM_ATTR interrupcaoChuva() {
  tratarImpulso(PINO_CHUVA, nivelAnteriorChuva, ultimaMudancaChuva, impulsosChuva);
}

void IRAM_ATTR interrupcaoVento() {
  tratarImpulso(PINO_VENTO, nivelAnteriorVento, ultimaMudancaVento, impulsosVento);
}

// Copia e repoe um contador sem ser interrompido a meio
unsigned long lerEZerar(volatile unsigned long &contador) {
  noInterrupts();
  unsigned long n = contador;
  contador = 0;
  interrupts();
  return n;
}

// ---------- Relogio ----------
String horaISO() {
  DateTime t = relogio.now();
  char texto[21];
  sprintf(texto, "%04d-%02d-%02dT%02d:%02d:%02dZ",
          t.year(), t.month(), t.day(), t.hour(), t.minute(), t.second());
  return String(texto);
}

// ---------- Registo no cartao ----------
bool iniciarRegisto() {
  if (!SD.begin(PINO_SD_CS)) return false;
  if (!SD.exists(FICHEIRO_DADOS)) {
    File f = SD.open(FICHEIRO_DADOS, FILE_WRITE);
    if (!f) return false;
    f.println("data_hora,grandeza,valor,unidade,estado");   // cabecalho
    f.close();
  }
  return true;
}

// Um valor invalido fica com o campo vazio e estado INV (nao se inventa um valor)
bool guardarMedicao(const char* grandeza, float valor, const char* unidade, bool valido, int casasDecimais = 1) {
  String linha = horaISO() + "," + grandeza + "," + (valido ? String(valor, casasDecimais) : String("")) +
                 "," + unidade + "," + (valido ? "OK" : "INV");
  Serial.println("REGISTO: " + linha);
  if (!valido) errosNoCiclo++;
  if (!cartaoOk) { errosNoCiclo++; return false; }
  File f = SD.open(FICHEIRO_DADOS, FILE_APPEND);
  if (!f) { errosNoCiclo++; return false; }
  f.println(linha);
  f.close();
  // A mesma linha fica na lista de pendentes ate o servidor confirmar que a recebeu
  File p = SD.open(FICHEIRO_PENDENTES, FILE_APPEND);
  if (p) { p.println(linha); p.close(); }
  ultimaLinha = linha;
  return true;
}

// ---------- Sensores ----------
bool dentroDaGama(float v, float minimo, float maximo) {
  return !isnan(v) && v >= minimo && v <= maximo;
}

void medirTemperaturaHumidade() {
  TempAndHumidity d = sensorTH.getTempAndHumidity();
  bool tValida = dentroDaGama(d.temperature, T_MIN_PLAUSIVEL, T_MAX_PLAUSIVEL);
  ultimaTemperatura = tValida ? d.temperature : NAN;   // nao se avisa de geada com um valor invalido
  guardarMedicao("TEMP_AR", d.temperature, "C", tValida);
  guardarMedicao("HUM_AR", d.humidity, "%", dentroDaGama(d.humidity, HR_MIN_PLAUSIVEL, HR_MAX_PLAUSIVEL));
}

// Se o sensor nao respondeu no arranque, tenta outra vez antes de dar a leitura como invalida
void medirPressao() {
  if (!pressaoOk) pressaoOk = sensorPressao.begin();
  float p = pressaoOk ? sensorPressao.readPressure() / 100.0 : NAN;   // Pa -> hPa
  guardarMedicao("PRESS", p, "hPa", dentroDaGama(p, P_MIN_PLAUSIVEL, P_MAX_PLAUSIVEL));
}

// O vento e medido numa janela de 10 s sem parar o programa (sem delay)
void abrirJanelaVento() {
  lerEZerar(impulsosVento);
  inicioJanelaVento = millis();
  janelaVentoAberta = true;
}

void fecharJanelaVento() {
  unsigned long n = lerEZerar(impulsosVento);
  float segundos = (millis() - inicioJanelaVento) / 1000.0;
  janelaVentoAberta = false;
  guardarMedicao("VENTO", n / segundos * KMH_POR_IMPULSO_S, "km/h", true);
}

// Chuva acumulada desde o registo anterior (acordado + durante o sono)
void medirChuva() {
  unsigned long n = lerEZerar(impulsosChuva) + chuvaDuranteSono;
  chuvaDuranteSono = 0;
  guardarMedicao("CHUVA", n * MM_POR_BASCULACAO, "mm", true, 2);   // 2 casas: 0,28 mm por basculacao
}

// ---------- Energia ----------
void ligarSensores() {
  pinMode(PINO_SENSORES, OUTPUT);
  digitalWrite(PINO_SENSORES, LOW);    // MOSFET P conduz: sensores e cartao ligados
  sensoresLigadosEm = millis();
}

void desligarSensores() {
  digitalWrite(PINO_SENSORES, HIGH);   // corta a alimentacao para poupar energia
}

void medirBateria() {
  float v = analogReadMilliVolts(PINO_BATERIA) / 1000.0 * FATOR_DIVISOR;
  guardarMedicao("BAT", v, "V", v > 0.5 && v < 5.0, 2);
  if (v < BAT_CRITICA_V) Serial.println(F("BATERIA: CRITICA"));
  else if (v < BAT_FRACA_V) Serial.println(F("BATERIA: FRACA"));
}

// Espera que o contacto do pluviometro abra (com limite), para nao acordar logo outra vez
void esperarContactoAbrir() {
  unsigned long inicio = millis();
  while (digitalRead(PINO_CHUVA) == LOW && millis() - inicio < 2000) delay(5);
  delay(DEBOUNCE_MS);
}

// Sono profundo ate a proxima medicao. Acorda mais cedo se o pluviometro bascular.
void dormir() {
  uint32_t agora = relogio.now().unixtime();
  if (proximoCiclo <= agora) proximoCiclo = agora + 1;
  uint32_t segundos = proximoCiclo - agora;
  Serial.printf("SONO: a dormir %lu s (ciclos feitos: %lu)\n", (unsigned long)segundos, ciclosFeitos);
  Serial.flush();
#if SIMULACAO
  aDormir = true;     // a chuva continua a ser contada pela interrupcao, como no estado CONTAR_CHUVA
  return;
#endif
  esp_sleep_enable_timer_wakeup((uint64_t)segundos * 1000000ULL);
  rtc_gpio_pullup_en(GPIO_NUM_27);                    // na estacao real ha pull-up externo de 10 kOhm
  esp_sleep_enable_ext0_wakeup(GPIO_NUM_27, 0);       // acorda quando o contacto fecha (LOW)
  esp_deep_sleep_start();
}

// ---------- Interface ----------
// 1 piscar = ciclo normal; 3 piscares = houve erro (Fase 4)
void sinalizarEstado() {
  pinMode(PINO_LED, OUTPUT);
  int vezes = errosNoCiclo == 0 ? 1 : 3;
  for (int i = 0; i < vezes; i++) {
    digitalWrite(PINO_LED, HIGH); delay(100);
    digitalWrite(PINO_LED, LOW);  delay(100);
  }
}

// ---------- Comunicacao ----------
bool ligarWiFi() {
  if (digitalRead(PINO_TESTE_REDE) == LOW) return false;   // simulacao: router desligado
  unsigned long inicio = millis();
  WiFi.mode(WIFI_STA);
  WiFi.begin(REDE, PASSWORD, 6);
  while (WiFi.status() != WL_CONNECTED && millis() - inicio < LIMITE_LIGACAO_MS) delay(100);
  return WiFi.status() == WL_CONNECTED;
}

// Envia todos os registos pendentes de uma vez (com o Wi-Fi ja ligado). So os apaga se o servidor
// devolver a ultima linha enviada (confirmacao de que chegou igual ao que esta no cartao).
void enviarPendentes() {
  File p = SD.open(FICHEIRO_PENDENTES);
  if (!p) return;
  String corpo = "";
  int linhas = 0;
  while (p.available()) {
    String l = p.readStringUntil('\n');
    l.trim();
    if (l.length() > 0) { corpo += l + "\n"; linhas++; }
  }
  p.close();
  if (linhas == 0) return;

  HTTPClient http;
  http.begin(SERVIDOR);
  http.addHeader("Content-Type", "text/csv");
  int codigo = http.POST(corpo);
  String resposta = http.getString();
  http.end();

  if (codigo == 200 && resposta.indexOf(ultimaLinha) >= 0) {
    SD.remove(FICHEIRO_PENDENTES);
    Serial.printf("ENVIO: %d registos enviados e confirmados (HTTP 200)\n", linhas);
  } else {
    Serial.printf("ENVIO: falhou (HTTP %d) - %d registos ficam pendentes\n", codigo, linhas);
  }
}

// ---------- Aviso de geada ----------
// Decide se e preciso avisar: temperatura valida abaixo do limiar e ainda nao avisado
bool precisaAvisoGeada() {
  if (isnan(ultimaTemperatura)) return false;
  if (avisoGeadaAtivo && ultimaTemperatura > limiarGeada + HISTERESE_GEADA) {
    avisoGeadaAtivo = false;   // a temperatura subiu: o proximo arrefecimento volta a gerar aviso
    Serial.println(F("GEADA: temperatura recuperou, aviso rearmado"));
  }
  return !avisoGeadaAtivo && ultimaTemperatura < limiarGeada;
}

void enviarAvisoGeada() {
  String texto = "AVISO_GEADA," + horaISO() + ",TEMP_AR=" + String(ultimaTemperatura, 1) +
                 "C,limiar=" + String(limiarGeada, 1) + "C";
  HTTPClient http;
  http.begin(SERVIDOR_AVISOS);
  http.addHeader("Content-Type", "text/plain");
  int codigo = http.POST(texto);
  http.end();
  if (codigo == 200) {
    avisoGeadaAtivo = true;
    Serial.println("GEADA: aviso enviado -> " + texto);
  } else {
    Serial.printf("GEADA: aviso falhou (HTTP %d), tenta no proximo ciclo\n", codigo);
  }
}

// ---------- Configuracao ----------
void carregarConfiguracao() {
  memoria.begin("estacao", true);
  intervaloS = memoria.getUInt("intervalo", INTERVALO_PADRAO_S);
  limiarGeada = memoria.getFloat("limiar", LIMIAR_GEADA_PADRAO);
  memoria.end();
  Serial.printf("CONFIG: intervalo %lu s, limiar de geada %.1f C\n", (unsigned long)intervaloS, limiarGeada);
}

// Le config/config.txt do repositorio (linhas chave=valor). So aceita valores dentro de limites seguros.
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

// Liga o Wi-Fi uma vez por ciclo: envia os registos, o aviso (se for preciso) e le a configuracao
void comunicar() {
  bool aviso = precisaAvisoGeada();
  if (!ligarWiFi()) {
    Serial.printf("ENVIO: sem rede (estado Wi-Fi %d) - registos ficam pendentes\n", WiFi.status());
    if (aviso) Serial.println(F("GEADA: sem rede, o aviso sera enviado no proximo ciclo"));
    WiFi.disconnect(true);
    return;
  }
  enviarPendentes();
  if (aviso) enviarAvisoGeada();
  lerConfiguracaoRemota();
  WiFi.disconnect(true);   // desliga o Wi-Fi entre ciclos para poupar energia
}

// ---------- Programa principal ----------
void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);
  relogioOk = relogio.begin();
  rtc_gpio_deinit(GPIO_NUM_27);        // devolve o pino ao uso normal depois do sono
  pinMode(PINO_CHUVA, INPUT_PULLUP);

  // Acordou por uma basculacao do pluviometro: conta-a e volta a dormir (estado CONTAR_CHUVA)
  if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0) {
    chuvaDuranteSono++;
    Serial.printf("CHUVA: basculacao contada durante o sono (%lu ate agora)\n", chuvaDuranteSono);
    esperarContactoAbrir();
    dormir();
  }

  Serial.println(F("Estacao meteorologica - v0.7"));
  Serial.println(relogioOk ? F("Relogio OK") : F("ERRO: relogio nao encontrado"));
  carregarConfiguracao();
  ligarSensores();

  cartaoOk = iniciarRegisto();
  Serial.println(cartaoOk ? F("Cartao OK") : F("ERRO: cartao nao encontrado"));

  sensorTH.setup(PINO_DHT, DHTesp::DHT22);

  pressaoOk = sensorPressao.begin();
  Serial.println(pressaoOk ? F("Sensor de pressao OK") : F("ERRO: sensor de pressao nao encontrado"));

  // Na simulacao usa-se o pull-up interno; na estacao real ha pull-up externo de 10 kOhm (Fase 4)
  pinMode(PINO_CHUVA, INPUT_PULLUP);
  pinMode(PINO_VENTO, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PINO_CHUVA), interrupcaoChuva, CHANGE);
  attachInterrupt(digitalPinToInterrupt(PINO_VENTO), interrupcaoVento, CHANGE);

  pinMode(PINO_TESTE_REDE, INPUT_PULLUP);
}

// So na simulacao: "acorda" quando o relogio chega a hora da proxima medicao
void acordarSimulado() {
  aDormir = false;
  errosNoCiclo = 0;
  cicloIniciado = false;
  Serial.println(F("SONO: acordou pelo temporizador"));
  ligarSensores();
}

// Cada vez que acorda pelo temporizador faz um ciclo completo e volta a dormir
void loop() {
  if (aDormir) {
    if (relogio.now().unixtime() >= proximoCiclo) acordarSimulado();
    else return;
  }
  if (!cicloIniciado && millis() - sensoresLigadosEm >= ESPERA_SENSORES_MS) {
    cicloIniciado = true;
    inicioCiclo = relogio.now().unixtime();
    medirTemperaturaHumidade();
    medirPressao();
    abrirJanelaVento();
  }
  if (janelaVentoAberta && millis() - inicioJanelaVento >= JANELA_VENTO_MS) {
    fecharJanelaVento();
    medirChuva();
    medirBateria();
    comunicar();
    sinalizarEstado();
    desligarSensores();
    ciclosFeitos++;
    // A proxima medicao conta a partir da hora marcada (e nao de quando acabou), para o ciclo nao atrasar
    proximoCiclo = (proximoCiclo == 0 ? inicioCiclo : proximoCiclo) + intervaloS;
    dormir();
  }
}
