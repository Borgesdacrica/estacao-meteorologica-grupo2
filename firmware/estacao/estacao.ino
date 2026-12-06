/*
  Ficheiro:  estacao.ino
  Proposito: programa da estacao meteorologica (integracao passo a passo)
  Autores:   Rodrigo Borges, Jose Bras, Joao Segadaes (Grupo 2 - 121C)
  Data:      06/12/2026
  Versao:    v0.3 - relogio + cartao + temperatura/humidade + pressao (BMP180)
*/

#include <Wire.h>
#include <SPI.h>
#include <SD.h>
#include "RTClib.h"
#include "DHTesp.h"
#include <Adafruit_BMP085.h>

// ---------- Configuracao ----------
const unsigned long INTERVALO_MEDICAO_MS = 10000;  // 10 s na simulacao (10 min na estacao real)
const int PINO_SD_CS = 5;
const int PINO_DHT = 15;
const char* FICHEIRO_DADOS = "/dados.csv";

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
unsigned long ultimoCiclo = 0;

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
bool guardarMedicao(const char* grandeza, float valor, const char* unidade, bool valido) {
  String linha = horaISO() + "," + grandeza + "," + (valido ? String(valor, 1) : String("")) +
                 "," + unidade + "," + (valido ? "OK" : "INV");
  Serial.println("REGISTO: " + linha);
  if (!cartaoOk) return false;
  File f = SD.open(FICHEIRO_DADOS, FILE_APPEND);
  if (!f) return false;
  f.println(linha);
  f.close();
  return true;
}

// ---------- Sensores ----------
bool dentroDaGama(float v, float minimo, float maximo) {
  return !isnan(v) && v >= minimo && v <= maximo;
}

void medirTemperaturaHumidade() {
  TempAndHumidity d = sensorTH.getTempAndHumidity();
  guardarMedicao("TEMP_AR", d.temperature, "C", dentroDaGama(d.temperature, T_MIN_PLAUSIVEL, T_MAX_PLAUSIVEL));
  guardarMedicao("HUM_AR", d.humidity, "%", dentroDaGama(d.humidity, HR_MIN_PLAUSIVEL, HR_MAX_PLAUSIVEL));
}

// Se o sensor nao respondeu no arranque, tenta outra vez antes de dar a leitura como invalida
void medirPressao() {
  if (!pressaoOk) pressaoOk = sensorPressao.begin();
  float p = pressaoOk ? sensorPressao.readPressure() / 100.0 : NAN;   // Pa -> hPa
  guardarMedicao("PRESS", p, "hPa", dentroDaGama(p, P_MIN_PLAUSIVEL, P_MAX_PLAUSIVEL));
}

// ---------- Programa principal ----------
void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);
  Serial.println(F("Estacao meteorologica - v0.3"));

  relogioOk = relogio.begin();
  Serial.println(relogioOk ? F("Relogio OK") : F("ERRO: relogio nao encontrado"));

  cartaoOk = iniciarRegisto();
  Serial.println(cartaoOk ? F("Cartao OK") : F("ERRO: cartao nao encontrado"));

  sensorTH.setup(PINO_DHT, DHTesp::DHT22);

  pressaoOk = sensorPressao.begin();
  Serial.println(pressaoOk ? F("Sensor de pressao OK") : F("ERRO: sensor de pressao nao encontrado"));
}

void loop() {
  if (millis() - ultimoCiclo >= INTERVALO_MEDICAO_MS) {
    ultimoCiclo = millis();
    medirTemperaturaHumidade();
    medirPressao();
  }
}
/*
  Ficheiro:  estacao.ino
  Proposito: programa da estacao meteorologica (integracao passo a passo)
  Autores:   Rodrigo Borges, Jose Bras, Joao Segadaes (Grupo 2 - 121C)
  Data:      06/12/2026
  Versao:    v0.2 - relogio + cartao + temperatura e humidade (DHT22)
*/

#include <Wire.h>
#include <SPI.h>
#include <SD.h>
#include "RTClib.h"
#include "DHTesp.h"

// ---------- Configuracao ----------
const unsigned long INTERVALO_MEDICAO_MS = 10000;  // 10 s na simulacao (10 min na estacao real)
const int PINO_SD_CS = 5;
const int PINO_DHT = 15;
const char* FICHEIRO_DADOS = "/dados.csv";

// Limites plausiveis (Fase 4, tabela 6.4): fora disto a leitura e invalida
const float T_MIN_PLAUSIVEL = -20.0;
const float T_MAX_PLAUSIVEL = 60.0;
const float HR_MIN_PLAUSIVEL = 0.0;
const float HR_MAX_PLAUSIVEL = 100.0;

RTC_DS1307 relogio;
DHTesp sensorTH;
bool relogioOk = false;
bool cartaoOk = false;
unsigned long ultimoCiclo = 0;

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
bool guardarMedicao(const char* grandeza, float valor, const char* unidade, bool valido) {
  String linha = horaISO() + "," + grandeza + "," + (valido ? String(valor, 1) : String("")) +
                 "," + unidade + "," + (valido ? "OK" : "INV");
  Serial.println("REGISTO: " + linha);
  if (!cartaoOk) return false;
  File f = SD.open(FICHEIRO_DADOS, FILE_APPEND);
  if (!f) return false;
  f.println(linha);
  f.close();
  return true;
}

// ---------- Sensores ----------
bool dentroDaGama(float v, float minimo, float maximo) {
  return !isnan(v) && v >= minimo && v <= maximo;
}

void medirTemperaturaHumidade() {
  TempAndHumidity d = sensorTH.getTempAndHumidity();
  guardarMedicao("TEMP_AR", d.temperature, "C", dentroDaGama(d.temperature, T_MIN_PLAUSIVEL, T_MAX_PLAUSIVEL));
  guardarMedicao("HUM_AR", d.humidity, "%", dentroDaGama(d.humidity, HR_MIN_PLAUSIVEL, HR_MAX_PLAUSIVEL));
}

// ---------- Programa principal ----------
void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);
  Serial.println(F("Estacao meteorologica - v0.2"));

  relogioOk = relogio.begin();
  Serial.println(relogioOk ? F("Relogio OK") : F("ERRO: relogio nao encontrado"));

  cartaoOk = iniciarRegisto();
  Serial.println(cartaoOk ? F("Cartao OK") : F("ERRO: cartao nao encontrado"));

  sensorTH.setup(PINO_DHT, DHTesp::DHT22);
}

void loop() {
  if (millis() - ultimoCiclo >= INTERVALO_MEDICAO_MS) {
    ultimoCiclo = millis();
    medirTemperaturaHumidade();
  }
}
