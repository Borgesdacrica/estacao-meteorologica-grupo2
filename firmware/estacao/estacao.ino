/*
  Ficheiro:  estacao.ino
  Proposito: programa da estacao meteorologica (integracao passo a passo)
  Autores:   Rodrigo Borges, Jose Bras, Joao Segadaes (Grupo 2 - 121C)
  Data:      06/12/2026
  Versao:    v0.1 - relogio + registo no cartao microSD
*/

#include <Wire.h>
#include <SPI.h>
#include <SD.h>
#include "RTClib.h"

// ---------- Configuracao ----------
const unsigned long INTERVALO_MEDICAO_MS = 10000;  // 10 s na simulacao (10 min na estacao real)
const int PINO_SD_CS = 5;
const char* FICHEIRO_DADOS = "/dados.csv";

RTC_DS1307 relogio;
bool relogioOk = false;
bool cartaoOk = false;
unsigned long ultimoCiclo = 0;
unsigned long numeroCiclo = 0;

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

bool guardarMedicao(String grandeza, float valor, String unidade, String estado) {
  if (!cartaoOk) return false;
  File f = SD.open(FICHEIRO_DADOS, FILE_APPEND);
  if (!f) return false;
  String linha = horaISO() + "," + grandeza + "," + String(valor, 1) + "," + unidade + "," + estado;
  f.println(linha);
  f.close();
  Serial.println("REGISTO: " + linha);
  return true;
}

int contarRegistos() {
  File f = SD.open(FICHEIRO_DADOS);
  if (!f) return -1;
  int linhas = 0;
  while (f.available()) {
    if (f.read() == '\n') linhas++;
  }
  f.close();
  return linhas - 1;   // nao conta o cabecalho
}

// ---------- Programa principal ----------
void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);
  Serial.println("Estacao meteorologica - v0.1");

  relogioOk = relogio.begin();
  Serial.println(relogioOk ? "Relogio OK" : "ERRO: relogio nao encontrado");

  cartaoOk = iniciarRegisto();
  Serial.println(cartaoOk ? "Cartao OK" : "ERRO: cartao nao encontrado");
}

void loop() {
  if (millis() - ultimoCiclo >= INTERVALO_MEDICAO_MS) {
    ultimoCiclo = millis();
    numeroCiclo++;
    guardarMedicao("CICLO", numeroCiclo, "n", "OK");
    Serial.print("Registos no ficheiro: ");
    Serial.println(contarRegistos());
  }
}
