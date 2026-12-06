/*
  Ficheiro:  teste_temp_hum.ino
  Proposito: testar o sensor de temperatura e humidade (DHT22 no Wokwi)
  Autores:   Rodrigo Borges, Jose Bras, Joao Segadaes (Grupo 2 - 121C)
  Data:      06/12/2026
  Versao:    1.0
*/

#include "DHTesp.h"

const int PINO_DHT = 15;
const float T_MIN_PLAUSIVEL = -20.0;
const float T_MAX_PLAUSIVEL = 60.0;
const unsigned long INTERVALO_LEITURA = 2000;

DHTesp sensor;
unsigned long ultimaLeitura = 0;

void setup() {
  Serial.begin(115200);
  sensor.setup(PINO_DHT, DHTesp::DHT22);
  Serial.println("Teste do sensor de temperatura e humidade");
}

void loop() {
  if (millis() - ultimaLeitura >= INTERVALO_LEITURA) {
    ultimaLeitura = millis();
    TempAndHumidity dados = sensor.getTempAndHumidity();

    if (isnan(dados.temperature) || dados.temperature < T_MIN_PLAUSIVEL || dados.temperature > T_MAX_PLAUSIVEL) {
      Serial.println("TEMP_AR: leitura invalida");
    } else {
      Serial.print("TEMP_AR: ");
      Serial.print(dados.temperature, 1);
      Serial.println(" C");
    }

    if (isnan(dados.humidity) || dados.humidity < 0 || dados.humidity > 100) {
      Serial.println("HUM_AR: leitura invalida");
    } else {
      Serial.print("HUM_AR: ");
      Serial.print(dados.humidity, 1);
      Serial.println(" %");
    }
  }
}
