/*
  Ficheiro:  teste_pressao.ino
  Proposito: testar o sensor de pressao (BMP180 no Wokwi)
  Autores:   Rodrigo Borges, Jose Bras, Joao Segadaes (Grupo 2 - 121C)
  Data:      06/12/2026
  Versao:    1.0
*/

#include <Wire.h>
#include <Adafruit_BMP085.h>

Adafruit_BMP085 sensorPressao;

const float P_MIN_PLAUSIVEL = 870.0;    // hPa - abaixo disto e erro
const float P_MAX_PLAUSIVEL = 1085.0;   // hPa - acima disto e erro
const unsigned long INTERVALO = 2000;
unsigned long ultimaLeitura = 0;

void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);

  if (!sensorPressao.begin()) {
    Serial.println("ERRO: sensor de pressao nao encontrado");
    while (true) { delay(1000); }
  }
  Serial.println("Teste do sensor de pressao");
}

void loop() {
  if (millis() - ultimaLeitura >= INTERVALO) {
    ultimaLeitura = millis();
    float pressao = sensorPressao.readPressure() / 100.0;  // Pa -> hPa

    if (pressao < P_MIN_PLAUSIVEL || pressao > P_MAX_PLAUSIVEL) {
      Serial.println("PRESS: leitura invalida");
    } else {
      Serial.print("PRESS: ");
      Serial.print(pressao, 1);
      Serial.println(" hPa");
    }
  }
}
